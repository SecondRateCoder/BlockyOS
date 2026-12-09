#pragma once

#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"

LibAPI void *ReallocatePages(void *Phys, void *Base, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint64_t size, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize);

LibAPI void __noinline FreeAlignedPages(void *Page);
LibAPI void *AllocateAlignedPages(void *Phys, uint64_t size, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize);
LibAPI void *ReallocateAlignedPages(void *Phys, void *ptr, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint64_t size, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize);

LibAPI void *SafeAllocatePages(void *Physical, uint32_t Bytes, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize);

#define DefaultFixMemFrequency			(32ull)

#ifdef _DEBUG
#define MSafePrint(FMT, RET, ...)		/*printf(L"\n" FMT, __VA_ARGS__);*/	return RET;
#define MSafePrintNF(FMT, RET)			/*printf("\n" FMT);*/				return RET;
#define MSafePrintNR(FMT, ...)			/*printf("\n" FMT, __VA_ARGS__);*/	return;
#else
#define MSafePrint(FMT, RET, ...)		return RET;
#define MSafePrintNR(FMT, ...)			return;
#endif


#define BLOCKSIZE		PAGE_SIZE
#define dBLOCKS			(16)
#define dPOOLS			(4)
#define allocALIGN		(8)
#define TestAllocRng	nKB(12)
#define TestCmdRng		nKB(16)
#define fragMul(nb)		((nb) + (((nb) * 15) / 100))

enumdef(uint32_t, memdesc_e){memdesc_e__used = 0x1, memdesc_e__nofree = 0x2};

// These need to account for the Different Device Types.
/*
* @brief Get the end of the Memdesc_t buffer.
* @remarks Do not use this Macro, it is not safe
*/
#define getdescarrtrue(mp)	(memdesc_t *)((mp)->base + ((mp)->nblocks * BLOCKSIZE))
/*
* @brief Get the Beginning of the Descriptor Array Buffer
*/
#define getdescarrn(mp)		(memdesc_t *)((void *)getdescarrtrue(mp) - ((mp)->nDescriptors * sizeof(memdesc_t)))
/*
* @brief Get the Last Entry of the Descriptor Array Buffer
*/
#define getdescarrt(mp)		((getdescarrtrue(mp)) - 1)
typedef volatile struct memdesc_t{
	void *ptr;
	uint64_t nbytes;
	memdesc_e flags;
	volatile struct memdesc_t *next;
}__attribute__((aligned(allocALIGN))) memdesc_t;
// unsigned _ = sizeof(memdesc_t);
typedef volatile struct mempool_t{
	/// @brief A memory ptr of (.nblocks * BLOCKSIZE) aligned to 8-bytes.
	void *base;
	/// @brief The Number of BLOCKSIZE in .base
	uint64_t nblocks;
	/// @brief The Number of actual Descriptors from the end of Memory.
	uint64_t nDescriptors;
}mempool_t;
typedef volatile struct ml_t{
	uint32_t pool;
	bool free;
	memdesc_t mdesc;
	void *ptr;
}ml_t;

enumdef(uint32_t, alloctype_e){
	// The Passed Address is marked as constantly Chainging. Allocations pass a Ptr to a Ptr.
	// Read the Stored Ptr.
	attdynamic, 
	// Non-Immutable Pointer.
	attstatic, 
	// Align to various Boundaries.
	attalign2, attalign3, attalign4, attalign5, attalign6, attalign7, attalign8
};
typedef volatile struct allocstate_t{
	mempool_t *pools;
	uint32_t npools;
	uint64_t totalNAllocations;
}allocstate_t;

LibAPI volatile __malloc void *mmalloc(uint64_t nbytes);
LibAPI volatile __malloc void *mmalloczero(uint64_t nbytes);
LibAPI volatile __malloc void *mcalloc(uint64_t nItems, uint64_t itemSize);
LibAPI volatile __malloc void *mrealloc(volatile void *__restrict ptr, uint64_t new);
LibAPI ml_t descinfo(volatile void *__restrict ptr);
LibAPI volatile void *mclone_s(void *original, uint64_t target);
LibAPI volatile void *mclone(void *original);
LibAPI void mfree(void *__restrict ptr);

// Arbitrary Functions
LibAPI void printmem();
LibAPI bool mIsMapped(void *m);
LibAPI ml_t *mtest(uint32_t ntries, bool print);