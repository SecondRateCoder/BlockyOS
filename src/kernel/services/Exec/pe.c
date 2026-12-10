#include "pe.h"
#include "kernel/services/Media/service.h"

void *ReadPeExecutableHeader(rawenv re, fhandle *fh){
	if(!fh){return NULL;}
	uint32_t Offset = 0, Bytes;
	
	//	Read off the Header Offset.
	_fseek(fh, PeHeaderOffsetAddress);
	void *adr = NULL;	_fread(re, fh, sizeof(uint32_t), &adr);
	if(!adr){return NULL;}else{Offset = (uint32_t)*(uint64_t *)adr;	mfree(adr);}

	// Read the COFF header so the complete image-header size can be calculated.
	_fseek(fh, Offset);	mfree(adr);
	void *hdr = NULL;	_fread(re, fh, sizeof(PeHeader_t), &hdr);
	if(!hdr){return NULL;}
	PeHeader_t peHeader = *(PeHeader_t *)hdr;	mfree(hdr);
	const uint16_t nSections = peHeader.mNumberOfSections, optionalHeaderSize = peHeader.mSizeOfOptionalHeader;

	//	Read off the Optional Header Magic.
	void *opttype = NULL;
	_fseek(fh, Offset + sizeof(PeHeader_t) + __offsetof(Pe32OptionalHeader_t, mMagic));
	_fread(re, fh, sizeof(PeOptionalHeaderType_t), &opttype);
	if(!opttype){return NULL;}
	switch(*((PeOptionalHeaderType_t *)opttype)){
		case Pe32:		{mfree(opttype);
			Bytes = sizeof(PeHeader_t) + optionalHeaderSize +
				nSections * sizeof(PeImageSectionHeader_t);
			break;
		} case Pe32Plus:{mfree(opttype);
			Bytes = sizeof(PeHeader_t) + optionalHeaderSize +
				nSections * sizeof(PeImageSectionHeader_t);
			break;
		} default:		{mfree(opttype);	return NULL;}
	}
	if(Bytes){
		void *opt = NULL;	_fseek(fh, Offset);
		_fread(re, fh, Bytes, &opt);
		if(opt){return opt;}
	}
	return NULL;
}

uint32_t RvaToFileOffsetPe(uint32_t rva, PeImageSectionHeader_t *Section){
	uint32_t startRVA = Section->mVirtualAddress;
	uint32_t endRVA = startRVA + Section->mVirtualSize;
	// Does the RVA live inside this section's virtual memory block?
	if(rva >= startRVA && rva < endRVA){
		// Check if the section actually contains data on disk
		if(Section->mPointerToRawData == 0){return 0;}
		return (rva - startRVA) + Section->mPointerToRawData;
	}
    return 0;
}

PeImageSectionHeader_t *FindSectionPe(void *header, char name[8]){
	DecodePeExecutableHeader(header);
	for(uint32_t cc = 0; cc < PH->mNumberOfSections; ++cc){
		if(!strncmp(PISHs[cc].mName, name, 8)){return (PISHs + cc);}}
	return NULL;
}

void *GetAtRVAFromSectionDataPe(uint32_t RVA, char name[8], void *data, void *header){
    PeImageSectionHeader_t *Section = FindSectionPe(header, name);
    if(Section){
		if(RVA < Section->mVirtualAddress){return NULL;}
		uint32_t sectionOffset = RVA - Section->mVirtualAddress;
		if(sectionOffset >= Section->mSizeOfRawData){return NULL;}
		return (uint8_t *)data + sectionOffset;
	}else{return NULL;}
}

void *ReadAtRVAFromSectionPe(rawenv re, fhandle *fh, uint32_t RVA, uint32_t Size, char name[8], void *header){
	PeImageSectionHeader_t *Section = FindSectionPe(header, name);
	if(Section){
		uint32_t Address = RvaToFileOffsetPe(RVA, Section);
		if(Address){
			void *out = NULL;	_fseek(fh, Address);
			_fread(re, fh, Section->mSizeOfRawData, &out);
			return out;
		}
	}
	return NULL;
}

void *ReadSectionPe(rawenv re, fhandle *fh, void *header, char name[8]){
	DecodePeExecutableHeader(header);
	PeImageSectionHeader_t *section = FindSectionPe(header, name);
	if(section){
		uint32_t Address = section->mPointerToRawData;
		if(section->mSizeOfRawData){
			void *out = NULL;	_fseek(fh, Address);
			_fread(re, fh, section->mSizeOfRawData, &out);
			return out;
		}else{return NULL;}
	}
	return NULL;
}

void *LoadSectionPe(rawenv re, fhandle *fh, void *header, char name[8]){
	DecodePeExecutableHeader(header);
	PeImageSectionHeader_t *section = FindSectionPe(header, name);
	if(section && section->mVirtualSize){
		void *sec = ReadSectionPe(re, fh, header, name);
		return (void *)mrealloc(sec, section->mVirtualSize);
	}
	return NULL;
}

