#pragma once

#include "memory.h"

#ifdef STR
	#undef STR
#endif
#define STR(Tok)	#Tok

LibAPI __noinline char *strclr(char *d);
LibAPI __noinline char *strnclr(char *d, uint64_t l);
LibAPI __noinline char *strcpy(char *d, char *s);
LibAPI __noinline char *strncpy(char *d, char *s, uint64_t l);
LibAPI __noinline uint64_t strcmp(char *a, char *b);
LibAPI __noinline uint64_t strncmp(char *a, char *b, uint64_t l);

#define strcheck(str, c) memcheckb((str), (c), strlen(str))

#define tobit(c) ((c) - '0')

typedef char *string;
typedef uint16_t char16_t;
typedef uint32_t char32_t;

enumdef(uint32_t, strtokflags_e){
	strtok__ForceSameBorderingDelims = 0x1,
	strtok__ForceDifferentBorderingDelims,
	strtok__ForceStartingDelim = 0x80000000,
	strtok__ForceEndingDelim = 0x00002000
};
typedef struct strtok_t{
	/// @brief A duplicate of the Token.
	char *dup, *dupr;
	/// @brief The recovered Token.
	char *tok;
	/// @brief The configured delims;
	char *delims;
	// The encountered delims
	char sdelim, edelim;
	uint32_t flags;
}strtok_t;

LibAPI strtok_t *strtok_i(char *in, char *delims, strtokflags_e enables);
LibAPI char *strtok_ff(strtok_t *tstate);
LibAPI char *strtok_k(strtok_t *tstate);
LibAPI void strtok_d(strtok_t *tstate);

LibAPI char *strspn(char *src, char *delims);
LibAPI char *nstrspn(char *src, char *delims);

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