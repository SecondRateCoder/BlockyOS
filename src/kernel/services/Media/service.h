#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/memory/string.h"
#include "compile/toolchain/gnu-efi-build/x86_64/include/efi/efi.h"

#define PixelC(A,R,G,B)  (((uint32_t)(A)<<24)|((uint32_t)(R)<<16)|((uint32_t)(G)<<8)|(uint32_t)(B))
#define PixelFC(A,R,G,B) PixelC((uint8_t)((A)*255),(uint8_t)((R)*255),(uint8_t)((G)*255),(uint8_t)((B)*255))

LibAPI bool InitaliseVMA(void *videomemory, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Mode);
LibAPI void *AllocateVideoMemory(uint32_t X, uint32_t Y, uint32_t *W, uint32_t *H, CommonMutex_t *_Mtx);
LibAPI bool PreflushVideoMemory(void *VM, CommonMutex_t *Mtx);
LibAPI bool FreeVideoMemory(void *VM);

LibAPI bool VideoPrintf(uint64_t pixel, uint32_t Scale, char *fmt, ...);
LibAPI bool va_VideoPrintf(uint64_t pixel, uint32_t Scale, char *fmt, va_list ls);
LibAPI bool SelectVideoContext(void *vm, void **Glyph, uint32_t NGlyphs);
LibAPI void VMGetCurrentCtx(void **vm, uint64_t *w, uint64_t *h, uint64_t *x, uint64_t *y, char **_stdout, void **GT, uint32_t *GTL);

//	(uint8_t)ALPHA, (uint8_t)RED, (uint8_t)BLUE, (uint8_t)GREEN
typedef uint32_t Pixel_t;

//  Each bit corresponds to a Single Unit of Media
typedef struct{
	uint32_t	Matcher;
	//	The width of the Glyph, in bits.
	//		Must be rounded to 8.
	uint16_t	BitWidth, BitHeight;
	//	The number of empty units that should be placed before actually printing the Glyph
	uint16_t	VerticalStride, HorizontalStride;
	uint8_t		Data[];
}FontGlyph;

enumdef(char, va_TextCopyFFormat_e){
	FormatStart = '%', FormatIntegerBase = '.', 
	FormatUInteger8 = 'u', FormatUInteger16 = 'h', FormatUInteger32 = 'l', FormatUInteger64 = 'z', 
	FormatInteger8 = 'o', FormatInteger16 = 'e', FormatInteger32 = 'r', FormatInteger64 = 'i', 
	FormatString = 's', FormatChar = 'c', FormatHex = '0', FormatInteger = '1', FormatBinary = '2'
};

LibAPI void __noinline TextCopyF(char *stream, uint64_t *size, const char *f, ...);
LibAPI void va_TextCopyF(char *stream, uint64_t *size, const char **f, va_list ls);
LibAPI uint64_t PrintGlyph(void *__restrict Memory, const FontGlyph *__restrict Glyph, const Pixel_t P, uint32_t Scale, const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *__restrict Mode);
LibAPI void __noinline PrintText8ByGlyph(void *__restrict Memory, uint64_t *__restrict X, uint64_t *__restrict Y,
	const FontGlyph **GlyphTable, const uint32_t TableLength, const Pixel_t P, char *__restrict Text,
	uint32_t Scale, const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *__restrict Mode);

#define PrintTextNByGlyph(M, W, H, X, Y, GT, GTL, P, Txt, Scl, Md)	{	\
	uint64_t __9Len8 = 0;	\
	for(; (Txt)[__9Len8]; __9Len8++){;}	\
	char *__9Bfr8 = mcalloc(__9Len8, sizeof(*(Txt)));	\
	while(__9Len8--){__9Bfr8[__9Len8] = (char)(Txt)[__9Len8];}	\
	PrintText8ByGlyph(M, W, H, X, Y, GT, GTL, Txt, Scl, Md);	\
	mfree(__9Bfr8);	\
}

#define VideoPrintfForkDecl(Type)	\
	LibAPI void Set##Type##Severity(uint32_t Severity);	\
	LibAPI bool __noinline Type##Printf(uint32_t Sev, uint64_t pixel, uint32_t Scale, char *fmt, ...)
#define VideoPrintfForkImpl(Type, COLOR)	\
	static __linkersection(.bss) uint32_t Type##Severity;	\
	void Set##Type##Severity(uint32_t Severity){Type##Severity = Severity;}	\
	bool __noinline Type##Printf(uint32_t Sev, uint64_t pixel, uint32_t Scale, char *fmt, ...){	\
		static __linkersection(.rdata) char *Type##Msg = "\n["STR(Type)"]\t{0x%0z, %z}]:\t";	\
		if((Sev < Type##Severity) || !GlobalGlyphs || !GlobalGlyphTableLength){return false;}	\
		if(*fmt == '\n' || *fmt == '\r'){fmt++;}	\
		VideoPrintf(COLOR, 1, Type##Msg, (uint64_t)__caller, (uint64_t)Sev);	\
		{va_list ls;	va_start(ls, fmt);	bool out = va_VideoPrintf(pixel, Scale, fmt, ls);	va_end(ls);	return out;}	\
	}

#ifdef INFO
	#undef INFO
#endif
VideoPrintfForkDecl(INFO);
#ifdef ERROR
	#undef ERROR
#endif
VideoPrintfForkDecl(ERROR);
#ifdef DEBUG
	#undef DEBUG
#endif
VideoPrintfForkDecl(DEBUG);
LibAPI void PlacePixel8Bpp(void *Target, uint64_t Width, Pixel_t Pixel, uint32_t Scale);
LibAPI Pixel_t GetWeightedPixel8Bpp(const void *Bmp, uint64_t Width, uint64_t x, uint64_t y, uint8_t Scan);
LibAPI void ScaleImage(const void *__restrict Original, void *__restrict New, const bool div, const uint32_t scale, const uint64_t w, const uint64_t h);
LibAPI void *GlyphToImage(const FontGlyph *Glyph, Pixel_t P);