ExpandedPeExecutable_t *ExpandPeExecutableFormat(rawenv re, fhandle *fh){
	void *header = ReadPeExecutableHeader(re, fh);
	DecodePeExecutableHeader(header);

	ExpandedPeExecutable_t *out = (ExpandedPeExecutable_t *)mcalloc(sizeof(ExpandedPeExecutable_t), 1);

	PeExportDirectoryEntry_t *exports = ReadSectionPe(re, fh, header, PeExportSection);
	// These are RVA Pointers to Various Names in the Export Name Table.
	uint32_t *NamePointerRVAs = exports? GetAtRVAFromSectionDataPe(exports->mNamePointerRVA, PeExportSection, exports, header): NULL;
	//	Indices of Various Addresses Exported in the Export Directory Table.
	//	Subtract the Ordinal Base from the Digit.
	uint16_t *OrdinalPointerRVAs = exports? GetAtRVAFromSectionDataPe(exports->OrdinalPointerRVA, PeExportSection, exports, header): NULL;
	// if(exports){for(uint32_t cc = 0; cc < exports->mNNamePointers; ++cc){OrdinalPointerRVAs[cc] -= exports->mOrdinalBase;}}
	PeExportAddressEntry_t *exportAddressTable = exports? GetAtRVAFromSectionDataPe(exports->mExportTableRVA, PeExportSection, exports, header): NULL;

	PeImportDirectoryEntry_t *imports = ReadSectionPe(re, fh, header, PeImportSection);
	uint32_t nImports = 0;
	if(imports){while(memcmp(imports + nImports, (uint8_t[sizeof(PeImportDirectoryEntry_t)]){0}, sizeof(PeImportDirectoryEntry_t))){++nImports;}}
	uint32_t *nEntries = (uint32_t *)mcalloc(nImports, sizeof(uint32_t));
	PeImportLookupEntry32_t **ImportLookups32 = NULL;
	if(imports){ImportLookups32 = (PeImportLookupEntry32_t **)mcalloc(POH->mMagic == Pe32? sizeof(PeImportLookupEntry32_t *): sizeof(PeImportLookupEntry64_t *), nImports);}
	PeImportLookupEntry64_t **ImportLookups64 = (PeImportLookupEntry64_t **)ImportLookups32;
	if(imports){
		for(uint32_t cc = 0; cc < nImports; ++cc){
			uint32_t lookupRVA = imports[cc].ImportLookupTableRVA ?
				imports[cc].ImportLookupTableRVA : imports[cc].ImportAddressTableRVA;
			if(POH->mMagic == Pe32){
				ImportLookups32[cc] = GetAtRVAFromSectionDataPe(lookupRVA, PeImportSection, imports, header);
			}else{ImportLookups64[cc] = GetAtRVAFromSectionDataPe(lookupRVA, PeImportSection, imports, header);}
			if(!ImportLookups32[cc]){continue;}
			uint32_t cc_ = 0;
			if(POH->mMagic == Pe32){
				while(memcmp(ImportLookups32[cc] + cc_, (uint8_t[sizeof(PeImportLookupEntry32_t)]){0}, sizeof(PeImportLookupEntry32_t))){++cc_;}
			}else{while(memcmp(ImportLookups64[cc] + cc_, (uint8_t[sizeof(PeImportLookupEntry64_t)]){0}, sizeof(PeImportLookupEntry64_t))){++cc_;}}
			nEntries[cc] = cc_;
		}
	}

	//	.pdata Info
	void *pdataBlock = ReadSectionPe(re, fh, header, PeExceptionInfoSection);

	//	.rsrc Info
	void *rsrcBlock = ReadSectionPe(re, fh, header, PeResourceSection);
	PeResourceRootDirectory_t *rsrcRoot = (PeResourceRootDirectory_t *)rsrcBlock;
	PeResourceDirectoryEntry_t *rsrcEntries = rsrcBlock + sizeof(PeResourceRootDirectory_t);
	
	// .reloc Info
	void *relocblock = ReadSectionPe(re, fh, header, PeRelocDataSection);
	uint32_t nRelocationBlocks = 0, byteOffset = 0;
	PeBaseRelocationBlock_t *relocations = (PeBaseRelocationBlock_t *)relocblock;
	if(relocblock){
		while(relocations->BlockSize && relocations->PageRVA){
			byteOffset += relocations->BlockSize;		nRelocationBlocks++;
			relocations = (PeBaseRelocationBlock_t *)(relocblock + byteOffset);
		}
		nRelocationBlocks++;
	}else{_DebugPrintf("\nBinary has no Reloc Section", 0);}

	*out = (ExpandedPeExecutable_t){
		.Raw = header, .fh = fh, 
		.Fmt = {
			.Header = PH,
			.Opt = {.HeaderType = POH->mMagic == Pe32? Pe32: Pe32Plus, .Pe32 = POH},
			.RVAs = RVAs,
			.SectionTable = PISHs,
			.exp = {
				.Raw = (void *)exports, 
				.Export = exports,
				.NamePointerRVAs = NamePointerRVAs,
				.Ordinals = OrdinalPointerRVAs,
				.RawExportAddresses = exportAddressTable
			}, .imp = {
				.Raw = (void *)imports, 
				.imports = imports,
				.nImports = nImports,
				.nEntries = nEntries,
				.perImport = {.lookups.ImportLookups64 = ImportLookups64}
			}, .reloc = {.data.Raw = relocblock, .nRelocationBlocks = nRelocationBlocks}, 
			.rsrc = {
				.Raw = rsrcBlock, 
				.RootDirectory = rsrcRoot, 
				.REntries = {.ResourceEntries = rsrcEntries}
			}, .exception = {.Raw = pdataBlock}
		}
	};
	return out;
}

