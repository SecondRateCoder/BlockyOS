#include "pe.h"

static LoadedPeExecutable *SearchBinary(LoadedPeExecutable *Root, char *Binary){
    if(!Root || !Binary){return NULL;}
	_DebugPrintf("\nSearching Binary:\t%s", Binary);
    LoadedPeExecutable **Binaries[32] = {0};Binaries[0] = (&Root);
    uint32_t Depth = 0,						Counter[32] = {0};

    while((Depth < 32) && Binaries[Depth]){
        if(memcmp((*Binaries[Depth])->Name, Binary, strlen(Binary))){
            if((Counter[Depth] < (*Binaries[Depth])->NDependencies) && (*Binaries[Depth])->Dependencies){
                if((*Binaries[Depth])->Dependencies[Counter[Depth]]){
                    Binaries[Depth + 1] = &((*Binaries[Depth])->Dependencies[Counter[Depth]]);
                    Counter[Depth]++;
                    Depth++;
                }else{Counter[Depth]++;}
            }else{
                Binaries[Depth] = NULL;
                Counter[Depth] = 0;
                if(Depth > 0){Depth--;}else{break;}
            }
        }else{_DebugPrintf("\tBinary:\t0x%0z:%s", (*Binaries[Depth]),(*Binaries[Depth])->Name);	return *(Binaries[Depth]);}
    }
	_DebugPrintf("\tCouldn't find Binary", Binary);
    return NULL;
}

static bool ResolveExport(LoadedPeExecutable *Import, bool OrdinalImport, uint64_t Ordinal, const char *Name, uint64_t *Address){
	PeExportDirectoryEntry *exports = Import->This->Fmt.exp.Export;
	if(!exports || !Import->This->Fmt.exp.RawExportAddresses){return false;}
	uint32_t exportIndex = UINT32_MAX;
	if(OrdinalImport){
		if(Ordinal < exports->mOrdinalBase){_DebugPrintf("\tOrdinal Underflow");	return false;}
		exportIndex = (uint32_t)(Ordinal - exports->mOrdinalBase);
		if(exportIndex >= exports->mNTableEntries){_DebugPrintf("\tOrdinal Table Exhausted");	return false;}
		_DebugPrintf("0x%0z ", Ordinal);
	}else{
		for(uint32_t i = 0; i < exports->mNNamePointers; ++i){
			uint16_t index = Import->This->Fmt.exp.Ordinals[i];
			if(index >= exports->mNTableEntries){continue;}
			char *exportName = GetAtRVAFromSectionDataPe(
				Import->This->Fmt.exp.NamePointerRVAs[i], PeExportSection, Import->This->Fmt.exp.Raw, Import->This->Raw);
			if(exportName && !memcmp(exportName, (char *)Name, strlen((char *)Name))){exportIndex = index;	break;}
		}
		if(exportIndex == UINT32_MAX){_DebugPrintf("\tExport Table Exhausted");	return false;}
	}
	uint32_t exportRVA = Import->This->Fmt.exp.RawExportAddresses[exportIndex].mExportRVA;
	PeRVAnSize exportDirectory = Import->This->Fmt.RVAs[0];
	if(!exportRVA || (exportRVA >= exportDirectory.RVA &&
		exportRVA - exportDirectory.RVA < exportDirectory.Size)){_DebugPrintf("\tNo Export Directory");	return false;}
	*Address = (uint64_t)Import->Base + exportRVA;
<<<<<<< Updated upstream
	_DebugPrintf("\nImport[0x%0z:%s]:\t\t0x%0z", Ordinal, Name, *Address);
=======
	_DebugPrintf("\nImport[0x%0z:%s]:\t0x%0z", Ordinal, Name, *Address);
>>>>>>> Stashed changes
	return true;
}

__noinline uint64_t GetExport(LoadedPeExecutable *Import, const char *Name){
	volatile uint64_t out = 0;
	ResolveExport(Import, false, UINT64_MAX, Name, (uint64_t *)&out);
	return out;
}

