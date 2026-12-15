#include "pe.h"

static LoadedPeExecutable *SearchBinary(LoadedPeExecutable *Root, char *Binary){
    if(!Root || !Binary){return NULL;}
    LoadedPeExecutable **Binaries[32] = {0};Binaries[0] = (&Root);
    UINT32 Depth = 0,						Counter[32] = {0};

    while((Depth < 32) && Binaries[Depth]){
        if(strcmpa((*Binaries[Depth])->Name, Binary)){
            if((Counter[Depth] < (*Binaries[Depth])->NDependencies) && (*Binaries[Depth])->Dependencies){
                if((*Binaries[Depth])->Dependencies[Counter[Depth]]){
                    // Pass address of dependency pointer to match LoadedPeExecutable **
                    Binaries[Depth + 1] = &((*Binaries[Depth])->Dependencies[Counter[Depth]]);
                    Counter[Depth]++;
                    Depth++;
                }else{Counter[Depth]++;}
            }else{
                Binaries[Depth] = NULL;
                Counter[Depth] = 0;
                if(Depth > 0){Depth--;}else{break;}
            }
        }else{return *(Binaries[Depth]);}
    }
    return NULL;
}
static bool ResolveExport(LoadedPeExecutable *Import, bool OrdinalImport, UINT64 Ordinal, const char *Name, UINT64 *Address){
	PeExportDirectoryEntry *exports = Import->This->Fmt.exp.Export;
	if(!exports || !Import->This->Fmt.exp.RawExportAddresses){return false;}
	UINT32 exportIndex = UINT32_MAX;
	if(OrdinalImport){
		if(Ordinal < exports->mOrdinalBase){return false;}
		exportIndex = (UINT32)(Ordinal - exports->mOrdinalBase);
		if(exportIndex >= exports->mNTableEntries){return false;}
	}else{
		for(UINT32 i = 0; i < exports->mNNamePointers; ++i){
			UINT16 index = Import->This->Fmt.exp.Ordinals[i];
			if(index >= exports->mNTableEntries){continue;}
			char *exportName = GetAtRVAFromSectionDataPe(
				Import->This->Fmt.exp.NamePointerRVAs[i], PeExportSection,
				Import->This->Fmt.exp.Raw, Import->This->Raw);
			if(exportName && !strcmpa(exportName, (char *)Name)){
				exportIndex = index;
				break;
			}
		}
		if(exportIndex == UINT32_MAX){return false;}
	}
	UINT32 exportRVA = Import->This->Fmt.exp.RawExportAddresses[exportIndex].mExportRVA;
	PeRVAnSize exportDirectory = Import->This->Fmt.RVAs[0];
	if(!exportRVA || (exportRVA >= exportDirectory.RVA &&
		exportRVA - exportDirectory.RVA < exportDirectory.Size)){return false;}
	*Address = (UINT64)Import->Base + exportRVA;
	return true;
}
static bool ResolveReloc(LoadedPeExecutable *Binary){
	uint8_t *Raw = (uint8_t *)Binary->This->Fmt.reloc.data.Raw;
	if(!Raw){DEBUGPRINT(L"\nNo Relocations", 0); return false;}

	const uint64_t PreferredBase = Binary->This->Fmt.Opt.Pe32->mMagic == Pe32? Binary->This->Fmt.Opt.Pe32->mImageBase: Binary->This->Fmt.Opt.Pe32Plus->mImageBase, 
				Delta = (uint64_t)Binary->Base - PreferredBase, RelSectionSize = FindSectionPe(Binary->This->Raw, PeRelocDataSection)->mSizeOfRawData;
	if(Delta == 0){return true;}

	uint32_t Offset = 0, Ctr = 0;
	while((Offset + sizeof(PeBaseRelocationBlock)) <= RelSectionSize){
		Ctr++;
		PeBaseRelocationBlock *RB = (PeBaseRelocationBlock *)(Raw + Offset);
		if(Offset + RB->BlockSize > RelSectionSize){DEBUGPRINT(L"\nReloc Directory Overrun", 0);	return false;}	//	overruns directory
		if(RB->BlockSize < sizeof(PeBaseRelocationBlock)){DEBUGPRINT(L"\nReloc Malformed", 0);		break;}	//	malformed/terminator
		const uint32_t Count = (RB->BlockSize - sizeof(PeBaseRelocationBlock)) / sizeof(PeRelocationEntry);
		PeRelocationEntry *E = (PeRelocationEntry *)(Raw + Offset + sizeof(PeBaseRelocationBlock));

		for(uint32_t i = 0; i < Count; ++i){
			uint8_t *Target = (uint8_t *)Binary->Base + RB->PageRVA + E[i].Offset;
			switch(E[i].Type){
				case PE_REL_ABSOLUTE:	{break;}
				case PE_REL_HIGH:		{*(uint16_t *)Target += (uint16_t)(Delta >> 16);	break;}
				case PE_REL_LOW:		{*(uint16_t *)Target += (uint16_t)Delta;			break;}
				case PE_REL_HIGHLOW:	{*(uint32_t *)Target += (uint32_t)Delta;			break;}
				case PE_REL_DIR64:		{*(uint64_t *)Target += Delta;						break;}
				default:				{DEBUGPRINT(L"\nUnsupported reloc type", 0);		return false;}
			}
		}
		Offset += RB->BlockSize;
	}
	DEBUGPRINT(L"\nProcessed %llu Relocations", (uint64_t)Ctr);
	return true;
}


