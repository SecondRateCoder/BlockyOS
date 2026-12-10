#include "pe.h"

static LoadedPeExecutable_t *SearchBinary(LoadedPeExecutable_t *Root, char *Binary){
    if(!Root || !Binary){return NULL;}
    LoadedPeExecutable_t **Binaries[32] = {0};Binaries[0] = (&Root);
    uint32_t Depth = 0,						Counter[32] = {0};

    while((Depth < 32) && Binaries[Depth]){
        if(strcmp((*Binaries[Depth])->Name, Binary)){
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

static bool ResolveExport(LoadedPeExecutable_t *Import, bool OrdinalImport, uint64_t Ordinal, const char *Name, uint64_t *Address){
	PeExportDirectoryEntry_t *exports = Import->This->Fmt.exp.Export;
	if(!exports || !Import->This->Fmt.exp.RawExportAddresses){return false;}
	uint32_t exportIndex = UINT32_MAX;
	if(OrdinalImport){
		if(Ordinal < exports->mOrdinalBase){return false;}
		exportIndex = (uint32_t)(Ordinal - exports->mOrdinalBase);
		if(exportIndex >= exports->mNTableEntries){return false;}
	}else{
		for(uint32_t i = 0; i < exports->mNNamePointers; ++i){
			uint16_t index = Import->This->Fmt.exp.Ordinals[i];
			if(index >= exports->mNTableEntries){continue;}
			char *exportName = GetAtRVAFromSectionDataPe(
				Import->This->Fmt.exp.NamePointerRVAs[i], PeExportSection,
				Import->This->Fmt.exp.Raw, Import->This->Raw);
			if(exportName && !strcmp(exportName, (char *)Name)){
				exportIndex = index;
				break;
			}
		}
		if(exportIndex == UINT32_MAX){return false;}
	}
	uint32_t exportRVA = Import->This->Fmt.exp.RawExportAddresses[exportIndex].mExportRVA;
	PeRVAnSize_t exportDirectory = Import->This->Fmt.RVAs[0];
	if(!exportRVA || (exportRVA >= exportDirectory.RVA &&
		exportRVA - exportDirectory.RVA < exportDirectory.Size)){return false;}
	*Address = (uint64_t)Import->Base + exportRVA;
	return true;
}

__noinline uint64_t GetExport(LoadedPeExecutable_t *Import, const char *Name){
	uint64_t out = 0;
	return ResolveExport(Import, false, UINT64_MAX, Name, &out)? out: 0;
}

static bool ResolveReloc(LoadedPeExecutable_t *Binary){
	uint8_t *Raw = (uint8_t *)Binary->This->Fmt.reloc.data.Raw;
	if(!Raw){_DebugPrintf("\nNo Relocations", 0); return false;}

	const uint64_t PreferredBase = Binary->This->Fmt.Opt.Pe32->mMagic == Pe32? Binary->This->Fmt.Opt.Pe32->mImageBase: Binary->This->Fmt.Opt.Pe32Plus->mImageBase, 
				Delta = (uint64_t)Binary->Base - PreferredBase, RelSectionSize = FindSectionPe(Binary->This->Raw, PeRelocDataSection)->mSizeOfRawData;
	if(Delta == 0){return true;}

	uint32_t Offset = 0, Ctr = 0;
	while((Offset + sizeof(PeBaseRelocationBlock_t)) <= RelSectionSize){
		Ctr++;
		PeBaseRelocationBlock_t *RB = (PeBaseRelocationBlock_t *)(Raw + Offset);
		if(Offset + RB->BlockSize > RelSectionSize){_DebugPrintf("\nReloc Directory Overrun", 0);	return false;}	//	overruns directory
		if(RB->BlockSize < sizeof(PeBaseRelocationBlock_t)){_DebugPrintf("\nReloc Malformed", 0);		break;}	//	malformed/terminator
		const uint32_t Count = (RB->BlockSize - sizeof(PeBaseRelocationBlock_t)) / sizeof(PeRelocationEntry_t);
		PeRelocationEntry_t *E = (PeRelocationEntry_t *)(Raw + Offset + sizeof(PeBaseRelocationBlock_t));

		for(uint32_t i = 0; i < Count; ++i){
			uint8_t *Target = (uint8_t *)Binary->Base + RB->PageRVA + E[i].Offset;
			switch(E[i].Type){
				case PE_REL_ABSOLUTE:	{break;}
				case PE_REL_HIGH:		{*(uint16_t *)Target += (uint16_t)(Delta >> 16);	break;}
				case PE_REL_LOW:		{*(uint16_t *)Target += (uint16_t)Delta;			break;}
				case PE_REL_HIGHLOW:	{*(uint32_t *)Target += (uint32_t)Delta;			break;}
				case PE_REL_DIR64:		{*(uint64_t *)Target += Delta;						break;}
				default:				{_DebugPrintf("\nUnsupported reloc type", 0);		return false;}
			}
		}
		Offset += RB->BlockSize;
	}
	_DebugPrintf("\nProcessed %llu Relocations", (uint64_t)Ctr);
	return true;
}


static LoadedPeExecutable_t *LoadBinary(const char *file, bool Info, uint32_t InfoMax, rawenv re, conf_fsroot *root, LoadedPeExecutable_t *Root){
	char *largs = "f";	fhandle *f = floadh(re, root, (char *)file, largs);
	if(!f){
		_DebugPrintf("\nFailed to Binary File %s", file);
		return NULL;
	}else{_DebugPrintf("\nOpened Binary File %s", file);}
	ExpandedPeExecutable_t *Exe = ExpandPeExecutableFormat(re, f);
	if(Info){PrintPeExecutableFormat(Exe, re, InfoMax);}
	void *ImageBase = AllocatePages(InvalidPointer, __roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), EFI_PAGE_SIZE), 
		ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));
	memset(ImageBase, 0, __roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), EFI_PAGE_SIZE));
	_DebugPrintf("\nAllocated Executable %s at Address 0x%0z", file, ImageBase);
	if((Root->NDependencies % 2) == 0){
		if(Root->Dependencies){
			Root->Dependencies = (LoadedPeExecutable_t **)mrealloc(Root->Dependencies, (Root->NDependencies + 2) * sizeof(LoadedPeExecutable_t *));}
		else{Root->Dependencies = (LoadedPeExecutable_t **)mcalloc(2, sizeof(LoadedPeExecutable_t *));}
	}
	char *fname = NULL;		{
		for(uint32_t cc = strlen((char *)file); cc > 0; --cc){if((file[cc] == '\\') || (file[cc] == '/')){fname = (char *)(file + cc + 1);	break;}}
		if(!fname){fname = (char *)file;}
	}
	Root->NDependencies++;
	Root->Dependencies[Root->NDependencies - 1] = mcalloc(1, sizeof(LoadedPeExecutable_t));		
	*(Root->Dependencies[Root->NDependencies - 1]) = (LoadedPeExecutable_t){
		.Dependencies = NULL, .Name = strdup(fname), .NDependencies = 0, .NSections = 0, .Sections = NULL, .This = Exe, .Base = ImageBase, 
		.EntryPoint = ImageBase + (Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mAddressOfEntryPoint: Exe->Fmt.Opt.Pe32Plus->mAddressOfEntryPoint)
	};
	//	Load all relevant Code/Data Sections.
	for(uint32_t cc = 0; cc < Exe->Fmt.Header->mNumberOfSections; ++cc){
		BOOLEAN SectionLoaded = false;
		if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeCodeSection, 8) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeDefDataSection, 8) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeUDefDataSection, 8) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeRDefDataSection, 8)
		){
			const uint64_t Offset = __roundup(Exe->Fmt.SectionTable[cc].mVirtualAddress, EFI_PAGE_SIZE);
			void *Temp = LoadSectionPe(re, f, Exe->Raw, Exe->Fmt.SectionTable[cc].mName);
			if(Temp){
				SectionLoaded = true;
				memcpy(ImageBase + Offset, Temp, __roundup(Exe->Fmt.SectionTable[cc].mVirtualSize, EFI_PAGE_SIZE));	FreePages(Temp);
				if(Info){_DebugPrintf("\nLoaded Section %s at Offset 0x%0z", Exe->Fmt.SectionTable[cc].mName, (uint64_t)(Offset + ImageBase));}
			}
		}else if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeImportSection, 8)){
			//	Import Symbols.
			for(uint32_t ImportEntry = 0; ImportEntry < Exe->Fmt.imp.nImports; ++ImportEntry){
				const uint64_t IATOffset = Exe->Fmt.imp.imports[ImportEntry].ImportAddressTableRVA;
				uint32_t *IAT32 = ImageBase + IATOffset;
				uint64_t *IAT64 = ImageBase + IATOffset;
				
				char *LibName = GetAtRVAFromSectionDataPe(
					Exe->Fmt.imp.imports[ImportEntry].NameRVA, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
				if(!LibName){return NULL;}
				LoadedPeExecutable_t *Import = NULL;
				if(!(Import = SearchBinary(Root, LibName))){
					//	Load the Dependency, Generate the Path.
					char *tmp = strdup((char *)file);
					if(tmp){
						uint64_t tmplen = (uint64_t)strlen(tmp);
						while(tmplen > 0 && tmp[tmplen - 1] != '\\' && tmp[tmplen - 1] != '/'){tmplen--;}
						tmp[tmplen] = '\0';

						uint32_t newLen = tmplen + strlen(LibName) + 1;
						char *fullPath = (char *)mcalloc(newLen, sizeof(char));
						memcpy(fullPath, tmp, tmplen);
						memcpy(fullPath + tmplen, LibName, strlen(LibName));

						Import = LoadBinary(fullPath, Info, InfoMax, re, root, Root->Dependencies[Root->NDependencies - 1]);
						mfree(fullPath);
						mfree(tmp);
					}
				}
				if(!Import){
					_DebugPrintf("\nFailed to open Import Library", 0);
					fuloadh(re, f);	return NULL;
				}

				SectionLoaded = true;
				//	Process Export Data.
				_DebugPrintf("\nProcessing Import %llu", (uint64_t)ImportEntry);
				if((Exe->Fmt.Opt.Pe32->mMagic == Pe32 || Exe->Fmt.Opt.Pe32->mMagic == Pe32Plus) && !Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry]){
					_DebugPrintf("\nMissing import lookup table for %s", LibName);
					fuloadh(re, f);	return NULL;
				}
				uint32_t PrintLimit = 64;
				for(uint32_t ImportCounter = 0; ImportCounter < Exe->Fmt.imp.nEntries[ImportEntry]; ++ImportCounter){
					bool OrdinalImport = Exe->Fmt.Opt.Pe32->mMagic == Pe32? 
						Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry][ImportCounter].Bits.ImportByOrdinal: 
						Exe->Fmt.imp.perImport.lookups.ImportLookups64[ImportEntry][ImportCounter].Bits.ImportByOrdinal;
					uint64_t ImportSym = Exe->Fmt.Opt.Pe32->mMagic == Pe32?
						Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry][ImportCounter].Bits.OrdinalNumberOrNameRVA:
						Exe->Fmt.imp.perImport.lookups.ImportLookups64[ImportEntry][ImportCounter].Bits.OrdinalNumberOrNameRVA;
					if(!OrdinalImport){
						PeImportNameEntry_t *NameEntry = GetAtRVAFromSectionDataPe(
							(uint32_t)ImportSym, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
						if(NameEntry){ImportSym = (uint64_t)NameEntry->Name;}
					}
					uint64_t Address = 0;
					if(!ResolveExport(Import, OrdinalImport, ImportSym, (char *)ImportSym, &Address)){	fuloadh(re, f);
						if(OrdinalImport){_DebugPrintf("\nUnresolved import in %s: ordinal %llu", LibName, ImportSym);}
						else{_DebugPrintf("\nUnresolved import in %s: %s", LibName, (ImportSym? (char *)ImportSym: "invalid name RVA"));}
						return NULL;
					}else{
						if(Info){
							if(PrintLimit > 1){
								if(OrdinalImport){_DebugPrintf("\nLoaded Import #%llu\t0x%0z", ImportSym, (uint64_t)Address);}
											else{_DebugPrintf("\nLoaded Import \"%s\"\t0x%0z", ImportSym, (uint64_t)Address);}
								PrintLimit--;
							}else if(PrintLimit){_DebugPrintf("\nOmitting Additional Imports...", 0);	PrintLimit = 0;}
						}
						if(Exe->Fmt.Opt.Pe32->mMagic == Pe32){IAT32[ImportCounter] = (uint32_t)Address;}else{IAT64[ImportCounter] = Address;}
					}
				}
			}
		}
		if(SectionLoaded){
			if((Root->Dependencies[Root->NDependencies - 1]->NSections % 2) == 0){
				if(Root->Dependencies[Root->NDependencies - 1]->Sections){
					Root->Dependencies[Root->NDependencies - 1]->Sections = (LoadedPeSection_t *)mrealloc(Root->Dependencies[Root->NDependencies - 1]->Sections, 
						(Root->Dependencies[Root->NDependencies - 1]->NSections + 2) * sizeof(LoadedPeSection_t));}
				else{Root->Dependencies[Root->NDependencies - 1]->Sections = (LoadedPeSection_t *)mcalloc(2, sizeof(LoadedPeSection_t));}
			}
			Root->Dependencies[Root->NDependencies - 1]->Sections[Root->Dependencies[Root->NDependencies - 1]->NSections] = (LoadedPeSection_t){
				.Base = ImageBase + Exe->Fmt.SectionTable[cc].mVirtualAddress,
				.Limit = __max(Exe->Fmt.SectionTable[cc].mSizeOfRawData, Exe->Fmt.SectionTable[cc].mVirtualSize), .Name = {0}
			};
			memcpy(Root->Dependencies[Root->NDependencies - 1]->Sections[Root->Dependencies[Root->NDependencies - 1]->NSections].Name, Exe->Fmt.SectionTable[cc].mName, 8);
			Root->Dependencies[Root->NDependencies - 1]->NSections++;
		}
	}
	ResolveReloc(Root->Dependencies[Root->NDependencies - 1]);
	// if(!EFI_ERROR(Status)){
	// 	for(uint32_t cc = 0; cc < Exe->Fmt.Header->mNumberOfSections; ++cc){
	// 		uint64_t Attributes = 0;
	// 		if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeCodeSection, 8)){Attributes = EFI_MEMORY_RO;}
	// 		else if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeRDefDataSection, 8)){Attributes = EFI_MEMORY_RO | EFI_MEMORY_XP;}
	// 		if(Attributes){
	// 			Status = uefi_call_wrapper(MemAttrProtocol->SetMemoryAttributes, 0, MemAttrProtocol, 
	// 				ImageBase + __roundup(Exe->Fmt.SectionTable[cc].mVirtualAddress, EFI_PAGE_SIZE), 
	// 				__roundup(Exe->Fmt.SectionTable[cc].mVirtualSize, EFI_PAGE_SIZE), Attributes);
	// 			if(EFI_ERROR(Status)){
	// 				_DebugPrintf("\nUnable to update %s Memory Permissions: %r", Exe->Fmt.SectionTable[cc].mName, Status);
	// 			}else if(Info){_DebugPrintf("\nUpdated %s Memory Permissions", Exe->Fmt.SectionTable[cc].mName);}
	// 		}else if(Info){_DebugPrintf("\nNo Memory Permissions to Update for %s", Exe->Fmt.SectionTable[cc].mName);}
	// 	}
	// }else{_DebugPrintf("\nUnable to find MemorySetAttribute Protocol", 0);}
	fuloadh(re, f);
	_DebugPrintf("\nBinary [%s]:  [0x%0z:0x%0z]  %llu  %llu\n", (uint64_t)Root->Dependencies[Root->NDependencies - 1]->Name, (uint64_t)Root->Dependencies[Root->NDependencies - 1]->Base, 
		(uint64_t)Root->Dependencies[Root->NDependencies - 1]->EntryPoint, (uint64_t)Root->Dependencies[Root->NDependencies - 1]->NDependencies, 
		(uint64_t)Root->Dependencies[Root->NDependencies - 1]->NSections);
	return Root->Dependencies[Root->NDependencies - 1];
}


LoadedPeExecutable_t *LoadExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file){
	LoadedPeExecutable_t Stub = {0};
	LoadedPeExecutable_t *Temp = LoadBinary(file, Info, InfoMax, re, root, &Stub);
	mfree(Stub.Dependencies);
	return Temp;
}