#define MAKESTR(S)	#S
#define APPEND_FLAG(value, flag_enum)	do{									\
	if(__check((value), flag_enum)){										\
		const char *name = MAKESTR(flag_enum);								\
		size_t nameLen = strlen(name);										\
		char *nextBuf = (char *)mrealloc(outStr, currentLen + nameLen + 2);	\
		if(nextBuf){														\
			outStr = nextBuf;												\
			memcpy((void *)(outStr + currentLen), (void *)name, nameLen);	\
			currentLen += nameLen;											\
			outStr[currentLen++] = ' ';										\
			outStr[currentLen] = '\0';										\
		}																	\
	}																		\
}while(0)

const char *PeMachineTypeToString(PeMachineType_t Machine){
    switch (Machine){
        case PeMachineType_ALPHA:        return MAKESTR(PeMachineType_ALPHA);
        case PeMachineType_ALPHA64:      return MAKESTR(PeMachineType_ALPHA64);
        case PeMachineType_AM33:         return MAKESTR(PeMachineType_AM33);
        case PeMachineType_AMD64:        return MAKESTR(PeMachineType_AMD64);
        case PeMachineType_ARM:          return MAKESTR(PeMachineType_ARM);
        case PeMachineType_ARM64:        return MAKESTR(PeMachineType_ARM64);
        case PeMachineType_ARM64EC:      return MAKESTR(PeMachineType_ARM64EC);
        case PeMachineType_ARM64X:       return MAKESTR(PeMachineType_ARM64X);
        case PeMachineType_ARMNT:        return MAKESTR(PeMachineType_ARMNT);
        case PeMachineType_EBC:          return MAKESTR(PeMachineType_EBC);
        case PeMachineType_I386:         return MAKESTR(PeMachineType_I386);
        case PeMachineType_IA64:         return MAKESTR(PeMachineType_IA64);
        case PeMachineType_LOONGARCH32:  return MAKESTR(PeMachineType_LOONGARCH32);
        case PeMachineType_LOONGARCH64:  return MAKESTR(PeMachineType_LOONGARCH64);
        case PeMachineType_M32R:         return MAKESTR(PeMachineType_M32R);
        case PeMachineType_MIPS16:       return MAKESTR(PeMachineType_MIPS16);
        case PeMachineType_MIPSFPU:      return MAKESTR(PeMachineType_MIPSFPU);
        case PeMachineType_MIPSFPU16:    return MAKESTR(PeMachineType_MIPSFPU16);
        case PeMachineType_POWERPC:      return MAKESTR(PeMachineType_POWERPC);
        case PeMachineType_POWERPCFP:    return MAKESTR(PeMachineType_POWERPCFP);
        case PeMachineType_R3000BE:      return MAKESTR(PeMachineType_R3000BE);
        case PeMachineType_R3000:        return MAKESTR(PeMachineType_R3000);
        case PeMachineType_R4000:        return MAKESTR(PeMachineType_R4000);
        case PeMachineType_R10000:       return MAKESTR(PeMachineType_R10000);
        case PeMachineType_RISCV32:      return MAKESTR(PeMachineType_RISCV32);
        case PeMachineType_RISCV64:      return MAKESTR(PeMachineType_RISCV64);
        case PeMachineType_RISCV128:     return MAKESTR(PeMachineType_RISCV128);
        case PeMachineType_SH3:          return MAKESTR(PeMachineType_SH3);
        case PeMachineType_SH3DSP:       return MAKESTR(PeMachineType_SH3DSP);
        case PeMachineType_SH4:          return MAKESTR(PeMachineType_SH4);
        case PeMachineType_SH5:          return MAKESTR(PeMachineType_SH5);
        case PeMachineType_THUMB:        return MAKESTR(PeMachineType_THUMB);
        case PeMachineType_WCEMIPSV2:    return MAKESTR(PeMachineType_WCEMIPSV2);
        case PeMachineType_UNKNOWN:
        default:                         return MAKESTR(PeMachineType_UNKNOWN);
    }
}

