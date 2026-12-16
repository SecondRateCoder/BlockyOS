#include "pe.h"
#include "kernel/services/Media/service.h"

void *ReadPeExecutableHeader(fhandle *fh){
	if(!fh){return NULL;}
	uint32_t Offset = 0, Bytes;
	
	//	Read off the Header Offset.
	_fseek(fh, PeHeaderOffsetAddress);
	void *adr = NULL;	_fread(fh, sizeof(uint32_t), &adr);
	if(!adr){return NULL;}else{Offset = *(uint32_t *)adr;	mfree(adr);}
	_DebugPrintf("\nOffset:\t0x%0z", (uint64_t)Offset);

	// Read the COFF header so the complete image-header size can be calculated.
	_fseek(fh, Offset);	mfree(adr);
	void *hdr = NULL;	_fread(fh, sizeof(PeHeader), &hdr);
	if(!hdr){return NULL;}
	PeHeader peHeader = *(PeHeader *)hdr;	mfree(hdr);
	const uint16_t nSections = peHeader.mNumberOfSections, optionalHeaderSize = peHeader.mSizeOfOptionalHeader;

	//	Read off the Optional Header Magic.
	void *opttype = NULL;
	_fseek(fh, Offset + sizeof(PeHeader) + __offsetof(Pe32OptionalHeader, mMagic));
	_fread(fh, sizeof(PeOptionalHeaderType), &opttype);
	if(!opttype){return NULL;}
	switch(*((PeOptionalHeaderType *)opttype)){
		case Pe32:		{mfree(opttype);
			Bytes = sizeof(PeHeader) + optionalHeaderSize +
				nSections * sizeof(PeImageSectionHeader);
			break;
		} case Pe32Plus:{mfree(opttype);
			Bytes = sizeof(PeHeader) + optionalHeaderSize +
				nSections * sizeof(PeImageSectionHeader);
			break;
		} default:		{mfree(opttype);	return NULL;}
	}
	if(Bytes){
		void *opt = NULL;	_fseek(fh, Offset);
		_fread(fh, Bytes, &opt);
		if(opt){return opt;}
	}
	return NULL;
}

