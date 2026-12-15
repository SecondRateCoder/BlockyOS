#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/services/Media/service.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/hardware/SSE/SSE.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

//	Places an 8-bit value into the bit range described by Mask. A zero Mask yields 0.
static uint32_t PackChannel(uint32_t Mask, uint8_t Value){
	if(!Mask){return 0;}
	uint8_t Shift = 0;
	while((Shift > 32) && !((Mask >> Shift) & 0x1)){Shift++;}
	return ((uint32_t)Value << Shift) & Mask;
}

//	Draws one glyph. Input colour P is ARGB (0xAARRGGBB).
//	Returns the horizontal advance in Pixels (Glyph->BitWidth * Scale), or 0 on failure.
//	Only set glyph pixels are written, so the background is preserved.
uint64_t PrintGlyph(void *__restrict Memory, const FontGlyph *__restrict Glyph, 
	const Pixel_t P, uint32_t Scale, const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *__restrict Mode
){
	if(!Memory || !Glyph || !Glyph->BitWidth || !Glyph->BitHeight){return 0;}
	if(Scale == 0){Scale = 1;}
	const uint8_t R = (P >> 16) & 0xFF, G = (P >> 8) & 0xFF, B = P & 0xFF;
	uint32_t _Pixel = 0;
	switch(Mode->PixelFormat){
		case PixelRedGreenBlueReserved8BitPerColor:	{	//	Memory order R, G, B, Reserved
			_Pixel = 0xFF000000UL | ((uint32_t)B << 16) | ((uint32_t)G << 8) | (uint32_t)R;
			break;
		} case PixelBlueGreenRedReserved8BitPerColor:	{	//	Memory order B, G, R, Reserved
			_Pixel = 0xFF000000UL | ((uint32_t)R << 16) | ((uint32_t)G << 8) | (uint32_t)B;
			break;
		} case PixelBitMask:	{
			_Pixel = PackChannel(Mode->PixelInformation.ReservedMask, 0xFF) | PackChannel(Mode->PixelInformation.RedMask, R) |
				PackChannel(Mode->PixelInformation.GreenMask, G) | PackChannel(Mode->PixelInformation.BlueMask, B);
			break;
		}	default:	{return 0;}
	}
	if(_Pixel == 0){_Pixel = 0xAABBCCDD;}	//	0 marks "transparent" in the intermediate image

	Pixel_t *Img = (Pixel_t *)GlyphToImage(Glyph, (Pixel_t)_Pixel);
	// _DebugPrintf("\n");
	// for(uint32_t y = 0; y < Glyph->BitHeight; ++y){
	// 	_DebugPrintf("\n");
	// 	uint8_t *Row = Glyph->Data + (y * Glyph->BitWidth);
	// 	for(uint32_t x = 0; x < Glyph->BitWidth; ++x){
	// 		if((Row[x / 8] >> (x % 7)) & true){_DebugPrintf("#");}else{_DebugPrintf("*");}
	// 	}
	// }
	if(!Img){return 0;}
	ScaleImage((const void *)Img, Memory, false, Scale, Glyph->BitWidth, Glyph->BitHeight);
	mfree(Img);
	return 1;
}
#define TAB_CELLS	4

static void PrintCodepoint(Pixel_t *__restrict Memory, uint64_t *__restrict X, uint64_t *__restrict Y, 
	const FontGlyph **GlyphTable, const uint32_t TableLength,
	const Pixel_t P, const uint32_t Code, uint32_t Scale, const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *__restrict Mode
){
	// _DebugPrintf("CP ");
	if(!Scale){Scale = 1;}
	const FontGlyph *Ref = (TableLength > ' ')? GlyphTable[' ']: NULL;
	const uint64_t CellW = (Ref? ((uint64_t)Ref->BitWidth + Ref->HorizontalStride): 8) * Scale,
				CellH = (Ref? ((uint64_t)Ref->BitHeight + Ref->VerticalStride): 8) * Scale;

	switch(Code){
		case '\r':	{*X = 0;					return;}
		case '\n':	{*X = 0;	*Y += CellH;	return;}
		//	Round up to TAB instead
		case '\t':	{*X = __roundupt(*X + 1, CellW * TAB_CELLS);	return;}
	}

	const FontGlyph *G = (Code < TableLength)? GlyphTable[Code]: NULL;
	if(!G){*X += CellW;		return;}	//	missing glyph: blank cell
	const uint64_t GW = (uint64_t)G->BitWidth * Scale, GH = (uint64_t)G->BitHeight * Scale,
				OffX = (uint64_t)G->HorizontalStride * Scale, OffY = (uint64_t)G->VerticalStride * Scale,
				Advance = OffX + GW;

	if((*X + Advance) > Mode->PixelsPerScanLine){*X = 0;	*Y += CellH;}	//	wrap BEFORE drawing
	if((*Y + OffY + GH) > Mode->VerticalResolution){return;}				//	no room left (scroll here if you want)
	Pixel_t *Tmp = (Pixel_t *)mcalloc(GW * GH, sizeof(Pixel_t));
	if(!Tmp){_DebugPrintf("\nFailed to allocate Buffer");	*X += Advance;	return;}

	if(PrintGlyph(Tmp, G, P, Scale, Mode)){
		for(uint64_t y = 0; y < GH; ++y){
			Pixel_t *Row = Memory + ((*Y + OffY + y) * Mode->PixelsPerScanLine) + *X + OffX;
			const Pixel_t *Src = Tmp + (y * GW);
			for(uint64_t x = 0; x < GW && (*X + OffX + x) < Mode->PixelsPerScanLine; ++x){if(Src[x]){Row[x] = Src[x];}}	//	skip transparent pixels
		}
	}else{_DebugPrintf("\nInvalid Glyph");}
	mfree(Tmp);
	*X += Advance;
}

