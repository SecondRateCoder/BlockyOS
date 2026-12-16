#include "string.h"
#include "allocator/malloc.h"

#define strlencommon(str, len)	uint64_t len = 0;	while((str)[(len)]){(len)++;}

size_t strlen(const char *str){if(!str){return 0;}			strlencommon(str, len);	return len;}
size_t strlen16(const char16_t *str){if(!str){return 0;}	strlencommon(str, len);	return len;}
size_t strlen32(const char32_t *str){if(!str){return 0;}	strlencommon(str, len);	return len;}

__noinline uint64_t strncmp(char *a, char *b, uint64_t l){return memcmp(a, b, l);}
__noinline uint64_t strcmp(char *a, char *b){const uint64_t l = strlen(a);	if(l != strlen(b)){return l;}else{return memcmp(a, b, l);}}
__noinline char *strncpy(char *d, char *s, uint64_t l){return memcpy(d, s, l);}
__noinline char *strcpy(char *d, char *s){const uint64_t ld = strlen(d), ls = strlen(s); return strncpy(d, s, __min(ls, ld));}
__noinline char *strnclr(char *d, uint64_t l){return memset(d, 0, l);}
__noinline char *strclr(char *d){return strnclr(d, strlen(d));}

char *strdup(const char *src){
	const uint64_t tmp = strlen(src);
	char *out = (char *)mcalloc(tmp + 1, sizeof(char));
	memcpy(out, src, tmp);
	return out;
}

bool strchecks(const char *str, const char *snippet){
	const size_t str_len = strlen(str), 
			snip_len = strlen(snippet);
	if(snip_len > str_len || snip_len == 0){return false;}
	
	size_t temp = str_len - snip_len;
	for(size_t cc = 0; cc <= temp; ++cc) {
		if(memcmp(str + cc, snippet, snip_len) == 0){return true;}
	}
	return false;
}

int strcmpc(const char *a, const char *b){
	while(*a && (*a == *b)){
		a++;
		b++;
	}
	return *(const unsigned char*)a - *(const unsigned char*)b;
}

bool isascii(char c){
	if((c >= 0) && (c < 256)){return true;}
	return false;
}

bool isdigit(char c){return (c >= '0') && (c <= '9');}
int8_t tobitcomplex(char c){
	if(isdigit(c)){return c - '0';}
	return -1;
}

int8_t tobyte(const char *str){
	int8_t out = 0;
	while(isdigit(*str)){
		out = (out * 10) + (*str - '0');
		str++;
	}
	return out;
}

int16_t toword(const char *str){
	bool negative = false;
	int16_t out = 0;
	if(*str == '-'){
		negative = true;
		str++;
	}
	while(isdigit(*str)){
		out = (out * 10) + (*str - '0');
		str++;
	}
	return negative ? -out : out;
}

int32_t tolong(const char *str){
	bool negative = false;
	long out = 0;
	if(*str == '-'){
		negative = true;
		str++;
	}
	while(isdigit(*str)){
		out = (out * 10) + (*str - '0');
		str++;
	}
	return negative ? -out : out;
}

ssize_t tolonglong(const char *str){
	bool negative = false;
	ssize_t out = 0;
	if(*str == '-'){
		negative = true;
		str++;
	}
	while(isdigit(*str)){
		out = (out * 10) + (*str - '0');
		str++;
	}
	return negative ? -out : out;
}

static bool match_rec(const char *p, const char *s){
	if(!*p){return !*s;}
	if(*p == '*' && *(p+1) == '*' && *(p+2) == '*'){
		// Block wildcard ***
		p += 3;
		if(!*p){
			// No proceeding char, match to end
			return true;
		}
		char proceed = *p;
		// Skip in s until find proceed
		while(*s){
			if(*s == proceed){if(match_rec(p, s)){return true;}}
			s++;
		}
		return false;
	}else if(*p == '*'){
		// Single char wildcard
		p++;
		if(!*s){return false;}
		return match_rec(p, s+1);
	}else{
		if(*p != *s){return false;}
		return match_rec(p+1, s+1);
	}
}