static bool ResolveReloc(LoadedPeExecutable *Binary){
	_DebugPrintf("\nProcessing Relocations:\t%z", (uint64_t)Binary->This->Fmt.reloc.nRelocationBlocks);
	uint8_t *Raw = (uint8_t *)Binary->This->Fmt.reloc.data.Raw;
	if(!Raw || !Binary->This->Fmt.reloc.nRelocationBlocks){_DebugPrintf("\nNo Relocations"); return false;}

	const uint64_t PreferredBase = Binary->This->Fmt.Opt.Pe32->mMagic == Pe32? Binary->This->Fmt.Opt.Pe32->mImageBase: Binary->This->Fmt.Opt.Pe32Plus->mImageBase, 
				Delta = (uint64_t)Binary->Base - PreferredBase, RelSectionSize = FindSectionPe(Binary->This->Raw, PeRelocDataSection)->mSizeOfRawData;
	if(Delta == 0){return true;}

	uint32_t Offset = 0, Ctr = 0;
	while((Offset + sizeof(PeBaseRelocationBlock)) <= RelSectionSize){
		Ctr++;
		PeBaseRelocationBlock *RB = (PeBaseRelocationBlock *)(Raw + Offset);
		if(Offset + RB->BlockSize > RelSectionSize){_DebugPrintf("\nReloc Directory Overrun");	return false;}	//	overruns directory
		if(RB->BlockSize < sizeof(PeBaseRelocationBlock)){_DebugPrintf("\nReloc Malformed");		break;}	//	malformed/terminator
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
				default:				{_DebugPrintf("\nUnsupported reloc type");		return false;}
			}
		}
		Offset += RB->BlockSize;
	}
	_DebugPrintf("\nProcessed %z Relocations", (uint64_t)Ctr);
	return true;
}