static LoadedPeExecutable *LoadBinary(const char *file, bool Info, uint32_t InfoMax, socket_t *drive, LoadedPeExecutable *Install, LoadedPeExecutable *TreeRoot){
	char *largs = "f";
	socket_ret rt = socketfcall(drive, open, file, largs);
	if(socketreterr(rt, sizeof(socket_t))){
		DEBUGPRINT(L"\nFailed to open Pe File %a\tError Code: %llu[%llu:%llu]", file, (UINT64)rt.errout, (UINT64)rt.data, (UINT64)rt.nData);
		return NULL;
	}else{DEBUGPRINT(L"\nOpened Binary File %a", file);}
	socket_t *this = rt.data;
	ExpandedPeExecutable *Exe = ExpandPeExecutableFormat(this);
	if(Info){PrintPeExecutableFormat(Exe, InfoMax);}
	void *ImageBase = NULL;
	uefi_call_wrapper(gBS->AllocatePages, 0, AllocateAnyPages, KernelBinarySpace, 
		__roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), EFI_PAGE_SIZE) / EFI_PAGE_SIZE, &ImageBase);
	DEBUGPRINT(L"\nVSize:\t%llu", __roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), EFI_PAGE_SIZE));
	__memset(ImageBase, 0, __roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), EFI_PAGE_SIZE));
	DEBUGPRINT(L"\nAllocated Executable %a at Address %p", file, ImageBase);
	if((Install->NDependencies % 2) == 0){
		if(Install->Dependencies){
			Install->Dependencies = __realloc(Install->Dependencies, 
				Install->NDependencies * sizeof(LoadedPeExecutable *), (Install->NDependencies + 2) * sizeof(LoadedPeExecutable *));}
		else{Install->Dependencies = __calloc(2, sizeof(LoadedPeExecutable *));}
	}
	char *fname = NULL;		{
		for(UINT32 cc = __strlen((char *)file); cc > 0; --cc){if((file[cc] == '\\') || (file[cc] == '/')){fname = (char *)(file + cc + 1);	break;}}
		if(!fname){fname = (char *)file;}
	}
	Install->NDependencies++;
	Install->Dependencies[Install->NDependencies - 1] = __calloc(1, sizeof(LoadedPeExecutable));		
	*(Install->Dependencies[Install->NDependencies - 1]) = (LoadedPeExecutable){
		.Dependencies = NULL, .Name = __strdup(fname), .NDependencies = 0, .NSections = 0, .Sections = NULL, .This = Exe, .Base = ImageBase, 
		.EntryPoint = ImageBase + (Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mAddressOfEntryPoint: Exe->Fmt.Opt.Pe32Plus->mAddressOfEntryPoint)
	};
	//	Load all relevant Code/Data Sections.
	for(UINT32 cc = 0; cc < Exe->Fmt.Header->mNumberOfSections; ++cc){
		BOOLEAN SectionLoaded = false;
		if(!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeCodeSection, 8) || 
			!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeDefDataSection, 8) || 
			!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeUDefDataSection, 8) || 
			!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeRDefDataSection, 8)
		){
			const UINT64 Offset = __roundup(Exe->Fmt.SectionTable[cc].mVirtualAddress, EFI_PAGE_SIZE);
			void *Temp = LoadSectionPe(this, Exe->Raw, Exe->Fmt.SectionTable[cc].mName);
			if(Temp){
				SectionLoaded = true;
				__memcpy(ImageBase + Offset, Temp, __roundup(Exe->Fmt.SectionTable[cc].mVirtualSize, EFI_PAGE_SIZE));
				uefi_call_wrapper(gBS->FreePages, 0, Temp, __roundup(Exe->Fmt.SectionTable[cc].mVirtualSize, EFI_PAGE_SIZE) / EFI_PAGE_SIZE);
				if(Info){DEBUGPRINT(L"\nLoaded Section %a at Offset %p", Exe->Fmt.SectionTable[cc].mName, (UINT64)(Offset + ImageBase));}
			}
		}else if(!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeImportSection, 8)){
			//	Import Symbols.
			for(UINT32 ImportEntry = 0; ImportEntry < Exe->Fmt.imp.nImports; ++ImportEntry){
				const UINT64 IATOffset = Exe->Fmt.imp.imports[ImportEntry].ImportAddressTableRVA;
				UINT32 *IAT32 = ImageBase + IATOffset;
				UINT64 *IAT64 = ImageBase + IATOffset;
				
				char *LibName = GetAtRVAFromSectionDataPe(
					Exe->Fmt.imp.imports[ImportEntry].NameRVA, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
				if(!LibName){socketfcall(this, close, 0); return NULL;}
				LoadedPeExecutable *Import = NULL;
				if(!(Import = SearchBinary(TreeRoot, LibName))){
					//	Load the Dependency, Generate the Path.
					char *tmp = __strdup((char *)file);
					if(tmp){
						UINT64 tmplen = (UINT64)__strlen(tmp);
						while(tmplen > 0 && tmp[tmplen - 1] != '\\' && tmp[tmplen - 1] != '/'){tmplen--;}
						tmp[tmplen] = '\0';

						UINT32 newLen = tmplen + __strlen(LibName) + 1;
						char *fullPath = __calloc(newLen, sizeof(char));
						__memcpy(fullPath, tmp, tmplen);
						__memcpy(fullPath + tmplen, LibName, __strlen(LibName));

						Import = LoadBinary(fullPath, Info, InfoMax, drive, Install->Dependencies[Install->NDependencies - 1], TreeRoot);
						__free(fullPath);
						__free(tmp);
					}
				}
				if(!Import){
					DEBUGPRINT(L"\nFailed to open Import Library", 0);
					socketfcall(this, close, 0);		return NULL;
				}

				SectionLoaded = true;
				//	Process Export Data.
				DEBUGPRINT(L"\nProcessing Import %llu", (UINT64)ImportEntry);
				if((Exe->Fmt.Opt.Pe32->mMagic == Pe32 || Exe->Fmt.Opt.Pe32->mMagic == Pe32Plus) && !Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry]){
					DEBUGPRINT(L"\nMissing import lookup table for %a", LibName);
					socketfcall(this, close, 0);
					return NULL;
				}
				UINT32 PrintLimit = 64;
				for(UINT32 ImportCounter = 0; ImportCounter < Exe->Fmt.imp.nEntries[ImportEntry]; ++ImportCounter){
					bool OrdinalImport = Exe->Fmt.Opt.Pe32->mMagic == Pe32? 
						Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry][ImportCounter].Bits.ImportByOrdinal: 
						Exe->Fmt.imp.perImport.lookups.ImportLookups64[ImportEntry][ImportCounter].Bits.ImportByOrdinal;
					UINT64 ImportSym = Exe->Fmt.Opt.Pe32->mMagic == Pe32?
						Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry][ImportCounter].Bits.OrdinalNumberOrNameRVA:
						Exe->Fmt.imp.perImport.lookups.ImportLookups64[ImportEntry][ImportCounter].Bits.OrdinalNumberOrNameRVA;
					if(!OrdinalImport){
						PeImportNameEntry *NameEntry = GetAtRVAFromSectionDataPe(
							(UINT32)ImportSym, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
						if(NameEntry){ImportSym = (UINT64)NameEntry->Name;}
					}
					UINT64 Address = 0;
					if(!ResolveExport(Import, OrdinalImport, ImportSym, (char *)ImportSym, &Address)){
						socketfcall(this, close, 0);
						if(OrdinalImport){DEBUGPRINT(L"\nUnresolved import in %a: ordinal %llu", LibName, ImportSym);}
						else{DEBUGPRINT(L"\nUnresolved import in %a: %a", LibName, (ImportSym? (char *)ImportSym: "invalid name RVA"));}
						return NULL;
					}else{
						if(Info){
							if(PrintLimit > 1){
								if(OrdinalImport){DEBUGPRINT(L"\nLoaded Import #%llu\t%p", ImportSym, (UINT64)Address);}
											else{DEBUGPRINT(L"\nLoaded Import \"%a\"\t%p", ImportSym, (UINT64)Address);}
								PrintLimit--;
							}else if(PrintLimit){DEBUGPRINT(L"\nOmitting Additional Imports...", 0);	PrintLimit = 0;}
						}
						if(Exe->Fmt.Opt.Pe32->mMagic == Pe32){IAT32[ImportCounter] = (UINT32)Address;}else{IAT64[ImportCounter] = Address;}
					}
				}
			}
		}
		if(SectionLoaded){
			if((Install->Dependencies[Install->NDependencies - 1]->NSections % 2) == 0){
				if(Install->Dependencies[Install->NDependencies - 1]->Sections){
					Install->Dependencies[Install->NDependencies - 1]->Sections = __realloc(Install->Dependencies[Install->NDependencies - 1]->Sections, 
						Install->Dependencies[Install->NDependencies - 1]->NSections * sizeof(LoadedPeSection), (Install->Dependencies[Install->NDependencies - 1]->NSections + 2) * sizeof(LoadedPeSection));}
				else{Install->Dependencies[Install->NDependencies - 1]->Sections = __calloc(2, sizeof(LoadedPeSection));}
			}
			Install->Dependencies[Install->NDependencies - 1]->Sections[Install->Dependencies[Install->NDependencies - 1]->NSections] = (LoadedPeSection){
				.Base = ImageBase + Exe->Fmt.SectionTable[cc].mVirtualAddress,
				.Limit = __max(Exe->Fmt.SectionTable[cc].mSizeOfRawData, Exe->Fmt.SectionTable[cc].mVirtualSize), .Name = {0}
			};
			__memcpy(Install->Dependencies[Install->NDependencies - 1]->Sections[Install->Dependencies[Install->NDependencies - 1]->NSections].Name, Exe->Fmt.SectionTable[cc].mName, 8);
			Install->Dependencies[Install->NDependencies - 1]->NSections++;
		}
	}
	ResolveReloc(Install->Dependencies[Install->NDependencies - 1]);
	EFI_MEMORY_ATTRIBUTE_PROTOCOL *MemAttrProtocol = NULL;
	EFI_GUID MemAttrGUID = {0xf4560cf6, 0x40ec, 0x4b4a, 0xa1, 0x92, 0xbf, 0x1d, 0x57, 0xd0, 0xb1, 0x89};
	EFI_STATUS Status = uefi_call_wrapper(gBS->LocateProtocol, 0, &MemAttrGUID, NULL, (VOID **)&MemAttrProtocol);
	if(!EFI_ERROR(Status)){
		for(UINT32 cc = 0; cc < Exe->Fmt.Header->mNumberOfSections; ++cc){
			UINT64 Attributes = 0;
			if(!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeCodeSection, 8)){Attributes = EFI_MEMORY_RO;}
			else if(!strncmpa(Exe->Fmt.SectionTable[cc].mName, PeRDefDataSection, 8)){Attributes = EFI_MEMORY_RO | EFI_MEMORY_XP;}
			if(Attributes){
				Status = uefi_call_wrapper(MemAttrProtocol->SetMemoryAttributes, 0, MemAttrProtocol, 
					ImageBase + __roundup(Exe->Fmt.SectionTable[cc].mVirtualAddress, EFI_PAGE_SIZE), 
					__roundup(Exe->Fmt.SectionTable[cc].mVirtualSize, EFI_PAGE_SIZE), Attributes);
				if(EFI_ERROR(Status)){
					DEBUGPRINT(L"\nUnable to update %a Memory Permissions: %r", Exe->Fmt.SectionTable[cc].mName, Status);
				}else if(Info){DEBUGPRINT(L"\nUpdated %a Memory Permissions", Exe->Fmt.SectionTable[cc].mName);}
			}else if(Info){DEBUGPRINT(L"\nNo Memory Permissions to Update for %a", Exe->Fmt.SectionTable[cc].mName);}
		}
	}else{DEBUGPRINT(L"\nUnable to find MemorySetAttribute Protocol", 0);}
	socketfcall(this, close, 0);
	DEBUGPRINT(L"\nBinary [%a]:  [%p:%p]  %llu  %llu\n", (UINT64)Install->Dependencies[Install->NDependencies - 1]->Name, (UINT64)Install->Dependencies[Install->NDependencies - 1]->Base, 
		(UINT64)Install->Dependencies[Install->NDependencies - 1]->EntryPoint, (UINT64)Install->Dependencies[Install->NDependencies - 1]->NDependencies, 
		(UINT64)Install->Dependencies[Install->NDependencies - 1]->NSections);
	return Install->Dependencies[Install->NDependencies - 1];
}


LoadedPeExecutable *LoadExecutable(socket_t *drive, bool Info, UINT32 InfoMax, const char *file){
	LoadedPeExecutable Stub = {0};
	LoadedPeExecutable *Temp = LoadBinary(file, Info, InfoMax, drive, &Stub, &Stub);
	__free(Stub.Dependencies);
	return Temp;
}