uint32_t RvaToFileOffsetPe(uint32_t rva, PeImageSectionHeader *Section){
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

PeImageSectionHeader *FindSectionPe(void *header, char *name){
	DecodePeExecutableHeader(header);
	uint8_t len = 7;	while(!name[len]){len--;}
	for(uint32_t cc = 0; cc < PH->mNumberOfSections; ++cc){
		if(!memcmp(PISHs[cc].mName, name, len)){return (PISHs + cc);}}
	return NULL;
}

void *GetAtRVAFromSectionDataPe(uint32_t RVA, char *name, void *data, void *header){
    PeImageSectionHeader *Section = FindSectionPe(header, name);
    if(Section){
		if(RVA < Section->mVirtualAddress){return NULL;}
		uint32_t sectionOffset = RVA - Section->mVirtualAddress;
		if(sectionOffset >= Section->mSizeOfRawData){return NULL;}
		return (uint8_t *)data + sectionOffset;
	}else{return NULL;}
}

void *ReadAtRVAFromSectionPe(fhandle *fh, uint32_t RVA, uint32_t Size, char *name, void *header){
	PeImageSectionHeader *Section = FindSectionPe(header, name);
	if(Section){
		uint32_t Address = RvaToFileOffsetPe(RVA, Section);
		if(Address){
			void *out = NULL;	_fseek(fh, Address);
			_fread(fh, Section->mSizeOfRawData, &out);
			return out;
		}
	}
	return NULL;
}

void *ReadSectionPe(fhandle *fh, void *header, char *name){
	DecodePeExecutableHeader(header);
	PeImageSectionHeader *section = FindSectionPe(header, name);
	if(section && section->mSizeOfRawData){
		uint32_t Address = section->mPointerToRawData;
		if(section->mSizeOfRawData){
			void *out = NULL;	_fseek(fh, Address);
			_fread(fh, section->mSizeOfRawData, &out);
			return out;
		}else{return NULL;}
	}
	return NULL;
}

void *LoadSectionPe(fhandle *fh, void *header, char *name){
	DecodePeExecutableHeader(header);
	_DebugPrintf("1");
	PeImageSectionHeader *section = FindSectionPe(header, name);
	_DebugPrintf("2");
	if(section && section->mVirtualSize){
		_DebugPrintf("3");
		void *sec = ReadSectionPe(fh, header, name);
		_DebugPrintf("4");
		return (void *)mrealloc(sec, section->mVirtualSize);
	}
	_DebugPrintf("5");
	return NULL;
}

ExpandedPeExecutable *ExpandPeExecutableFormat(fhandle *fh){
	void *header = ReadPeExecutableHeader(fh);
	DecodePeExecutableHeader(header);

	ExpandedPeExecutable *out = (ExpandedPeExecutable *)mcalloc(sizeof(ExpandedPeExecutable), 1);

	//	Export Data
	PeExportDirectoryEntry *exports = ReadSectionPe(fh, header, PeExportSection);
	if(!exports){_DebugPrintf("\nNo Export Section");}
	// These are RVA Pointers to Various Names in the Export Name Table.
	uint32_t *NamePointerRVAs = exports? GetAtRVAFromSectionDataPe(exports->mNamePointerRVA, PeExportSection, exports, header): NULL;
	//	Indices of Various Addresses Exported in the Export Directory Table.
	//	Subtract the Ordinal Base from the Digit.
	uint16_t *OrdinalPointerRVAs = exports? GetAtRVAFromSectionDataPe(exports->OrdinalPointerRVA, PeExportSection, exports, header): NULL;
	// if(exports){for(uint32_t cc = 0; cc < exports->mNNamePointers; ++cc){OrdinalPointerRVAs[cc] -= exports->mOrdinalBase;}}
	PeExportAddressEntry *exportAddressTable = exports? GetAtRVAFromSectionDataPe(exports->mExportTableRVA, PeExportSection, exports, header): NULL;

	//	Import Data
	PeImportDirectoryEntry *imports = ReadSectionPe(fh, header, PeImportSection);
	if(!imports){_DebugPrintf("\nNo Import Section");}
	uint32_t nImports = 0;
	static const __linkersection(.rdata) uint8_t Import0[sizeof(PeImportDirectoryEntry)] = {0};
	if(imports){while(memcmp(imports + nImports, Import0, sizeof(PeImportDirectoryEntry))){++nImports;}}
	uint32_t *nEntries = (uint32_t *)mcalloc(nImports, sizeof(uint32_t));
	PeImportLookupEntry32 **ImportLookups32 = NULL;
	if(imports){ImportLookups32 = (PeImportLookupEntry32 **)mcalloc(POH->mMagic == Pe32? sizeof(PeImportLookupEntry32 *): sizeof(PeImportLookupEntry64 *), nImports);}
	PeImportLookupEntry64 **ImportLookups64 = (PeImportLookupEntry64 **)ImportLookups32;
	if(imports){
		for(uint32_t cc = 0; cc < nImports; ++cc){
			uint32_t lookupRVA = (imports[cc].ImportLookupTableRVA? imports[cc].ImportLookupTableRVA: imports[cc].ImportAddressTableRVA);
			if(POH->mMagic == Pe32){ImportLookups32[cc] = GetAtRVAFromSectionDataPe(lookupRVA, PeImportSection, imports, header);}
			else{ImportLookups64[cc] = GetAtRVAFromSectionDataPe(lookupRVA, PeImportSection, imports, header);}
			if((POH->mMagic == Pe32 && !ImportLookups32[cc]) || (POH->mMagic == Pe32Plus && !ImportLookups64[cc])){continue;}
			uint32_t cc_ = 0;
			if(POH->mMagic == Pe32){while(memcmp(ImportLookups32[cc] + cc_, (uint8_t[sizeof(PeImportLookupEntry32)]){0}, sizeof(PeImportLookupEntry32))){++cc_;}}
			else{while(memcmp(ImportLookups64[cc] + cc_, (uint8_t[sizeof(PeImportLookupEntry64)]){0}, sizeof(PeImportLookupEntry64))){++cc_;}}
			nEntries[cc] = cc_;
		}
	}

	//	.pdata Info
	void *pdataBlock = ReadSectionPe(fh, header, PeExceptionInfoSection);

	//	.rsrc Info
	void *rsrcBlock = ReadSectionPe(fh, header, PeResourceSection);
	PeResourceRootDirectory *rsrcRoot = (PeResourceRootDirectory *)rsrcBlock;
	PeResourceDirectoryEntry *rsrcEntries = rsrcBlock + sizeof(PeResourceRootDirectory);
	
	// .reloc Info
	void *relocblock = ReadSectionPe(fh, header, PeRelocDataSection);
	uint32_t nRelocationBlocks = 0, byteOffset = 0;
	PeBaseRelocationBlock *relocations = (PeBaseRelocationBlock *)relocblock;
	if(relocblock){
		while(relocations->BlockSize && relocations->PageRVA){
			byteOffset += relocations->BlockSize;		nRelocationBlocks++;
			relocations = (PeBaseRelocationBlock *)(relocblock + byteOffset);
		}
		nRelocationBlocks++;
	}else{_DebugPrintf("\nBinary has no Reloc Section", 0);}

	*out = (ExpandedPeExecutable){
		.Raw = header, 
#ifdef FORCE_LOCAL_EXEC
		.fh = fh, 
#else
		.sck = (socket_t *)fh, 
#endif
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
				.imports = imports, .nImports = nImports, .nEntries = nEntries,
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

#define APPEND_FLAG(value, flag_enum)	do{									\
	if(__check((value), flag_enum)){										\
		const char *name = STR(flag_enum);								\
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

const char *PeMachineTypeToString(PeMachineType Machine){
    switch (Machine){
        case PeMachineType_ALPHA:			return STR(PeMachineType_ALPHA);
        case PeMachineType_ALPHA64:			return STR(PeMachineType_ALPHA64);
        case PeMachineType_AM33:			return STR(PeMachineType_AM33);
        case PeMachineType_AMD64:			return STR(PeMachineType_AMD64);
        case PeMachineType_ARM:				return STR(PeMachineType_ARM);
        case PeMachineType_ARM64:			return STR(PeMachineType_ARM64);
        case PeMachineType_ARM64EC:			return STR(PeMachineType_ARM64EC);
        case PeMachineType_ARM64X:			return STR(PeMachineType_ARM64X);
        case PeMachineType_ARMNT:			return STR(PeMachineType_ARMNT);
        case PeMachineType_EBC:				return STR(PeMachineType_EBC);
        case PeMachineType_I386:			return STR(PeMachineType_I386);
        case PeMachineType_IA64:			return STR(PeMachineType_IA64);
        case PeMachineType_LOONGARCH32:		return STR(PeMachineType_LOONGARCH32);
        case PeMachineType_LOONGARCH64:		return STR(PeMachineType_LOONGARCH64);
        case PeMachineType_M32R:			return STR(PeMachineType_M32R);
        case PeMachineType_MIPS16:			return STR(PeMachineType_MIPS16);
        case PeMachineType_MIPSFPU:			return STR(PeMachineType_MIPSFPU);
        case PeMachineType_MIPSFPU16:		return STR(PeMachineType_MIPSFPU16);
        case PeMachineType_POWERPC:			return STR(PeMachineType_POWERPC);
        case PeMachineType_POWERPCFP:		return STR(PeMachineType_POWERPCFP);
        case PeMachineType_R3000BE:			return STR(PeMachineType_R3000BE);
        case PeMachineType_R3000:			return STR(PeMachineType_R3000);
        case PeMachineType_R4000:			return STR(PeMachineType_R4000);
        case PeMachineType_R10000:			return STR(PeMachineType_R10000);
        case PeMachineType_RISCV32:			return STR(PeMachineType_RISCV32);
        case PeMachineType_RISCV64:			return STR(PeMachineType_RISCV64);
        case PeMachineType_RISCV128:		return STR(PeMachineType_RISCV128);
        case PeMachineType_SH3:				return STR(PeMachineType_SH3);
        case PeMachineType_SH3DSP:			return STR(PeMachineType_SH3DSP);
        case PeMachineType_SH4:				return STR(PeMachineType_SH4);
        case PeMachineType_SH5:				return STR(PeMachineType_SH5);
        case PeMachineTypeHUMB:				return STR(PeMachineTypeHUMB);
        case PeMachineType_WCEMIPSV2:		return STR(PeMachineType_WCEMIPSV2);
    }
	return STR(PeMachineType_UNKNOWN);
}

const char *PeSubsystemToString(PeSubsystem subsystem){
    switch(subsystem){
        case PeSubsystem_NATIVE:                return STR(PeSubsystem_NATIVE);
        case PeSubsystem_WINGUI:                return STR(PeSubsystem_WINGUI);
        case PeSubsystem_WINCUI:                return STR(PeSubsystem_WINCUI);
        case PeSubsystem_0S2CUI:                return STR(PeSubsystem_0S2CUI);
        case PeSubsystem_POSIXCUI:              return STR(PeSubsystem_POSIXCUI);
        case PeSubsystem_WINNATIVE:             return STR(PeSubsystem_WINNATIVE);
        case PeSubsystem_WINCE_GUI:             return STR(PeSubsystem_WINCE_GUI);
        case PeSubsystem_EFI_APPLICATION:       return STR(PeSubsystem_EFI_APPLICATION);
        case PeSubsystem_EFIBOOT_SERVICEDRIVER: return STR(PeSubsystem_EFIBOOT_SERVICEDRIVER);
        case PeSubsystem_RUNTIME_DRIVER:        return STR(PeSubsystem_RUNTIME_DRIVER);
        case PeSubsystem_EFIROM:                return STR(PeSubsystem_EFIROM);
        case PeSubsystem_XBOX:                  return STR(PeSubsystem_XBOX);
        case PeSubsystem_WINBOOT_APPLICATION:   return STR(PeSubsystem_WINBOOT_APPLICATION);
        case PeSubsystem_UNKNOWN:
    }
	return STR(PeSubsystem_UNKNOWN);
}


char *PeSectionCharacteristicsToString(PeSectionCharacteristics Characteristics){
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

char *PeHeaderCharacteristicsToString(PeCharacteristics Characteristics){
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

char *PeDllCharacteristicsToString(PeDllCharacteristics Characteristics){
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

void PrintPeExecutableFormat(ExpandedPeExecutable *EXE, uint32_t DataMax){
	char *CharacteristicsString = PeHeaderCharacteristicsToString(EXE->Fmt.Header->mCharacteristics), *MachineTypeString = (char *)PeMachineTypeToString(EXE->Fmt.Header->mMachine);
	const char tmp[6] = {EXE->Fmt.Header->mMagic[0], EXE->Fmt.Header->mMagic[1], EXE->Fmt.Header->mMagic[2], EXE->Fmt.Header->mMagic[3], EXE->Fmt.Header->mMagic[4], 0};
	VideoPrintf(GetTrueRandom64(), 1, "\nHeader: {"
		"\n  .Magic\t%s"
		"\n  .MachineType\t%s"
		"\n  .NSections\t%z"
		"\n  .Time/Date-Stamp\t%z"
		"\n  .SymbolTablePtr\t0x%0z"
		"\n  .NSymbols\t%z"
		"\n  .OptionalHeaderSize\t%z"
		"\n  .Characteristics\t%s", tmp, MachineTypeString, 
		(uint64_t)EXE->Fmt.Header->mNumberOfSections, (uint64_t)EXE->Fmt.Header->mTimeDateStamp, 
		(uint64_t)EXE->Fmt.Header->mPointerToSymbolTable, (uint64_t)EXE->Fmt.Header->mNumberOfSymbols, 
		(uint64_t)EXE->Fmt.Header->mSizeOfOptionalHeader, CharacteristicsString);
	if(EXE->Fmt.Opt.Pe32->mMagic == Pe32){
		char *DllCharacteristicsString = PeDllCharacteristicsToString((uint64_t)EXE->Fmt.Opt.Pe32->mDllCharacteristics), 
			*SubsystemString = (char *)PeSubsystemToString((uint64_t)EXE->Fmt.Opt.Pe32->mSubsystem);
		VideoPrintf(GetTrueRandom64(), 1, "\n\tOptional(32/64-bit): {"
			"\n    .Magic\t%s"
			"\n    .LinkerVersion\t[%z:%z]"
			"\n    .SizeOfCode\t%z"
			"\n    .SizeOfUninitialisedData\t%z"
			"\n    .EntryPointAddress\t0x%0z"
			"\n    .BaseOfCode\t%z"
			"\n    .BaseOfData\t%z"
			"\n    .ImageBase\t%z"
			"\n    .SectionAlignment\t%z"
			"\n    .FileAlignment\t%z"
			"\n    .OSVersion\t[%z:%z]"
			"\n    .ImageVersion\t[%z:%z]"
			"\n    .SubsystemVersion\t[%z:%z]"
			"\n    .Win32Version\t%z"
			"\n    .ImageSize\t%z"
			"\n    .HeadersSize\t%z"
			"\n    .Checksum\t%z"
			"\n    .Subsystem\t%s"
			"\n    .Characteristics\t%s"
			"\n    .ReservedStackSize\t%z"
			"\n    .CommitStackSize\t%z"
			"\n    .ReservedHeapSize\t%z"
			"\n    .CommitHeapSize\t%z"
			"\n    .LoaderFlags\t%z"
			"\n    .NRVAsAndSize\t%z", STR(Pe32), (uint64_t)EXE->Fmt.Opt.Pe32->mMajorLinkerVersion, 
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
		mfree(DllCharacteristicsString);	mfree(SubsystemString);
	}else if(EXE->Fmt.Opt.Pe32->mMagic == Pe32Plus){
		char *DllCharacteristicsString = PeDllCharacteristicsToString((uint64_t)EXE->Fmt.Opt.Pe32Plus->mDllCharacteristics), 
			*SubsystemString = (char *)PeSubsystemToString((uint64_t)EXE->Fmt.Opt.Pe32Plus->mSubsystem);
		VideoPrintf(GetTrueRandom64(), 1, "\n\tOptional(32/64-bit): {"
			"\n    .Magic\t%s"
			"\n    .LinkerVersion\t[%z:%z]"
			"\n    .SizeOfCode\t%z"
			"\n    .SizeOfInitialisedData\t%z"
			"\n    .SizeOfUninitialisedData\t%z"
			"\n    .EntryPointAddress\t0x%0z"
			"\n    .BaseOfCode\t%z"
			"\n    .ImageBase\t%z"
			"\n    .SectionAlignment\t%z"
			"\n    .FileAlignment\t%z"
			"\n    .OSVersion  [%z:%z]"
			"\n    .ImageVersion  [%z:%z]"
			"\n    .SubsystemVersion  [%z:%z]"
			"\n    .Win32Version\t%z"
			"\n    .ImageSize\t%z"
			"\n    .HeadersSize\t%z"
			"\n    .Checksum\t%z"
			"\n    .Subsystem\t%s"
			"\n    .Characteristics\t%s"
			"\n    .ReservedStackSize\t%z"
			"\n    .CommitStackSize\t%z"
			"\n    .ReservedHeapSize\t%z"
			"\n    .CommitHeapSize\t%z"
			"\n    .LoaderFlags\t%z"
			"\n    .NRVAsAndSize\t%z", STR(Pe32Plus), (uint64_t)EXE->Fmt.Opt.Pe32Plus->mMajorLinkerVersion, 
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
		mfree(DllCharacteristicsString);	mfree(SubsystemString);
	}
	for(uint32_t cc = 0; cc < EXE->Fmt.Header->mNumberOfSections; ++cc){
		char *SectionCharacteristicsString = PeSectionCharacteristicsToString(EXE->Fmt.SectionTable[cc].mCharacteristics);
		const char tmp[9] = {EXE->Fmt.SectionTable[cc].mName[0], EXE->Fmt.SectionTable[cc].mName[1], EXE->Fmt.SectionTable[cc].mName[2], EXE->Fmt.SectionTable[cc].mName[3], 
			EXE->Fmt.SectionTable[cc].mName[4], EXE->Fmt.SectionTable[cc].mName[5], EXE->Fmt.SectionTable[cc].mName[6], EXE->Fmt.SectionTable[cc].mName[7], 0};
		VideoPrintf(GetTrueRandom64(), 1, "\n    [%z]: {"
			"\n      .RVA\t%z"
			"\n      .Size\t%z"
			"\n      {"
			"\n        .Name\t%s"
			"\n        .VirtualSize\t%z"
			"\n        .VirtualAddress\t0x%0z"
			"\n        .RawSize\t%z"
			"\n        .RawPointer\t0x%0z"
			"\n        .RelocationTablePointer\t0x%0z"
			"\n        .LineNumberPointer\t0x%0z"
			"\n        .Characteristics\t%s"
			"\n      }", (uint64_t)cc, 
			(uint64_t)EXE->Fmt.RVAs[cc].RVA, (uint64_t)EXE->Fmt.RVAs[cc].Size, tmp, (uint64_t)EXE->Fmt.SectionTable[cc].mVirtualSize, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mVirtualAddress, (uint64_t)EXE->Fmt.SectionTable[cc].mSizeOfRawData, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mPointerToRawData, (uint64_t)EXE->Fmt.SectionTable[cc].mPointerToRelocations, 
			(uint64_t)EXE->Fmt.SectionTable[cc].mPointerToLinenumbers, SectionCharacteristicsString);
		mfree(SectionCharacteristicsString);
		if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeExportSection, sizeof(PeExportSection) - 1)){
			//	nExports describe the Exports in total within the DLL.
			const char *name = GetAtRVAFromSectionDataPe(EXE->Fmt.exp.Export->NameRVA, PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw);
			VideoPrintf(GetTrueRandom64(), 1, "\n        {"
				"\n          .Flags\t%z"
				"\n          .Time/DateStamp\t%z"
				"\n          .Version  [%z:%z]"
				"\n          .NameRVA\t%z(%s)"
				"\n          .OrdinalBase\t%z"
				"\n          .NTableEntries\t%z"
				"\n          .NNamePointers\t%z"
				"\n          .ExportTableRVA\t%z"
				"\n          .NamePointerRVA\t%z"
				"\n          .OrdinalPointerRVA\t%z"
				"\n          {", 
				(uint64_t)EXE->Fmt.exp.Export->mExportFlags, (uint64_t)EXE->Fmt.exp.Export->TimeDateStamp, 
				(uint64_t)EXE->Fmt.exp.Export->mVersionMajor, (uint64_t)EXE->Fmt.exp.Export->mVersionMinor, 
				(uint64_t)EXE->Fmt.exp.Export->NameRVA, name, (uint64_t)EXE->Fmt.exp.Export->mOrdinalBase, (uint64_t)EXE->Fmt.exp.Export->mNTableEntries, 
				(uint64_t)EXE->Fmt.exp.Export->mNNamePointers, (uint64_t)EXE->Fmt.exp.Export->mExportTableRVA, 
				(uint64_t)EXE->Fmt.exp.Export->mNamePointerRVA, (uint64_t)EXE->Fmt.exp.Export->OrdinalPointerRVA);
			uint32_t *NamePointers = GetAtRVAFromSectionDataPe(EXE->Fmt.exp.Export->mNamePointerRVA, PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw);
			for(uint32_t cc__ = 0; cc__ < __min(DataMax, EXE->Fmt.exp.Export->mNNamePointers); ++cc__){
				char *_name = GetAtRVAFromSectionDataPe(NamePointers[cc__], PeExportSection, EXE->Fmt.exp.Raw, EXE->Raw);
				VideoPrintf(GetTrueRandom64(), 1, "\n            \"%s\"", _name);}
		}else if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeImportSection, sizeof(PeImportSection) - 1)){
			VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .NImports\t%z", (uint64_t)EXE->Fmt.imp.nImports);
			for(uint32_t cc_ = 0; cc_ < EXE->Fmt.imp.nImports; ++cc_){
				const char *name = GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].NameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
				VideoPrintf(GetTrueRandom64(), 1, "\n        [%z]: {"
					"\n          .NEntries\t%z"
					"\n          .ImportLookupTableRVA\t%z"
					"\n          .Time/DateStamp\t%z"

					"\n          .ForwarderChainFirstIndex\t%z"
					"\n          .NameRVA\t%z(%s)"
					"\n          .ImportAddressTableRVA\t%z", 
					(uint64_t)cc_, (uint64_t)EXE->Fmt.imp.nEntries[cc_], (uint64_t)EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, 
					(uint64_t)EXE->Fmt.imp.imports[cc_].TimeDateStamp, (uint64_t)EXE->Fmt.imp.imports[cc_].ForwarderChain, 
					(uint64_t)EXE->Fmt.imp.imports[cc_].NameRVA, name, (uint64_t)EXE->Fmt.imp.imports[cc_].ImportAddressTableRVA);
				if(EXE->Fmt.Opt.Pe32->mMagic == Pe32){
					PeImportLookupEntry32 *Table = GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
					for(uint32_t cc__ = 0; cc__ < __min(EXE->Fmt.imp.nEntries[cc_], DataMax); ++cc__){
						if(Table[cc__].Bits.ImportByOrdinal){VideoPrintf(GetTrueRandom64(), 1, "\n            \"#%z\"", (uint64_t)Table[cc__].Bits.OrdinalNumberOrNameRVA);}
						else{PeImportHintEntry *Name = GetAtRVAFromSectionDataPe(Table[cc__].Bits.OrdinalNumberOrNameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
							VideoPrintf(GetTrueRandom64(), 1, "\n            \"{%z:%s}\"", (uint64_t)Name->Hint, Name->Name);
						}
					}
				}else if(EXE->Fmt.Opt.Pe32->mMagic == Pe32Plus){
					PeImportLookupEntry64 *Table = GetAtRVAFromSectionDataPe(EXE->Fmt.imp.imports[cc_].ImportLookupTableRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
					for(uint32_t cc__ = 0; cc__ < __min(EXE->Fmt.imp.nEntries[cc_], DataMax); ++cc__){
						if(Table[cc__].Bits.ImportByOrdinal){VideoPrintf(GetTrueRandom64(), 1, "\n            \"#%z\"", (uint64_t)Table[cc__].Bits.OrdinalNumberOrNameRVA);}
						else{PeImportHintEntry *Name = GetAtRVAFromSectionDataPe(Table[cc__].Bits.OrdinalNumberOrNameRVA, PeImportSection, EXE->Fmt.imp.Raw, EXE->Raw);
							VideoPrintf(GetTrueRandom64(), 1, "\n            \"{%z:%s}\"", (uint64_t)Name->Hint, Name->Name);
						}
					}
				}
			}
		}else if(!strncmp(EXE->Fmt.SectionTable[cc].mName, PeExceptionInfoSection, sizeof(PeExceptionInfoSection) - 1)){
#ifdef FORCE_LOCAL_EXEC
			void *Data = ReadSectionPe(re, EXE->fh, EXE->Raw, PeExceptionInfoSection);
#else
			void *Data = ReadSectionPe((fhandle *)EXE->sck, EXE->Raw, PeExceptionInfoSection);
#endif
			PeImageSectionHeader *This = FindSectionPe(EXE->Raw, PeExceptionInfoSection);
			uint64_t N = 0;
			switch(EXE->Fmt.Header->mMachine){
				case PeMachineType_R3000BE:
				case PeMachineType_R3000: {
					Pe32MIPSExceptionDataEntry *Table = (Pe32MIPSExceptionDataEntry *)Data;
					N = This->mSizeOfRawData / sizeof(Pe32MIPSExceptionDataEntry);
					const char *mtype = PeMachineTypeToString(EXE->Fmt.Header->mMachine);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%z\n        MachineType\t%s", N, mtype);
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%z]: {"
							"\n          .VirtualAddress\t0x%0z"
							"\n          .VirtualEnd\t%z"
							"\n          .VirtualHandler\t%z", 
							"\n          .HandlerDataPointer\t%z"
							"\n          .VirtualPrologAddress\t%z", (uint64_t)cc_, 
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
					PeARMExceptionDataEntry *Table = (PeARMExceptionDataEntry *)Data;
					N = This->mSizeOfRawData / sizeof(PeARMExceptionDataEntry);
					const char *mtype = PeMachineTypeToString(EXE->Fmt.Header->mMachine);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%z\n        MachineType\t%s", N, mtype);
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%z]  (32-Bit? %s\tHasHandler? %s): {"
							"\n          .VirtualAddress\t0x%0z"
							"\n          .PrologLength\t%z"
							"\n          .FunctionLength\t%z", (uint64_t)cc_, 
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
					Pe32PlusExceptionDataEntry *Table = (Pe32PlusExceptionDataEntry *)Data;
					N = This->mSizeOfRawData / sizeof(Pe32PlusExceptionDataEntry);
					const char *mtype = PeMachineTypeToString(EXE->Fmt.Header->mMachine);
					VideoPrintf(GetTrueRandom64(), 1, "\n      {\n        .N\t%z\n        MachineType\t%s", N, mtype);
					for(uint64_t cc_ = 0; cc_ < __min(N, PeDumpVolumeLine); ++cc_){
						VideoPrintf(GetTrueRandom64(), 1, "\n        [%z]: {"
							"\n          .AddressRVA\t%z"
							"\n          .EndRVA\t%z"
							"\n          .UnwindRVA\t%z", (uint64_t)cc_, 
							(uint64_t)(Table[cc_].mAddressRVA), (uint64_t)(Table[cc_].mEndRVA), 
							(uint64_t)(Table[cc_].mUnwindRVA));
					}
				}
			}
			VideoPrintf(GetTrueRandom64(), 1, "\n          }\n        }");
			mfree(Data);
		}else{
#ifdef FORCE_LOCAL_EXEC
			void *Data = ReadSectionPe(re, EXE->fh, EXE->Raw, EXE->Fmt.SectionTable[cc].mName);
#else
			void *Data = ReadSectionPe((fhandle *)EXE->sck, EXE->Raw, EXE->Fmt.SectionTable[cc].mName);
#endif
			PeImageSectionHeader *This = FindSectionPe(EXE->Raw, EXE->Fmt.SectionTable[cc].mName);
			VideoPrintf(GetTrueRandom64(), 1, "\n      {");
			if(Data){
				for(uint32_t cc_ = 0; cc_ < (DataMax / PeDumpVolumeLine); ++cc_){
					VideoPrintf(GetTrueRandom64(), 1, "\n        ");
					for(uint32_t cc__ = 0; cc__ < PeDumpVolumeLine && ((cc_ * PeDumpVolumeLine) + cc__) < This->mSizeOfRawData; ++cc__){
						VideoPrintf(GetTrueRandom64(), 1, "%0z ", ((uint8_t *)Data)[cc_ + (cc__ * (DataMax / PeDumpVolumeLine))]);}
				}
			}
			VideoPrintf(GetTrueRandom64(), 1, "\n      }");
			mfree(Data);
		}
		VideoPrintf(GetTrueRandom64(), 1, "\n    }");
	}
}