static LoadedPeExecutable *LoadBinary(const char *file, bool Info, uint32_t InfoMax, rawenv re, conf_fsroot *root, LoadedPeExecutable *Install, LoadedPeExecutable *TreeRoot){
	char *largs = "f";	fhandle *f = floadh(re, root, (char *)file, largs);
	if(!f){
		_DebugPrintf("\nFailed to open Pe File %s", file);
		return NULL;
	}else{_DebugPrintf("\nOpened Binary File %s", file);}
	ExpandedPeExecutable *Exe = ExpandPeExecutableFormat(f);
	if(Info){PrintPeExecutableFormat(Exe, InfoMax);}
	const uint64_t nbytes = __roundup((Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mSizeOfImage: Exe->Fmt.Opt.Pe32Plus->mSizeOfImage), PAGE_SIZE);
	void *ImageBase = AllocatePages(InvalidPointer, nbytes, ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));
	_DebugPrintf("\nAllocated Executable %s at Address 0x%0z:%z", file, ImageBase, nbytes);
	if((Install->NDependencies % 2) == 0){
		if(Install->Dependencies){
			Install->Dependencies = (LoadedPeExecutable **)mrealloc(Install->Dependencies, (Install->NDependencies + 2) * sizeof(LoadedPeExecutable *));}
		else{Install->Dependencies = (LoadedPeExecutable **)mcalloc(2, sizeof(LoadedPeExecutable *));}
	}
	char *fname = NULL;		{
		for(uint32_t cc = strlen((char *)file); cc > 0; --cc){if((file[cc] == '\\') || (file[cc] == '/')){fname = (char *)(file + cc + 1);	break;}}
		if(!fname){fname = (char *)file;}
	}
	Install->Dependencies[Install->NDependencies] = (LoadedPeExecutable *)mcalloc(1, sizeof(LoadedPeExecutable));
	LoadedPeExecutable *This = Install->Dependencies[Install->NDependencies];
	Install->NDependencies++;
	*This = (LoadedPeExecutable){
		.Dependencies = NULL, .Name = strdup(fname), .NDependencies = 0, .NSections = 0, .Sections = NULL, .This = Exe, .Base = ImageBase, 
		.EntryPoint = ImageBase + (Exe->Fmt.Opt.Pe32->mMagic == Pe32? Exe->Fmt.Opt.Pe32->mAddressOfEntryPoint: Exe->Fmt.Opt.Pe32Plus->mAddressOfEntryPoint)};
	_DebugPrintf("\tLoading Sections:\t%z", (uint64_t)Exe->Fmt.Header->mNumberOfSections);
	//	Load all relevant Code/Data Sections.
	for(uint32_t cc = 0; cc < Exe->Fmt.Header->mNumberOfSections; ++cc){
		bool SectionLoaded = false;
		if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeCodeSection, sizeof(PeCodeSection) - 1) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeDefDataSection, sizeof(PeDefDataSection) - 1) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeRDefDataSection, sizeof(PeRDefDataSection) - 1) || 
			!strncmp(Exe->Fmt.SectionTable[cc].mName, PeUDefDataSection, sizeof(PeUDefDataSection) - 1)
		){
			const uint64_t Offset = __roundup(Exe->Fmt.SectionTable[cc].mVirtualAddress, PAGE_SIZE);
			if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeUDefDataSection, sizeof(PeUDefDataSection) - 1)){
				memset(ImageBase + Offset, 0, Exe->Fmt.SectionTable[cc].mVirtualSize);
			}else{
				void *Temp = LoadSectionPe(f, Exe->Raw, Exe->Fmt.SectionTable[cc].mName);
				if(Temp){SectionLoaded = true;	memcpy(ImageBase + Offset, Temp, Exe->Fmt.SectionTable[cc].mVirtualSize);
					mfree(Temp);}else{_DebugPrintf("\nSection has no Size");}
			}
		}else if(!strncmp(Exe->Fmt.SectionTable[cc].mName, PeImportSection, sizeof(PeImportSection) - 1)){
			//	Import Symbols.
			_DebugPrintf("\nProcessing Imports:\t%z", (uint64_t)Exe->Fmt.imp.nImports);
			for(uint32_t ImportEntry = 0; ImportEntry < Exe->Fmt.imp.nImports; ++ImportEntry){
				const uint64_t IATOffset = Exe->Fmt.imp.imports[ImportEntry].ImportAddressTableRVA;
				uint32_t *IAT32 = ImageBase + IATOffset;	uint64_t *IAT64 = ImageBase + IATOffset;
				_DebugPrintf("\n\tImport[%z]\tIAT:\t0x%0z", ImportEntry, IAT32);
				char *LibName = GetAtRVAFromSectionDataPe(Exe->Fmt.imp.imports[ImportEntry].NameRVA, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
				if(!LibName){_DebugPrintf("\tInvalid Import Name RVA");	return NULL;}
				LoadedPeExecutable *Import = NULL;
				if(!(Import = SearchBinary(TreeRoot, LibName))){_DebugPrintf("\nCold-loading Binary");
					char *tmp = strdup((char *)file);	if(tmp){
						uint64_t tmplen = (uint64_t)strlen(tmp) + 1;
						while(tmplen > 0 && tmp[tmplen - 1] != '\\' && tmp[tmplen - 1] != '/'){tmplen--;}	tmp[tmplen] = '\0';
						uint32_t newLen = tmplen + strlen(LibName) + 1;
						char *fullPath = (char *)mcalloc(newLen, sizeof(char));
						memcpy(fullPath, tmp, tmplen);	memcpy(fullPath + tmplen, LibName, strlen(LibName));
						Import = LoadBinary(fullPath, Info, InfoMax, re, root, This, TreeRoot);
						mfree(fullPath);	mfree(tmp);
					}
				}else{_DebugPrintf("\nImport\t0x%0z:%s", Import, Import->Name);}
				if(!Import){_DebugPrintf("\nFailed to open Import Library");	fuloadh(f);	return NULL;}
				SectionLoaded = true;
				//	Process Export Data.
				_DebugPrintf("\nProcessing Import %z", (uint64_t)ImportEntry);
				if((Exe->Fmt.Opt.Pe32->mMagic == Pe32 || Exe->Fmt.Opt.Pe32->mMagic == Pe32Plus) && !Exe->Fmt.imp.perImport.lookups.ImportLookups32[ImportEntry]){
					_DebugPrintf("\nMissing import lookup table for %s", LibName);
					fuloadh(f);	return NULL;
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
						PeImportNameEntry *NameEntry = GetAtRVAFromSectionDataPe(
							(uint32_t)ImportSym, PeImportSection, Exe->Fmt.imp.Raw, Exe->Raw);
						if(NameEntry){ImportSym = (uint64_t)NameEntry->Name;}
					}
					uint64_t Address = 0;
					if(!ResolveExport(Import, OrdinalImport, ImportSym, (char *)ImportSym, &Address)){
						if(OrdinalImport){_DebugPrintf("\nUnresolved import in %s: ordinal %z", LibName, ImportSym);}
						else{_DebugPrintf("\nUnresolved import in %s: %s", LibName, (ImportSym? (char *)ImportSym: "invalid name RVA"));}
						fuloadh(f);	return NULL;
					}else{
						if(Info){
							if(PrintLimit > 1){
								if(OrdinalImport){_DebugPrintf("\nLoaded Import #%z\t0x%0z", ImportSym, (uint64_t)Address);}
											else{_DebugPrintf("\nLoaded Import \"%s\"\t0x%0z", ImportSym, (uint64_t)Address);}
								PrintLimit--;
							}else if(PrintLimit){_DebugPrintf("\nOmitting Additional Imports...");	PrintLimit = 0;}
						}
						if(Exe->Fmt.Opt.Pe32->mMagic == Pe32){IAT32[ImportCounter] = (uint32_t)Address;}else{IAT64[ImportCounter] = Address;}
					}
				}
			}
		}else{_DebugPrintf("\nSkipping:\t%s", Exe->Fmt.SectionTable[cc].mName);}
		if(SectionLoaded){
			if((This->NSections % 2) == 0){
				This->Sections = (LoadedPeSection *)mrealloc(This->Sections, 
					(This->NSections + 2) * sizeof(LoadedPeSection));}
			LoadedPeSection *sec = This->Sections + This->NSections;
			*sec = (LoadedPeSection){
				.Base = ImageBase + Exe->Fmt.SectionTable[cc].mVirtualAddress, .Limit = (uint64_t)ImageBase + Exe->Fmt.SectionTable[cc].mVirtualSize, .Name = {0}};
			memcpy(sec->Name, Exe->Fmt.SectionTable[cc].mName, strlen(Exe->Fmt.SectionTable[cc].mName));
			const uint64_t base = (uint64_t)sec->Base, limit = sec->Limit;	const char *name = sec->Name;
			_DebugPrintf("\n\t[%z:%s]: {.b: 0x%0z, .l: 0x%0z}", cc, name, base, limit);
			This->NSections++;
		}
	}
	ResolveReloc(This);
	_DebugPrintf("\nBIN[%s]:  [0x%0z:0x%0z]\t%z\t%z", (uint64_t)This->Name, (uint64_t)This->Base, 
		(uint64_t)This->EntryPoint, (uint64_t)This->NDependencies, 
		(uint64_t)This->NSections);		fuloadh(f);
	return This;
}

LoadedPeExecutable *BindExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file, LoadedPeExecutable *Root){
	return LoadBinary(file, Info, InfoMax, re, root, Root, Root);}

LoadedPeExecutable *LoadExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file){
	LoadedPeExecutable Stub = {0};
	LoadedPeExecutable *Temp = LoadBinary(file, Info, InfoMax, re, root, &Stub, &Stub);
	mfree(Stub.Dependencies);
	return Temp;
}

void UnloadExecutable(LoadedPeExecutable *this){
	mfree(this->Name);
	mfree(this->Base);
	mfree(this->Sections);
	while(this->NDependencies--){
		UnloadExecutable(this->Dependencies[this->NDependencies]);}
	mfree(this->This->Raw);
	mfree(this->This->Fmt.exp.Raw);

	mfree(this->This->Fmt.imp.Raw);
	mfree(this->This->Fmt.imp.nEntries);

	mfree(this->This->Fmt.exception.Raw);

	mfree(this->This->Fmt.rsrc.Raw);
	
	mfree(this->This->Fmt.reloc.data.Raw);
#ifdef FORCE_LOCAL_EXEC
	fuloadh(this->This->fh);
#else
	fuloadh((fhandle *)this->This->sck);
#endif
	mfree(this);
}