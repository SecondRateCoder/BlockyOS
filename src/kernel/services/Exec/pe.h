#pragma once

#include "struct.h"

#define PeDumpVolumeLine		32

#ifdef PeCodeSection
	#undef PeCodeSection
#endif
#define PeCodeSection			".text"
#ifdef PeCodeSection
	#undef PeDefDataSection
#endif
#define PeDefDataSection		".data"
#ifdef PeCodeSection
	#undef PeUDefDataSection
#endif
#define PeUDefDataSection		".bss"
#ifdef PeCodeSection
	#undef PeExportSection
#endif
#define PeExportSection			".edata"
#ifdef PeCodeSection
	#undef PeImportSection
#endif
#define PeImportSection			".idata"
#ifdef PeCodeSection
	#undef PeLinkerOptionSection
#endif
#define PeLinkerOptionSection	".drectve"
#ifdef PeCodeSection
	#undef PeExceptionInfoSection
#endif
#define PeExceptionInfoSection	".pdata"
#ifdef PeCodeSection
	#undef PeRDefDataSection
#endif
#define PeRDefDataSection		".rdata"
#ifdef PeCodeSection
	#undef PeRelocDataSection
#endif
#define PeRelocDataSection		".reloc"
#ifdef PeCodeSection
	#undef PeResourceSection
#endif
#define PeResourceSection		".rsrc"

#ifdef PeChar8ToU64
	#undef PeChar8ToU64
#endif
#define PeChar8ToU64(Char8)		*((uint64_t *)(Char8))

#define PeHeaderOffsetAddress		0x3C
#define PeDefaultNDataDirectories	16
#define PeHeaderMagicStr			((char[4]){'P', 'E', 0, 0})
#define PeHeaderMagicU32			(((uint32_t)0) << 24) | (((uint32_t)0) << 16) | (((uint32_t)'E') << 8) | ((uint32_t)'P')

#define ExecutableExtension		"exe"

#define DecodePeExecutableHeader(PTR)																										\
	PeHeader *PH = (void *)(PTR);																											\
	Pe32OptionalHeader *POH = (void *)(PTR) + sizeof(PeHeader);																				\
	Pe32PlusOptionalHeader *POHPlus = (void *)(PTR) + sizeof(PeHeader);																		\
	PeRVAnSize *RVAs = (void *)(PTR) + sizeof(PeHeader) + (POH->mMagic == Pe32? sizeof(Pe32OptionalHeader): sizeof(Pe32PlusOptionalHeader));\
	PeImageSectionHeader *PISHs = (void *)(PTR) + sizeof(PeHeader) + PH->mSizeOfOptionalHeader;
#define RDecodePeExecutableHeader(PTR)																							\
	PH = (void *)(PTR);	POH = (void *)(PTR) + sizeof(PeHeader);	POHPlus = (void *)(PTR)  +sizeof(PeHeader);						\
	RVAs = (void *)(PTR) + sizeof(PeHeader) + (POH->mMagic == Pe32? sizeof(Pe32OptionalHeader): sizeof(Pe32PlusOptionalHeader));\
	PISHs = (void *)(PTR) + sizeof(PeHeader) + PH->mSizeOfOptionalHeader;

LibAPI void *ReadPeExecutableHeader(rawenv re, fhandle *fh);
LibAPI void *ReadSectionPe(rawenv re, fhandle *fh, void *header, char *name);
LibAPI void *LoadSectionPe(rawenv re, fhandle *fh, void *header, char *name);
LibAPI PeImageSectionHeader *FindSectionPe(void *header, char *name);
LibAPI ExpandedPeExecutable *ExpandPeExecutableFormat(rawenv re, fhandle *fh);
LibAPI uint32_t RvaToFileOffsetPe(uint32_t rva, PeImageSectionHeader *Section);
LibAPI void *GetAtRVAFromSectionDataPe(uint32_t RVA, char *name, void *data, void *header);
LibAPI void *ReadAtRVAFromSectionPe(rawenv re, fhandle *fh, uint32_t RVA, uint32_t Size, char *name, void *header);
LibAPI void PrintPeExecutableFormat(ExpandedPeExecutable *EXE, rawenv re, uint32_t DataMax);

#define ImpFDecl(F)		F##FPTR
LibAPI __noinline uint64_t GetExport(LoadedPeExecutable *Import, const char *Name);
LibAPI LoadedPeExecutable *BindExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file, LoadedPeExecutable *Root);
LibAPI LoadedPeExecutable *LoadExecutable(rawenv re, conf_fsroot *root, bool Info, uint32_t InfoMax, const char *file);