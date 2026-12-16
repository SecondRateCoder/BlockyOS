#pragma once

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/math/math.h"
#include "kernel/libcrt/def.h"

LibAPI GenericChecksum *ResolveGenericChecksum(void *ptr, uint64_t nbytes);

LibAPI void *memcpy(void *__restrict dst, const void *__restrict src, size_t len);
LibAPI errno_t memmove_s(void *__restrict a, size_t alen, const void *__restrict b, size_t blen);
LibAPI int memcmp(const void *a, const void *b, size_t len);
LibAPI void *memset(void *buffer, int val, size_t len);
//	Repeat Random Bytes across a Buffer
LibAPI __noinline void memsetr(void *dst, size_t len);

LibAPI void *memacopy(void *ptr, uint64_t l);

LibAPI bool memcheckb(void *p, uint8_t b, uint64_t n);
LibAPI bool memcheckw(void *p, uint16_t w, uint64_t n);
LibAPI bool memcheckl(void *p, uint32_t l, uint64_t n);
LibAPI bool memcheckll(void *p, uint64_t ll, uint64_t n);