const char *PeSubsystemToString(PeSubsystem_t subsystem){
    switch(subsystem){
        case PeSubsystem_NATIVE:                return MAKESTR(PeSubsystem_NATIVE);
        case PeSubsystem_WINGUI:                return MAKESTR(PeSubsystem_WINGUI);
        case PeSubsystem_WINCUI:                return MAKESTR(PeSubsystem_WINCUI);
        case PeSubsystem_0S2CUI:                return MAKESTR(PeSubsystem_0S2CUI);
        case PeSubsystem_POSIXCUI:              return MAKESTR(PeSubsystem_POSIXCUI);
        case PeSubsystem_WINNATIVE:             return MAKESTR(PeSubsystem_WINNATIVE);
        case PeSubsystem_WINCE_GUI:             return MAKESTR(PeSubsystem_WINCE_GUI);
        case PeSubsystem_EFI_APPLICATION:       return MAKESTR(PeSubsystem_EFI_APPLICATION);
        case PeSubsystem_EFIBOOT_SERVICEDRIVER: return MAKESTR(PeSubsystem_EFIBOOT_SERVICEDRIVER);
        case PeSubsystem_RUNTIME_DRIVER:        return MAKESTR(PeSubsystem_RUNTIME_DRIVER);
        case PeSubsystem_EFIROM:                return MAKESTR(PeSubsystem_EFIROM);
        case PeSubsystem_XBOX:                  return MAKESTR(PeSubsystem_XBOX);
        case PeSubsystem_WINBOOT_APPLICATION:   return MAKESTR(PeSubsystem_WINBOOT_APPLICATION);
        case PeSubsystem_UNKNOWN:
        default:                                return MAKESTR(PeSubsystem_UNKNOWN);
    }
}


char *PeSectionCharacteristicsToString(PeSectionCharacteristics_t Characteristics){
    char *outStr = NULL;
    size_t currentLen = 0;

    APPEND_FLAG(Characteristics, PeSectionCharacteristics_CODE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_INITDATA);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_UINITDATA);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_LNK_OTHERS);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_GPREL);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_PURGABLEMEM);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_16BITMEM);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_MEMLOCKED);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_PRELOADMEM);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_NRELOC_OVFL);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_DISCARDABLE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_NCACHABLE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_NPAGABLE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_MSHARED);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_MEXECUTABLE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_MREADABLE);
    APPEND_FLAG(Characteristics, PeSectionCharacteristics_MWRITABLE);

    if(!outStr){outStr = strdup(" ");}else
	if(currentLen > 0 && outStr[currentLen - 1] == ' '){outStr[currentLen - 1] = '\0';}

    return outStr;
}

char *PeHeaderCharacteristicsToString(PeCharacteristics_t Characteristics){
    char *outStr = NULL;
    size_t currentLen = 0;

    APPEND_FLAG(Characteristics, PeCharacteristics_NRELOCS);
    APPEND_FLAG(Characteristics, PeCharacteristics_EXECUTABLE);
    APPEND_FLAG(Characteristics, PeCharacteristics_NLINENUMS);
    APPEND_FLAG(Characteristics, PeCharacteristics_NLOCALSYM);
    APPEND_FLAG(Characteristics, PeCharacteristics_WSTRIM);
    APPEND_FLAG(Characteristics, PeCharacteristics_LADDRESS);
    APPEND_FLAG(Characteristics, PeCharacteristics_RBITS_LO);
    APPEND_FLAG(Characteristics, PeCharacteristics_32BIT);
    APPEND_FLAG(Characteristics, PeCharacteristics_NDEBUG);
    APPEND_FLAG(Characteristics, PeCharacteristics_LLOAD_ON_REMMEDIA);
    APPEND_FLAG(Characteristics, PeCharacteristics_LLOAD_ON_NETMEDIA);
    APPEND_FLAG(Characteristics, PeCharacteristics_SYSEXE);
    APPEND_FLAG(Characteristics, PeCharacteristics_DLL);
    APPEND_FLAG(Characteristics, PeCharacteristics_SYSONLY);
    APPEND_FLAG(Characteristics, PeCharacteristics_RBITS_HI);

    if(!outStr){outStr = strdup("");}else
	if(currentLen > 0 && outStr[currentLen - 1] == ' '){outStr[currentLen - 1] = '\0';}
    return outStr;
}

