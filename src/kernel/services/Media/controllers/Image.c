#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/math/float.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/services/Media/service.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/hardware/SSE/SSE.h"

/*
	Provides Image Helpers
*/

//	Assumes 32-bit Pixels
//	Fills a (Scale x Scale) block of Pixels at Target.
//	Width is the row stride of the Target buffer, in Pixels.
void PlacePixel8Bpp(void *Target, uint64_t Width, Pixel_t Pixel, uint32_t Scale){
	if(!Target){return;}
	if(!Scale){Scale = 1;}
	Pixel_t *Base = (Pixel_t *)Target;
	for(uint64_t y = 0; y < Scale; ++y){
		Pixel_t *Row = Base + (y * Width);
		for(uint64_t x = 0; x < Scale; ++x){Row[x] = Pixel;}
	}
}

//	Samples the (Scan x Scan) block starting at (x, y). Width is the row stride in Pixels.
//	Result per channel = 3/4 block average + 1/4 of the pixel furthest from that average.
//	The caller must make sure the block lies inside the bitmap.
Pixel_t GetWeightedPixel8Bpp(const void *Bmp, uint64_t Width, uint64_t x, uint64_t y, uint8_t Scan){
	if(!Bmp){return 0;}
	if(!Scan){Scan = 1;}
	const Pixel_t *Base = (const Pixel_t *)Bmp + (y * Width) + x;
	uint64_t Sum[4] = {0, 0, 0, 0};
	for(uint64_t _y = 0; _y < Scan; ++_y){
		const Pixel_t *Row = Base + (_y * Width);
		for(uint64_t _x = 0; _x < Scan; ++_x){
			for(int c = 0; c < 4; ++c){Sum[c] += (Row[_x] >> (8 * c)) & 0xFF;}
		}
	}
	const uint64_t N = (uint64_t)Scan * Scan;
	uint32_t Avg[4];
	for(int c = 0; c < 4; ++c){Avg[c] = (uint32_t)(Sum[c] / N);}

	//	Find the pixel with the largest total per-channel distance from the average.
	uint32_t Extreme = *Base;
	uint64_t BestDiff = 0;
	for(uint64_t _y = 0; _y < Scan; ++_y){
		const Pixel_t *Row = Base + (_y * Width);
		for(uint64_t _x = 0; _x < Scan; ++_x){
			uint64_t Diff = 0;
			for(int c = 0; c < 4; ++c){
				uint32_t v = (Row[_x] >> (8 * c)) & 0xFF;
				Diff += (v > Avg[c])? (v - Avg[c]): (Avg[c] - v);
			}
			if(Diff > BestDiff){BestDiff = Diff;	Extreme = Row[_x];}
		}
	}

	uint32_t Out = 0;
	for(int c = 0; c < 4; ++c){
		uint32_t e = (Extreme >> (8 * c)) & 0xFF;
		Out |= (((3 * Avg[c]) + e) / 4) << (8 * c);
	}
	return (Pixel_t)Out;
}

//	div == false:	New is (w * scale) x (h * scale), each source pixel becomes a scale x scale block.
//	div == true:	New is (w / scale) x (h / scale), each scale x scale block is merged with a weighted sample.
void ScaleImage(const void *__restrict Original, void *__restrict New, const bool div, const uint32_t scale, const uint64_t w, const uint64_t h){
	if(!Original || !New || !w || !h){return;}
	const uint32_t s = scale? scale: 1;
	const Pixel_t *Src = (const Pixel_t *)Original;
	Pixel_t *Dst = (Pixel_t *)New;
	if(!div){
		const uint64_t nw = w * s;
		for(uint64_t _h = 0; _h < h; ++_h){
			for(uint64_t _w = 0; _w < w; ++_w){PlacePixel8Bpp(Dst + (_h * s * nw) + (_w * s), nw, Src[(_h * w) + _w], s);}
		}
	}else{
		const uint64_t nw = w / s, nh = h / s;
		for(uint64_t _h = 0; _h < nh; ++_h){
			for(uint64_t _w = 0; _w < nw; ++_w){Dst[(_h * nw) + _w] = GetWeightedPixel8Bpp(Src, w, _w * s, _h * s, (uint8_t)s);}
		}
	}
}