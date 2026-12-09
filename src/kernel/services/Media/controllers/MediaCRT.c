#include "MediaCRT.h"

void *__noinline VMAIState(bool w, void *ptr){
    static __linkersection(.bss) RawVideoMemoryAllocator internal = {0};
    if(w){internal = *((RawVideoMemoryAllocator *)ptr);}
    return &internal;
}

LocalAPICTimerCallbackDefinition(VMAMemoryPoll){
	// _DebugPrintf("\nVMA Memory Poll");
	RawVideoMemoryAllocator *RVMA = VMAIState(false, NULL);
	
	//  We flush a Tag per Poll.
	VmaTag *Tag = RVMA->MemoryTags + ((RVMA->TotalAllocations - 1) % Ctr);
	if(!Tag || !RVMA->TotalAllocations){_DebugPrintf("\nNULL Tag");	return 0;}
	uint64_t cc = ((RVMA->TotalAllocations - 1) % Ctr);
	for(; cc < RVMA->TotalAllocations; ++cc){if(Tag->Ready){break;}else{Tag++;}}
	if(cc == RVMA->TotalAllocations){return UINT32_MAX;}
	for(uint64_t y = 0; y < Tag->PixelHeight; y++){
		void *Row = RVMA->videomemory + Tag->PixelX + ((y + Tag->PixelY) * RVMA->Mode.PixelsPerScanLine);
		memcpy(Row, Tag->Base + (y * Tag->PixelWidth), Tag->PixelWidth * sizeof(Pixel_t));
	}
	// _DebugPrintf("\tDone");
	if(Tag->Mtx){UnlockMutex(*Tag->Mtx);}
	// _DebugPrintf("\tDone");
	Tag->Ready = false;
	return UINT32_MAX;
}

//  RequestVideoMemory
//  ReleaseVideoMemory
//  FlushVideoMemory
RawVideoMemoryAllocator *InitialiseVideoMemoryAllocator(void *videomemory, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *_Mode){
	RawVideoMemoryAllocator *RVMA = (RawVideoMemoryAllocator *)VMAIState(false, NULL);
	memset(videomemory, 0, _Mode->PixelsPerScanLine * _Mode->VerticalResolution * sizeof(Pixel_t));
	*RVMA = (RawVideoMemoryAllocator){
		.MemoryTags = NULL, .TotalAllocations = 0, .Mode = *_Mode, 
		.videomemory = AllocNonMapped(videomemory, __roundup(_Mode->VerticalResolution * _Mode->PixelsPerScanLine * sizeof(Pixel_t), PAGE_SIZE) / PAGE_SIZE, 
			(ReadWritable | SupervisorMode | PageLevelWriteThroughEnable), 0x00), .vmphys = (uint64_t)videomemory
	};	
	_DebugPrintf("\nInitialised RVMA:\t{VM: 0x%0z, VMPhys: 0x%0z, MTags: 0x%0z, Mode: {HRes: %z, VRes: %z, PxPScanLine: %z, PxFmt: %z, BitMask: {%0z:%0z:%0z:%0z}}}", 
		(uint64_t)RVMA->videomemory, (uint64_t)RVMA->vmphys, (uint64_t)RVMA->MemoryTags, (uint64_t)RVMA->Mode.HorizontalResolution, 
		(uint64_t)RVMA->Mode.VerticalResolution, (uint64_t)RVMA->Mode.PixelsPerScanLine, (uint64_t)RVMA->Mode.PixelFormat, (uint64_t)RVMA->Mode.PixelInformation.ReservedMask, 
		(uint64_t)RVMA->Mode.PixelInformation.RedMask, (uint64_t)RVMA->Mode.PixelInformation.GreenMask, (uint64_t)RVMA->Mode.PixelInformation.BlueMask);
	if(!AddTimerEvent(0x00, UINT32_MAX, 0x01, false, NULL, NULL, (LocalAPICTimerCallback)&VMAMemoryPoll)){_DebugPrintf("Failed to Add Timer Event");	return NULL;}
	return RVMA;
}

