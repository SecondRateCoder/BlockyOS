#pragma once

#include "struct.h"

#define PeDumpVolumeLine		32

#define PeCodeSection			(char[8]){".text"}
#define PeDefDataSection		(char[8]){".data"}
#define PeUDefDataSection		(char[8]){".bss"}
#define PeExportSection			(char[8]){".edata"}
#define PeImportSection			(char[8]){".idata"}
#define PeLinkerOptionSection	(char[8]){".drectve"}
#define PeExceptionInfoSection	(char[8]){".pdata"}
#define PeRDefDataSection		(char[8]){".rdata"}
#define PeRelocDataSection		(char[8]){".reloc"}
#define PeResourceSection		(char[8]){".rsrc"}

#define PeChar8ToU64(Char8)		*((uint64_t *)(Char8))

#define PeHeaderOffsetAddress		0x3C
#define PeDefaultNDataDirectories	16
#define PeHeaderMagicStr			((char[4]){'P', 'E', 0, 0})
#define PeHeaderMagicU32			(((uint32_t)0) << 24) | (((uint32_t)0) << 16) | (((uint32_t)'E') << 8) | ((uint32_t)'P')


#define DecodePeExecutableHeader(PTR)																								\
	PeHeader_t *PH = (void *)(PTR);																											\
	Pe32OptionalHeader_t *POH = (void *)(PTR) + sizeof(PeHeader_t);																				\
	Pe32PlusOptionalHeader_t *POHPlus = (void *)(PTR) + sizeof(PeHeader_t);																		\
	PeRVAnSize_t *RVAs = (void *)(PTR) + sizeof(PeHeader_t) + (POH->mMagic == Pe32? sizeof(Pe32OptionalHeader_t): sizeof(Pe32PlusOptionalHeader_t));\
	PeImageSectionHeader_t *PISHs = (void *)(PTR) + sizeof(PeHeader_t) + PH->mSizeOfOptionalHeader;
#define RDecodePeExecutableHeader(PTR)																					\
	PH = (void *)(PTR);																											\
	POH = (void *)(PTR) + sizeof(PeHeader_t);																						\
	POHPlus = (void *)(PTR)  +sizeof(PeHeader_t);																					\
	RVAs = (void *)(PTR) + sizeof(PeHeader_t) + (POH->mMagic == Pe32? sizeof(Pe32OptionalHeader_t): sizeof(Pe32PlusOptionalHeader_t));\
	PISHs = (void *)(PTR) + sizeof(PeHeader_t) + PH->mSizeOfOptionalHeader;

LibAPI void *ReadPeExecutableHeader(rawenv re, fhandle *fh);
LibAPI void *ReadSectionPe(rawenv re, fhandle *fh, void *header, char name[8]);
LibAPI void *LoadSectionPe(rawenv re, fhandle *fh, void *header, char name[8]);
LibAPI PeImageSectionHeader_t *FindSectionPe(void *header, char name[8]);
LibAPI ExpandedPeExecutable_t *ExpandPeExecutableFormat(rawenv re, fhandle *fh);
LibAPI uint32_t RvaToFileOffsetPe(uint32_t rva, PeImageSectionHeader_t *Section);
LibAPI void *GetAtRVAFromSectionDataPe(uint32_t RVA, char name[8], void *data, void *header);
LibAPI void *ReadAtRVAFromSectionPe(rawenv re, fhandle *fh, uint32_t RVA, uint32_t Size, char name[8], void *header);
LibAPI void PrintPeExecutableFormat(ExpandedPeExecutable_t *EXE, rawenv re, uint32_t DataMax);

#define ImpFDecl(F)		F##FPTR
LibAPI __noinline uint64_t GetExport(LoadedPeExecutable_t *Import, const char *Name);
LibAPI LoadedPeExecutable_t *LoadExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file);