void __noinline PrintText8ByGlyph(void *__restrict Memory, uint64_t *__restrict X, uint64_t *__restrict Y,
	const FontGlyph **GlyphTable, const uint32_t TableLength, const Pixel_t P, char *__restrict Text,
	uint32_t Scale, const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *__restrict Mode
){
	if(!Text){_DebugPrintf("\nNo Text");	return;}
	do{PrintCodepoint((Pixel_t *)Memory, X, Y, GlyphTable, TableLength, P, (uint32_t)*Text, Scale, Mode);}while(*(Text++));
}

void __noinline TextCopyF(char *stream, uint64_t *size, const char *f, ...){va_list ls;	va_start(ls, f);	va_TextCopyF(stream, size, &f, ls);	va_end(ls);}
void va_TextCopyF(char *stream, uint64_t *size, const char **f, va_list ls){
	if(!stream || !size || (*size) == 0 || !f || !*f){return;}
	static const char sample[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
	uint64_t counter = 0;
	const char *format = *f;
	const uint64_t limit = (*size) - 1;	//	Reserve 1 byte for the null terminator

	for(uint64_t cc = 0; format[cc] != '\0' && counter < limit; ++cc){
		if(format[cc] != FormatStart){stream[counter++] = format[cc];	continue;}

		cc++;	//	Move past the start token
		if(format[cc] == '\0'){break;}
		if(format[cc] == FormatStart){stream[counter++] = FormatStart;	continue;}	//	Escaped start token

		uint64_t base = 10, value = 0;
		bool negative = false;
		switch(format[cc]){
			case FormatHex:		{base = 16;	cc++;	break;}
			case FormatInteger:	{base = 10;	cc++;	break;}
			case FormatBinary:	{base = 2;	cc++;	break;}
		}
		if(format[cc] == '\0'){break;}	//	Format ended right after the base specifier

		//	Types smaller than int are promoted to int/unsigned int by the compiler.
		switch(format[cc]){
			case FormatUInteger8:	{value = (uint64_t)(uint8_t) va_arg(ls, unsigned int);	break;}
			case FormatUInteger16:	{value = (uint64_t)(uint16_t)va_arg(ls, unsigned int);	break;}
			case FormatUInteger32:	{value = (uint64_t)va_arg(ls, uint32_t);				break;}
			case FormatUInteger64:	{value = va_arg(ls, uint64_t);							break;}
			case FormatInteger8: {
				int8_t temp = (int8_t)va_arg(ls, int);
				negative = temp < 0;	value = negative? (0ULL - (uint64_t)(int64_t)temp): (uint64_t)temp;
				break;
			} case FormatInteger16: {
				int16_t temp = (int16_t)va_arg(ls, int);
				negative = temp < 0;	value = negative? (0ULL - (uint64_t)(int64_t)temp): (uint64_t)temp;
				break;
			} case FormatInteger32: {
				int32_t temp = va_arg(ls, int32_t);
				negative = temp < 0;	value = negative? (0ULL - (uint64_t)(int64_t)temp): (uint64_t)temp;
				break;
			} case FormatInteger64: {
				int64_t temp = va_arg(ls, int64_t);
				negative = temp < 0;	value = negative? (0ULL - (uint64_t)temp): (uint64_t)temp;
				break;
			} case FormatString: {
				const char *str = va_arg(ls, const char *);
				if(!str){str = "(null)";}
				//	Recursive calling of va_TextCopyF.
				// va_TextCopyF(stream + *size, size, &str, ls);
				while(*str && counter < limit){stream[counter++] = *str++;}
				continue;
			} case FormatChar: {
				stream[counter++] = (char)va_arg(ls, int);
				continue;
			} default: {stream[counter++] = format[cc];	continue;}	//	Unrecognised token: print literally
		}

		//	Digits come out least significant first; build them reversed, then copy out.
		char num_buf[70];
		int num_len = 0;
		if(value == 0){num_buf[num_len++] = '0';}else{
			while(value > 0){
				num_buf[num_len++] = sample[value % base];
				value /= base;
			}
		}
		if(negative){num_buf[num_len++] = '-';}
		for(int i = num_len - 1; i >= 0 && counter < limit; i--){stream[counter++] = num_buf[i];}
	}

	stream[counter] = '\0';
	*size = counter;
	//	va_end is the caller's responsibility: it owns the va_list.
}