char *PeDllCharacteristicsToString(PeDllCharacteristics_t Characteristics){
    char *outStr = NULL;
    size_t currentLen = 0;

    APPEND_FLAG(Characteristics, PeDllCharacteristics_HIGHENTROPY_VA);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_DYNBASE);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_FINTEGRITY);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_NX);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_NISOLATION);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_NSEH);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_NBIND);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_CONTAINER);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_WDMDRIVER);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_GUARDCF);
    APPEND_FLAG(Characteristics, PeDllCharacteristics_TerminalServerAware);

    if(!outStr){outStr = strdup("");}else
	if(currentLen > 0 && outStr[currentLen - 1] == ' '){outStr[currentLen - 1] = '\0';}
    return outStr;
}

void PrintPeExecutableFormat(ExpandedPeExecutable_t *EXE, rawenv re, uint32_t DataMax){
	char *CharacteristicsString = PeHeaderCharacteristicsToString(EXE->Fmt.Header->mCharacteristics);
	VideoPrintf(GetTrueRandom64(), 1, "\nHeader: {"
		"\n  .Magic\t%.4a"
		"\n  .MachineType\t%s"
		"\n  .NSections\t%llu"
		"\n  .Time/Date-Stamp\t%llu"
		"\n  .SymbolTablePtr\t0x0x%0z"
		"\n  .NSymbols\t%llu"
		"\n  .OptionalHeaderSize\t%llu"
		"\n  .Characteristics\t%s", 
		EXE->Fmt.Header->mMagic, PeMachineTypeToString(EXE->Fmt.Header->mMachine), 
		(uint64_t)EXE->Fmt.Header->mNumberOfSections, (uint64_t)EXE->Fmt.Header->mTimeDateStamp, 
		(uint64_t)EXE->Fmt.Header->mPointerToSymbolTable, (uint64_t)EXE->Fmt.Header->mNumberOfSymbols, 
		(uint64_t)EXE->Fmt.Header->mSizeOfOptionalHeader, CharacteristicsString);
	if(EXE->Fmt.Opt.Pe32->mMagic == Pe32){
		char *DllCharacteristicsString = PeDllCharacteristicsToString((uint64_t)EXE->Fmt.Opt.Pe32->mDllCharacteristics), 
			*SubsystemString = (char *)PeSubsystemToString((uint64_t)EXE->Fmt.Opt.Pe32->mSubsystem);
		VideoPrintf(GetTrueRandom64(), 1, "\n\tOptional(32-bit): {"
			"\n    .Magic\t%s"
			"\n    .LinkerVersion\t[%llu:%llu]"
			"\n    .SizeOfCode\t%llu"
			"\n    .SizeOfUninitialisedData\t%llu"
			"\n    .EntryPointAddress\t0x0x%0z"
			"\n    .BaseOfCode\t%llu"
			"\n    .BaseOfData\t%llu"
			"\n    .ImageBase\t%llu"
			"\n    .SectionAlignment\t%llu"
			"\n    .FileAlignment\t%llu"
			"\n    .OSVersion\t[%llu:%llu]"
			"\n    .ImageVersion\t[%llu:%llu]"
			"\n    .SubsystemVersion\t[%llu:%llu]"
			"\n    .Win32Version\t%llu"
			"\n    .ImageSize\t%llu"
			"\n    .HeadersSize\t%llu"
			"\n    .Checksum\t%llu"
			"\n    .Subsystem\t%s"
			"\n    .Characteristics\t%s"
			"\n    .ReservedStackSize\t%llu"
			"\n    .CommitStackSize\t%llu"
			"\n    .ReservedHeapSize\t%llu"
			"\n    .CommitHeapSize\t%llu"
			"\n    .LoaderFlags\t%llu"
			"\n    .NRVAsAndSize\t%llu", MAKESTR(Pe32), (uint64_t)EXE->Fmt.Opt.Pe32->mMajorLinkerVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mMinorLinkerVersion, (uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfCode, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfUninitializedData, (uint64_t)EXE->Fmt.Opt.Pe32->mAddressOfEntryPoint, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mBaseOfCode, (uint64_t)EXE->Fmt.Opt.Pe32->mBaseOfData, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mImageBase, (uint64_t)EXE->Fmt.Opt.Pe32->mSectionAlignment, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mFileAlignment, (uint64_t)EXE->Fmt.Opt.Pe32->mMajorOperatingSystemVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mMinorOperatingSystemVersion, (uint64_t)EXE->Fmt.Opt.Pe32->mMajorImageVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mMinorImageVersion, (uint64_t)EXE->Fmt.Opt.Pe32->mMajorSubsystemVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mMinorSubsystemVersion, (uint64_t)EXE->Fmt.Opt.Pe32->mWin32VersionValue, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfImage, (uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfHeaders, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mCheckSum, SubsystemString, DllCharacteristicsString, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfStackReserve, (uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfStackCommit, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfHeapReserve, (uint64_t)EXE->Fmt.Opt.Pe32->mSizeOfHeapCommit, 
			(uint64_t)EXE->Fmt.Opt.Pe32->mLoaderFlags,(uint64_t)EXE->Fmt.Opt.Pe32->mNumberOfRvaAndSizes);
	}else if(EXE->Fmt.Opt.Pe32->mMagic == Pe32Plus){
		char *DllCharacteristicsString = PeDllCharacteristicsToString((uint64_t)EXE->Fmt.Opt.Pe32Plus->mDllCharacteristics), 
			*SubsystemString = (char *)PeSubsystemToString((uint64_t)EXE->Fmt.Opt.Pe32Plus->mSubsystem);
		VideoPrintf(GetTrueRandom64(), 1, "\n\tOptional(32-bit): {"
			"\n    .Magic\t%s"
			"\n    .LinkerVersion\t[%llu:%llu]"
			"\n    .SizeOfCode\t%llu"
			"\n    .SizeOfInitialisedData\t%llu"
			"\n    .SizeOfUninitialisedData\t%llu"
			"\n    .EntryPointAddress\t0x0x%0z"
			"\n    .BaseOfCode\t%llu"
			"\n    .ImageBase\t%llu"
			"\n    .SectionAlignment\t%llu"
			"\n    .FileAlignment\t%llu"
			"\n    .OSVersion  [%llu:%llu]"
			"\n    .ImageVersion  [%llu:%llu]"
			"\n    .SubsystemVersion  [%llu:%llu]"
			"\n    .Win32Version\t%llu"
			"\n    .ImageSize\t%llu"
			"\n    .HeadersSize\t%llu"
			"\n    .Checksum\t%llu"
			"\n    .Subsystem\t%s"
			"\n    .Characteristics\t%s"
			"\n    .ReservedStackSize\t%llu"
			"\n    .CommitStackSize\t%llu"
			"\n    .ReservedHeapSize\t%llu"
			"\n    .CommitHeapSize\t%llu"
			"\n    .LoaderFlags\t%llu"
			"\n    .NRVAsAndSize\t%llu", MAKESTR(Pe32Plus), (uint64_t)EXE->Fmt.Opt.Pe32Plus->mMajorLinkerVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mMinorLinkerVersion, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfCode, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfInitializedData, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfUninitializedData, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mAddressOfEntryPoint, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mBaseOfCode, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mImageBase, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSectionAlignment, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mFileAlignment, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mMajorOperatingSystemVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mMinorOperatingSystemVersion, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mMajorImageVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mMinorImageVersion, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mMajorSubsystemVersion, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mMinorSubsystemVersion, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mWin32VersionValue, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfImage, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfHeaders, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mCheckSum, SubsystemString, DllCharacteristicsString, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfStackReserve, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfStackCommit, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfHeapReserve, (uint64_t)EXE->Fmt.Opt.Pe32Plus->mSizeOfHeapCommit, 
			(uint64_t)EXE->Fmt.Opt.Pe32Plus->mLoaderFlags,(uint64_t)EXE->Fmt.Opt.Pe32Plus->mNumberOfRvaAndSizes);
	}
	for(uint32_t cc = 0; cc < EXE->Fmt.Header->mNumberOfSections; ++cc){
		char *SectionCharacteristicsString = PeSectionCharacteristicsToString(EXE->Fmt.SectionTable[cc].mCharacteristics);
		VideoPrintf(GetTrueRandom64(), 1, "\n    [%llu]: {"
			"\n      .RVA\t%llu"
			"\n      .Size\t%llu"
			"\n      {"
			"\n        .Name\t%.8a"
			"\n        .VirtualSize\t%llu"
			"\n        .VirtualAddress\t%llu"
			"\n        .RawSize\t%llu"
			"\n        .RawPointer\t0x0x%0z"
			"\n        .RelocationTablePointer\t0x0x%0z"
			"\n        .LineNumberPointer\t0x0x%0z"
			"\n        .Characteristics\t%s"
			"\n      }", (uint64_t)cc, 
			(uint64_t)EXE->Fmt.RVAs[cc].RVA, (uint64_t)EXE->Fmt.RVAs[cc].Size, 
			EXE->Fmt.SectionTable[cc].mName, (uint64_t)EXE->Fmt.SectionTable[cc].mVirtualSize, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mVirtualAddress, (uint64_t)EXE->Fmt.SectionTable[cc].mSizeOfRawData, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mPointerToRawData, (uint64_t)EXE->Fmt.SectionTable[cc].mPointerToRelocations, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mPointerToLinenumbers, SectionCharacteristicsString);
		mfree(SectionCharacteristicsString);
		if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeExportSection, 8)){
			//	nExports describe the Exports in total within the DLL.
			VideoPrintf(GetTrueRandom64(), 1, "\n        {"
				"\n          .Flags\t%llu"
				"\n          .Time/DateStamp\t%llu"
				"\n          .Version  [%llu:%llu]"
				"\n          .NameRVA\t%llu(%s)"
				"\n          .OrdinalBase\t%llu"
				"\n          .NTableEntries\t%llu"
				"\n          .NNamePointers\t%llu"
				"\n          .ExportTableRVA\t%llu"
				"\n          .NamePointerRVA\t%llu"
				"\n          .OrdinalPointerRVA\t%llu"
				"\n          {", 
				(uint64_t)EXE->Fmt.exp.Export->mExportFlags, (uint64_t)EXE->Fmt.exp.Export->mVersionMajor, 
				(uint64_t)EXE->Fmt.exp.Export->mVersionMinor, (uint64_t)EXE->Fmt.exp.Export->NameRVA, 
				GetAtRVAFromSectionDataPe(EXE->Fmt.exp.Export->NameRVA, PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw), 
				(uint64_t)EXE->Fmt.exp.Export->mOrdinalBase, (uint64_t)EXE->Fmt.exp.Export->mNTableEntries, 
				(uint64_t)EXE->Fmt.exp.Export->mNNamePointers, (uint64_t)EXE->Fmt.exp.Export->mExportTableRVA, 
				(uint64_t)EXE->Fmt.exp.Export->mNamePointerRVA, (uint64_t)EXE->Fmt.exp.Export->OrdinalPointerRVA);
			uint32_t *NamePointers = GetAtRVAFromSectionDataPe(EXE->Fmt.exp.Export->mNamePointerRVA, PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw);
			for(uint32_t cc__ = 0; cc__ < __min(DataMax, EXE->Fmt.exp.Export->mNNamePointers); ++cc__){
				VideoPrintf(GetTrueRandom64(), 1, "\n            \"%s\"", GetAtRVAFromSectionDataPe(NamePointers[cc__], PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw));}
		}else if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeImportSection, 8)){
			VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .NImports\t%llu", (uint64_t)EXE->Fmt.imp.nImports);
			for(uint32_t cc_ = 0; cc_ < EXE->Fmt.imp.nImports; ++cc_){
				VideoPrintf(GetTrueRandom64(), 1, "\n        [%llu]: {"
					"\n          .NEntries\t%llu"
					"\n          .ImportLookupTableRVA\t%llu"
					"\n          .Time/DateStamp\t%llu"

					"\n          .ForwarderChainFirstIndex\t%llu"
					"\n          .NameRVA\t%llu(%s)"
					"\n          .ImportAddressTableRVA\t%llu", 
					(uint64_t)cc_, (uint64_t)EXE->Fmt.imp.nEntries[cc_], (uint64_t)EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, 
					(uint64_t)EXE->Fmt.imp.imports[cc_].TimeDateStamp, (uint64_t)EXE->Fmt.imp.imports[cc_].ForwarderChain, 
					(uint64_t)EXE->Fmt.imp.imports[cc_].NameRVA, 
					GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].NameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw), 
					(uint64_t)EXE->Fmt.imp.imports[cc_].ImportAddressTableRVA);
				if(EXE->Fmt.Opt.Pe32->mMagic == Pe32){
					PeImportLookupEntry32_t *Table = GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
					for(uint32_t cc__ = 0; cc__ < __min(EXE->Fmt.imp.nEntries[cc_], DataMax); ++cc__){
						if(Table[cc__].Bits.ImportByOrdinal){VideoPrintf(GetTrueRandom64(), 1, "\n            \"#%llu\"", (uint64_t)Table[cc__].Bits.OrdinalNumberOrNameRVA);}
						else{
							PeImportHintEntry_t *Name = GetAtRVAFromSectionDataPe(Table[cc__].Bits.OrdinalNumberOrNameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
							VideoPrintf(GetTrueRandom64(), 1, "\n            \"{%llu:%s}\"", (uint64_t)Name->Hint, Name->Name);
						}
					}
				}else if(EXE->Fmt.Opt.Pe32->mMagic == Pe32Plus){
					PeImportLookupEntry64_t *Table = GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
					for(uint32_t cc__ = 0; cc__ < __min(EXE->Fmt.imp.nEntries[cc_], DataMax); ++cc__){
						if(Table[cc__].Bits.ImportByOrdinal){VideoPrintf(GetTrueRandom64(), 1, "\n            \"#%llu\"", (uint64_t)Table[cc__].Bits.OrdinalNumberOrNameRVA);}
						else{
							PeImportHintEntry_t *Name = GetAtRVAFromSectionDataPe(Table[cc__].Bits.OrdinalNumberOrNameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
							VideoPrintf(GetTrueRandom64(), 1, "\n            \"{%llu:%s}\"", (uint64_t)Name->Hint, Name->Name);
						}
					}
				}
			}
		}else if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeExceptionInfoSection, 8)){
			void *Data = ReadSectionPe(re, EXE->fh, EXE->Raw, PeExceptionInfoSection);
			PeImageSectionHeader_t *This = FindSectionPe(EXE->Raw, PeExceptionInfoSection);
			uint64_t N = 0;
			switch(EXE->Fmt.Header->mMachine){
				case PeMachineType_R3000BE:
				case PeMachineType_R3000: {
					Pe32MIPSExceptionDataEntry_t *Table = (Pe32MIPSExceptionDataEntry_t *)Data;
					N = This->mSizeOfRawData / sizeof(Pe32MIPSExceptionDataEntry_t);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%llu\n        MachineType\t%s", N, PeMachineTypeToString(EXE->Fmt.Header->mMachine));
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%llu]: {"
							"\n          .VirtualAddress\t%llu"
							"\n          .VirtualEnd\t%llu"
							"\n          .VirtualHandler\t%llu", 
							"\n          .HandlerDataPointer\t%llu"
							"\n          .VirtualPrologAddress\t%llu", (uint64_t)cc_, 
							(uint64_t)(Table[cc_].mVirtualAddress), (uint64_t)(Table[cc_].mVirtualEnd), 
							(uint64_t)(Table[cc_].mHandler), (uint64_t)(Table[cc_].mHandlerData), 
							(uint64_t)(Table[cc_].mVirtualPrologAddress));
					}
				}
				case PeMachineType_POWERPC:
				case PeMachineType_POWERPCFP:
				case PeMachineType_SH4:
				case PeMachineType_SH3DSP:
				case PeMachineType_SH3:
				case PeMachineType_ARM:
				case PeMachineType_ARM64:
				case PeMachineType_ARM64EC:
				case PeMachineType_ARM64X:
				case PeMachineType_ARMNT: {
					PeARMExceptionDataEntry_t *Table = (PeARMExceptionDataEntry_t *)Data;
					N = This->mSizeOfRawData / sizeof(PeARMExceptionDataEntry_t);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%llu\n        MachineType\t%s", N, PeMachineTypeToString(EXE->Fmt.Header->mMachine));
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%llu]  (32-Bit? %s\tHasHandler? %s): {"
							"\n          .VirtualAddress\t%llu"
							"\n          .PrologLength\t%llu"
							"\n          .FunctionLength\t%llu", (uint64_t)cc_, 
							(Table[cc_].mIs32Bit? "TRUE": "FALSE"), (Table[cc_].mHasHandler? "TRUE": "FALSE"), 
							(uint64_t)(Table[cc_].mVirtualAddress), (uint64_t)(Table[cc_].mPrologLength), 
							(uint64_t)(Table[cc_].mFunctionLength));
					}
				}
				case PeMachineType_ALPHA64:
				case PeMachineType_AMD64:
				case PeMachineType_IA64:
				case PeMachineType_LOONGARCH64:
				case PeMachineType_R4000:
				case PeMachineType_R10000:
				case PeMachineType_RISCV64: {
					Pe32PlusExceptionDataEntry_t *Table = (Pe32PlusExceptionDataEntry_t *)Data;
					N = This->mSizeOfRawData / sizeof(Pe32PlusExceptionDataEntry_t);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%llu\n        MachineType\t%s", N, PeMachineTypeToString(EXE->Fmt.Header->mMachine));
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%llu]: {"
							"\n          .AddressRVA\t%llu"
							"\n          .EndRVA\t%llu"
							"\n          .UnwindRVA\t%llu", (uint64_t)cc_, 
							(uint64_t)(Table[cc_].mAddressRVA), (uint64_t)(Table[cc_].mEndRVA), 
							(uint64_t)(Table[cc_].mUnwindRVA));
					}
				}
			}
			VideoPrintf(GetTrueRandom64(), 1, "\n          }\n        }");
			mfree(Data);
		}else{
			void *Data = ReadSectionPe(re, EXE->fh, EXE->Raw, EXE->Fmt.SectionTable[cc].mName);
			PeImageSectionHeader_t *This = FindSectionPe(EXE->Raw, EXE->Fmt.SectionTable[cc].mName);
			VideoPrintf(GetTrueRandom64(), 1, "\n      {");
			if(Data){
				for(uint32_t cc_ = 0; cc_ < (DataMax / PeDumpVolumeLine); ++cc_){
					VideoPrintf(GetTrueRandom64(), 1, "\n        ");
					for(uint32_t cc__ = 0; cc__ < PeDumpVolumeLine && ((cc_ * PeDumpVolumeLine) + cc__) < This->mSizeOfRawData; ++cc__){
						VideoPrintf(GetTrueRandom64(), 1, "%02x ", ((uint8_t *)Data)[cc_ + (cc__ * (DataMax / PeDumpVolumeLine))]);}
				}
			}
			VideoPrintf(GetTrueRandom64(), 1, "\n      }");
			mfree(Data);
		}
		VideoPrintf(GetTrueRandom64(), 1, "\n    }");
	}
}