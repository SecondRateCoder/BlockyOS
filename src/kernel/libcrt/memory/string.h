#pragma once

#include "memory.h"

#ifdef STR
	#undef STR
#endif
#define STR(Tok)	#Tok

#define strncmp(a, b, len) memcmp((a), (b), (len))
#define strcmp(a, b) (strlen(a) != strlen(b)? false: memcmp((a), (b), strlen(a)))

#define strncpy(dest, src, len) memcpy((dest), (src), (len))
#define strcpy(dest, src) memcpy((dest), (src), __min(strlen(dest), strlen(src)))

#define strnclr(str, len) memset((str), 0, (len))
#define strclr(str) memset((str), 0, strlen(str))

#define strcheck(str, c) memcheckb((str), (c), strlen(str))

#define tobit(c) ((c) - '0')

typedef char *string;
typedef uint16_t char16_t;
typedef uint32_t char32_t;

#define NULLSTR {0}

bool isascii(char c);
LibAPI bool isdigit(char c);
LibAPI size_t strlen(const char *str);
LibAPI size_t strlen16(const char16_t *str);
LibAPI size_t strlen32(const char32_t *str);
LibAPI bool strchecks(const char *str, const char *snippet);
LibAPI int strcmpc(const char *a, const char *b);

char *strdup(const char *src);

LibAPI int8_t tobitcomplex(char c);
LibAPI int8_t tobyte(const char *str);
LibAPI int16_t toword(const char *str);
LibAPI int32_t tolong(const char *str);
LibAPI ssize_t tolonglong(const char *str);

LibAPI bool pattmatch(const char *pattern, const char *str);