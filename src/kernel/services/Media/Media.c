#include "service.h"
#include "controllers/MediaCRT.h"

LocalAPICTimerCallbackDefinition(VMAMemoryPoll);
RawVideoMemoryAllocator *InitialiseVideoMemoryAllocator(void *videomemory, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *_Mode);
void *RequestVideoMemory(RawVideoMemoryAllocator *HND, 
	uint32_t X, uint32_t Y, uint32_t *W, uint32_t *H, CommonMutex_t *_Mtx
);

bool InitaliseVMA(void *videomemory, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Mode){
    if(((RawVideoMemoryAllocator *)VMAIState(false, NULL))->videomemory){return true;}
	// _DebugPrintf("pre:  H=%z V=%z Mode=0x%0z vm=0x%0z size=0x%0z",
	// 	(uint64_t)Mode->HorizontalResolution, (uint64_t)Mode->VerticalResolution,
	// 	(uint64_t)&Mode, (uint64_t)videomemory,
	// 	(uint64_t)(Mode->HorizontalResolution * Mode->VerticalResolution * sizeof(Pixel_t)));
	uint64_t out = (uint64_t)(InitialiseVideoMemoryAllocator(videomemory, Mode))->videomemory;
	SetINFOSeverity(0);	SetDEBUGSeverity(0);	SetERRORSeverity(0);
	return out;
}

static __linkersection(.bss) void *vmcontext;
static __linkersection(.bss) uint64_t vmcontextW, vmcontextH, 
									vmcontextMemoryX, vmcontextMemoryY;
static __linkersection(.bss) char stdout[PAGE_SIZE];
static __linkersection(.bss) FontGlyph **GlobalGlyphs;
static __linkersection(.bss) uint32_t GlobalGlyphTableLength;

bool SelectVideoContext(void *vm, void **Glyph, uint32_t NGlyphs){
	RawVideoMemoryAllocator *RVMA = VMAIState(false, NULL);
	GatedExecution(Mtx, {
		uint32_t cc = 0;
		for(; cc < RVMA->TotalAllocations; ++cc){
			if((RVMA->MemoryTags[cc].Base == vm) || (RVMA->MemoryTags[cc].BackBuffer == vm)){
				vmcontextW = RVMA->MemoryTags[cc].PixelWidth;	vmcontextH = RVMA->MemoryTags[cc].PixelHeight;
				break;
			}
		}
		if(cc == RVMA->TotalAllocations){GatedReturn(Mtx, false);}
		memset(stdout, 0, sizeof(stdout));
		vmcontext = vm;
		GlobalGlyphs = (FontGlyph **)Glyph;
		GlobalGlyphTableLength = NGlyphs;
		vmcontextMemoryX = 0x00;	vmcontextMemoryY = 0x00;
	});
	_DebugPrintf("\nVideo Context:\t{Ctx: 0x%0z, Dimensions: {%z:%z}, Stdout: 0x%0z, GContext: 0x%0z, NGContext: %z}\n", 
		vmcontext, vmcontextW, vmcontextH, stdout, GlobalGlyphs, GlobalGlyphTableLength);
	return true;
}

void VMGetCurrentCtx(void **vm, uint64_t *w, uint64_t *h, uint64_t *x, uint64_t *y, char **_stdout, void **GT, uint32_t *GTL){
	if(vm){*vm = vmcontext;}
	if(w){*w = vmcontextW;}
	if(h){*h = vmcontextH;}
	if(x){*x = vmcontextMemoryX;}
	if(y){*y = vmcontextMemoryY;}
	if(_stdout){*_stdout = stdout;}
	if(GT){*GT = (void *)GlobalGlyphs;}
	if(GTL){*GTL = GlobalGlyphTableLength;}
}

bool VideoPrintf(uint64_t pixel, uint32_t Scale, char *fmt, ...){
	if(!vmcontext || !GlobalGlyphs || !GlobalGlyphTableLength){return false;}
	va_list ls;	
	va_start(ls, fmt);
	bool out = va_VideoPrintf(pixel, Scale, fmt, ls);
	va_end(ls);
	return out;
}
bool va_VideoPrintf(uint64_t pixel, uint32_t Scale, char *fmt, va_list ls){
	if(!vmcontext || !GlobalGlyphs || !GlobalGlyphTableLength){return false;}
	uint64_t streamsize = sizeof(stdout);
	EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Mode = ((RawVideoMemoryAllocator *)VMAIState(false, NULL))->Mode;
	Mode.HorizontalResolution = vmcontextW;
	Mode.VerticalResolution = vmcontextH;
	Mode.PixelsPerScanLine = __min(vmcontextW, Mode.PixelsPerScanLine);
	TextCopyF(stdout, &streamsize, (const char **)&fmt, ls);
	PrintText8ByGlyph(vmcontext, &vmcontextMemoryX, &vmcontextMemoryY, (const FontGlyph **)GlobalGlyphs, GlobalGlyphTableLength, pixel, stdout, Scale, &Mode);
	{va_list _ls;	va_copy(_ls, ls);	va_DebugPrintf(fmt, _ls);	va_end(_ls);}
	//	The issue seems to be a Race Condition.
	{InitStaticMutex(Mtx);	UnlockMutex(Mtx);	PreflushVideoMemory(vmcontext, &Mtx);	MutexPoll(Mtx);}
	// _DebugPrintf("\nVideo Test");
	return true;
}

VideoPrintfForkImpl(INFO, EFI_YELLOW);
VideoPrintfForkImpl(ERROR, EFI_RED);
VideoPrintfForkImpl(DEBUG, EFI_BLUE);

void *AllocateVideoMemory(uint32_t X, uint32_t Y, uint32_t *W, uint32_t *H, CommonMutex_t *_Mtx){
	if(!((RawVideoMemoryAllocator *)VMAIState(false, NULL))->videomemory){return NULL;}
    return RequestVideoMemory(VMAIState(false, NULL), X, Y, W, H, _Mtx);
}
bool FreeVideoMemory(void *VM){
    if(!((RawVideoMemoryAllocator *)VMAIState(false, NULL))->videomemory){return NULL;}
    ReleaseVideoMemory(VMAIState(false, NULL), VM);
    return true;
}
bool PreflushVideoMemory(void *VM, CommonMutex_t *Mtx){
    if(!((RawVideoMemoryAllocator *)VMAIState(false, NULL))->videomemory){return false;}
    FlushVideoMemory(VMAIState(false, NULL), VM, Mtx);
    return true;
}