#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/services/Media/service.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/hardware/SSE/SSE.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

/*	
	Provide FontGlyph Helpers.
*/

//	1: bit 7 of each byte is the leftmost pixel (PSF style). 0: bit 0 is leftmost.
#define GLYPH_MSB_FIRST	1

//	Returns a (BitWidth x BitHeight) Pixel_t image, 0 where the glyph bit is clear and P where it is set.
//	Caller owns the returned buffer.
void *GlyphToImage(const FontGlyph *Glyph, Pixel_t P){
	if(!Glyph || !Glyph->Data || !Glyph->BitWidth || !Glyph->BitHeight){return NULL;}
	const uint64_t W = Glyph->BitWidth, H = Glyph->BitHeight;
	const uint64_t RowBytes = (W + 7) / 8;
	Pixel_t *Image = (Pixel_t *)mcalloc(W * H, sizeof(Pixel_t));
	if(!Image){return NULL;}
	for(uint64_t y = 0; y < H; ++y){
		// _DebugPrintf("\n");
		const uint8_t *Row = Glyph->Data + (y * RowBytes);
		for(uint64_t x = 0; x < W; ++x){
#if GLYPH_MSB_FIRST
			const uint8_t Bit = 7 - (x & 7);
#else
			const uint8_t Bit = x & 7;
#endif
			if((Row[x / 8] >> Bit) & 0x1){
				Image[(y * W) + x] = P;//	_DebugPrintf("#");
			}//else{_DebugPrintf("'");}
		}
	}
	return Image;
}