void *RequestVideoMemory(RawVideoMemoryAllocator *HND, 
	uint32_t X, uint32_t Y, uint32_t *W, uint32_t *H, CommonMutex_t *_Mtx
){
	_DebugPrintf("\nAllocating Media Memory of %z:%z Dimensions at %z:%z", (uint64_t)*W, (uint64_t)*H, (uint64_t)X, (uint64_t)Y);
	if(!W || !H){_DebugPrintf("\nInvalid Media Buffer Dimensions");	return NULL;}
	const uint64_t _W = __min(HND->Mode.PixelsPerScanLine - X, *W), _H = __min(HND->Mode.VerticalResolution - Y, *H);
	*W = _W;	*H = _H;
	if(!_W || !_H){_DebugPrintf("\nInvalid Media Buffer Dimension Requirements");	return NULL;}
	GatedExecution(Mtx, {
		HND->TotalAllocations++;
		HND->MemoryTags = (VmaTag *)mrealloc(HND->MemoryTags, sizeof(VmaTag) * HND->TotalAllocations);
		VmaTag *Tag = HND->MemoryTags + (HND->TotalAllocations - 1);
		*Tag = (VmaTag){
			// .BackBuffer = AllocatePages(InvalidPointer, _W * _H * sizeof(Pixel_t), 
			// 	ReadWritable | UserMode | PageLevelWriteThroughEnable, 0x00, TypeMask1, sizeof(TypeMask1)), 
			.BackBuffer = NULL, .Base = AllocatePages(InvalidPointer, _W * _H * sizeof(Pixel_t), 
				ReadWritable | UserMode | PageLevelWriteThroughEnable, 0x00, TypeMask1, sizeof(TypeMask1)), 
			.PixelWidth = _W, .PixelHeight = _H, .PixelX = X, .PixelY = Y, .Ready = false, .Mtx = _Mtx
		};
		_DebugPrintf("\nVideo (0x%0z)Allocation[%z]: {Base: 0x%0z, BackBuffer: 0x%0z, Mutex: 0x%0z, Dimensions: {%z-%z:%z-%z}, Ready: %z}", 
			(uint64_t)(HND->MemoryTags + (HND->TotalAllocations - 1ULL)), (uint64_t)HND->TotalAllocations - 1ULL, (uint64_t)Tag->Base, (uint64_t)Tag->BackBuffer, 
			(uint64_t)Tag->Mtx, (uint64_t)Tag->PixelX, (uint64_t)Tag->PixelWidth, (uint64_t)Tag->PixelY, (uint64_t)Tag->PixelHeight, (uint64_t)Tag->Ready);
		GatedReturn(Mtx, Tag->Base);
	});
}

void FlushVideoMemory(RawVideoMemoryAllocator *HND, void *VM, CommonMutex_t *Mtx){
	GatedExecution(LocalMtx, {
		for(uint32_t cc= 0 ; cc < HND->TotalAllocations; ++cc){
			if(HND->MemoryTags[cc].Base == VM){
				HND->MemoryTags[cc].Ready = true;
				HND->MemoryTags[cc].Mtx = Mtx? Mtx: NULL;
				GatedReturn(LocalMtx, );
			}
		}
	});
	_DebugPrintf("\nPF Failure");
	return;
}

void ReleaseVideoMemory(RawVideoMemoryAllocator *HND, void *VM){
	GatedExecution(Mtx, {
		for(uint32_t cc= 0 ; cc < HND->TotalAllocations; ++cc){
			if(HND->MemoryTags[cc].Base == VM){
				mfree(HND->MemoryTags[cc].Base);
				if(HND->MemoryTags[cc].BackBuffer){mfree(HND->MemoryTags[cc].BackBuffer);}
				memcpy(HND->MemoryTags + cc, HND->MemoryTags + cc + 1, 
					sizeof(VmaTag) * (HND->TotalAllocations - (cc + 1)));
				HND->TotalAllocations--;
				break;
			}
		}
	});
	return;
}