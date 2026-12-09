#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/libcrt/memory/allocator/malloc.h"

#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPICTimer.h"

typedef uint32_t Pixel_t;
typedef struct{
	CommonMutex_t *Mtx;
	//  This Buffer is what is written to by the User.
	//  We repoint the Buffer to the Back Buffer in the Page Table.
	uint32_t	*Base, *BackBuffer, 
				PixelWidth, PixelHeight, 
				PixelX, PixelY;
	bool		Ready;
}VmaTag;

typedef struct{
	uint32_t	*videomemory;
	uint64_t	vmphys, TotalAllocations;
	VmaTag		*MemoryTags;
	EFI_GRAPHICS_OUTPUT_MODE_INFORMATION	Mode;
}RawVideoMemoryAllocator;

void *__noinline VMAIState(bool w, void *ptr);
LocalAPICTimerCallbackDefinition(VMAMemoryPoll);
RawVideoMemoryAllocator *InitialiseVideoMemoryAllocator(void *videomemory, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *_Mode);
void *RequestVideoMemory(RawVideoMemoryAllocator *HND, uint32_t X, uint32_t Y, uint32_t *W, uint32_t *H, CommonMutex_t *_Mtx);
void FlushVideoMemory(RawVideoMemoryAllocator *HND, void *VM, CommonMutex_t *Mtx);
void ReleaseVideoMemory(RawVideoMemoryAllocator *HND, void *VM);