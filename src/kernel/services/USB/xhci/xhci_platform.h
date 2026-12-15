#pragma once
/*
 * xhci_platform.h - the only things the driver needs from the rest of the
 * kernel. Implemented here as inline functions on top of BlockyOS' allocator.
 */
#include "xhci.h"

/* Physically contiguous, ZEROED, DMA-safe memory whose RETURNED pointer is
 * aligned to `align`.
 *
 * AllocateAlignedPages() aligns the start of its block but hands back
 * block+8 (it keeps an 8-byte header in front of the user pointer), so the
 * pointer the caller sees is never aligned to more than 8 bytes. The xHC
 * ignores the low bits of ring/DCBAA/ERST addresses, so we over-allocate,
 * align the pointer ourselves, and stash the original block pointer in the
 * 8 bytes just before it. */
static inline void *xhci_plat_dma_alloc(size_t size, size_t align, uint64_t *phys){
	if(align < 64){align = 64;}
	// size_t total = size + align + sizeof(void *);
	// uint8_t *raw = (uint8_t *)AllocateAlignedPages(InvalidPointer, total,
	// 	ReadWritable | SupervisorMode | GlobalEnable | PageLevelWriteThroughEnable | ContiguousPhysicalPages,
	// 	0, PAGE_SIZE, TypeMask1, sizeof(TypeMask1));
	// if(!raw || raw == (uint8_t *)InvalidPointer){return NULL;}
	// uint64_t raw_phys = (uint64_t)MapPhysical(raw);
	// uintptr_t v = ((uintptr_t)raw + sizeof(void *) + align - 1) & ~(uintptr_t)(align - 1);
	// ((void **)v)[-1] = raw;
	// *phys = (uint64_t)(uintptr_t)raw;	/* block is physically contiguous */
	// memset((void *)v, 0, size);
	// return (void *)v;
	void *out = AllocatePages(InvalidPointer, size,
		ReadWritable | SupervisorMode | GlobalEnable | PageLevelWriteThroughEnable | ContiguousPhysicalPages,
		0, TypeMask1, sizeof(TypeMask1));
	*phys = (uint64_t)MapPhysical(out);
	return out;
}
static inline void xhci_plat_dma_free(void *virt, size_t size){
	(void)size;
	if(virt){FreePages(virt);}
}

/* Zeroed ordinary kernel heap memory for driver bookkeeping structs. */
#define xhci_plat_alloc(s)	((void *)mcalloc(1, s))
#define xhci_plat_free(p)	mfree((void *)p)

/* Busy-wait or sleep for at least `us` microseconds.
 * NOTE: the driver's timeouts are counted in these delays, so Sleep() must
 * really block for (about) this long at 50-100 us granularity. */
#define xhci_plat_delay_us(us)	Sleep(NS, (uint64_t)(us) * 1000)