bool pattmatch(const char *pattern, const char *str){
	// Preprocess pattern to handle escapes
	uint64_t len = strlen(pattern);
	char *proc = (char *)mcalloc(1, len + 1);
	uint64_t i = 0, j = 0;
	while(pattern[i]){
		if(pattern[i] == '\\' && pattern[i+1]){
			proc[j++] = pattern[i+1];
			i += 2;
		}else{proc[j++] = pattern[i++];}
	}
	proc[j] = 0;

	bool result = match_rec(proc, str);
	mfree(proc);
	return result;
}
strtok_t *strtok_i(char *in, char *delims, strtokflags_e enables){
	if(
		(__check(enables, strtok__ForceSameBorderingDelims) || __check(enables, strtok__ForceDifferentBorderingDelims)) &&
		(__check(enables, strtok__ForceEndingDelim) || __check(enables, strtok__ForceStartingDelim))
	){return NULL;}
	if(__check(enables, strtok__ForceSameBorderingDelims) && __check(enables, strtok__ForceDifferentBorderingDelims)){return NULL;}
	strtok_t *out = (strtok_t *)mcalloc(1, sizeof(strtok_t));
	out->dupr = strdup(in);
	out->dup = out->dupr;
	out->delims = strdup(delims);
	out->sdelim = *in;
	out->edelim = in[strlen(in) - 1];
	out->flags = enables;
	return out;
}

char *strspn(char *src, char *delims){
	while(*src && src[1]){
		if(strcheck(delims, *src)){return src;}
		src++;
	}
	return src;
}

char *nstrspn(char *src, char *delims){
	while(*src && src[1]){
		if(!strcheck(delims, *src)){return src;}
		src++;
	}
	return src;
}

char *strtok_k(strtok_t *tstate){
	if(!tstate || !tstate->dup || !tstate->delims){return NULL;}

	char *s = tstate->tok;
	if(!tstate->edelim || !tstate->sdelim){return NULL;}
	if(!s){s = tstate->dup;}

	/* Skip leading delimiters */
	s = nstrspn(s, tstate->delims);
	if(*s == '\0'){
		tstate->tok = NULL;
		return NULL;
	}
	char *start = s;

	/* Find end of token */
	s = (strcheck(tstate->delims, *start)? start: strspn(start, tstate->delims));

	if(*s != '\0'){
		char sdel = *s; // Set to *s if is the start of the string
		char edel = 0;

		/* === FLAG: ForceSameBorderingDelims === */
		if(__check(tstate->flags, strtok__ForceSameBorderingDelims)){
			/* Look ahead to find the next delimiter */
			char *next = strspn(s, tstate->delims);

			if(*next != '\0'){
				edel = *next;

				/* If the next delimiter differs, skip this token */
				if(edel != sdel){
					tstate->tok = next + 1;
					return strtok_k(tstate);
				}
			}
		}

		/* === FLAG: ForceDifferentBorderingDelims === */
		if(tstate->flags & strtok__ForceDifferentBorderingDelims){
			if(sdel == edel){
				/* Skip this token */
				tstate->tok = s + 1;
				return strtok_k(tstate);
			}
		}

		/* === FLAG: ForceStartingDelim (high word OR) === */
		if(tstate->flags & strtok__ForceStartingDelim)
			{sdel |= (char)(strtok__ForceStartingDelim >> 24);}

		/* === FLAG: ForceEndingDelim (low word OR) === */
		if(tstate->flags & strtok__ForceEndingDelim)
			{edel |= (char)(strtok__ForceEndingDelim & 0xFF);}

		/* Store delimiters */
		tstate->sdelim = sdel;
		tstate->edelim = edel;

		/* Null‑terminate token */
		*s = '\0';
		tstate->tok = s + 1;
	}else{
		/* End of string */
		tstate->sdelim = '\0';
		tstate->edelim = '\0';
		tstate->tok = NULL;
	}

	return start;
}

char *strtok_ff(strtok_t *tstate){
	if(!tstate || !tstate->dup){return NULL;}

	/* If no token has ever been parsed, the whole string is unparsed */
	if(!tstate->tok){return NULL;}

	/* If tok points to end of string, nothing left */
	if(*(tstate->tok) == '\0'){return NULL;}
	char *out = tstate->tok;
	return out;
}

void strtok_d(strtok_t *tstate){
	mfree(tstate->dupr);
	mfree(tstate->delims);
	mfree(tstate);
}