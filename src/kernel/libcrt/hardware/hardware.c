#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "hardware.h"

bool TestMSR(void){
    struct cpuid_result{
        uint32_t eax;
        uint32_t ebx;
        uint32_t ecx;
        uint32_t edx;
    };
    struct cpuid_result r = {0};
    __cpuid(1, r.eax, r.ebx, r.ecx, r.edx);
    return (r.edx & CPUID_FEAT_EDX_MSR) != 0;
}

uint64_t ReadMSR(uint32_t msr){
    uint32_t lo, hi;
    __asm__ volatile(
        "rdmsr"
        : "=a"(lo), "=d"(hi)
        : "c"(msr)
    );
    return ((uint64_t)hi << 32) | lo;
}

void WriteMSR(uint32_t msr, uint64_t value){
    uint32_t lo = (uint32_t)value, 
            hi = (uint32_t)(value >> 32);
    __asm__ volatile(
        "wrmsr"
        :
        : "c"(msr), "a"(lo), "d"(hi)
        : "memory"
    );
}

static const char *Reg64Names[16] = {
    "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
    "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"
};
static const char *Reg32Names[16] = {
    "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
    "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
};

// Minimal freestanding string helpers
static size_t AppendStr(char *dst, size_t max, size_t pos, const char *src){
    while(*src && pos + 1 < max){dst[pos++] = *src++;}
    if (max > 0) dst[pos] = '\0';
    return pos;
}

static size_t AppendHex64(char *dst, size_t max, size_t pos, uint64_t val){
    const char hex[] = "0123456789abcdef";
    pos = AppendStr(dst, max, pos, "0x");
    if(val == 0){return AppendStr(dst, max, pos, "0");}

    char tmp[16];
    int i = 0;
    while(val > 0){
        tmp[i++] = hex[val & 0xF];
        val >>= 4;
    }
    while(i > 0 && pos + 1 < max){dst[pos++] = tmp[--i];}
    if (max > 0) dst[pos] = '\0';
    return pos;
}

// Formats ModR/M r/m operand (supports register-direct and basic [reg] / [reg + disp8])
static size_t FormatRM(
    char *out, size_t max, size_t pos,
    const uint8_t *bytes, size_t *idx,
    uint8_t mod, uint8_t rm, bool is64
){
    const char **regs = is64 ? Reg64Names : Reg32Names;
    if(mod == 3){return AppendStr(out, max, pos, regs[rm]);}
    pos = AppendStr(out, max, pos, is64 ? "qword ptr [" : "dword ptr [");
    if(rm == 4 && *idx < 8){
        // Basic SIB fallback representation
        uint8_t sib = bytes[(*idx)++], base = sib & 0x07;
        pos = AppendStr(out, max, pos, Reg64Names[base]);
    }else{pos = AppendStr(out, max, pos, Reg64Names[rm]);}

    if(mod == 1 && *idx < 8){
        int8_t disp8 = (int8_t)bytes[(*idx)++];
        if(disp8 >= 0){
            pos = AppendStr(out, max, pos, " + ");
            pos = AppendHex64(out, max, pos, (uint8_t)disp8);
        }else{
            pos = AppendStr(out, max, pos, " - ");
            pos = AppendHex64(out, max, pos, (uint8_t)(-disp8));
        }
    }
    return AppendStr(out, max, pos, "]");
}

/**
 * @brief Decodes up to 8 bytes of x86_64 machine code into an Intel-syntax string.
 * @param bytes   Pointer to the 8-byte instruction buffer.
 * @param outStr  Output character buffer.
 * @param outSize Size of outStr buffer.
 * @return Number of instruction bytes consumed (0 if invalid/incomplete).
 */
size_t DecodeX64Instruction(const uint8_t bytes[8], char *outStr, size_t outSize){
    if(!bytes || !outStr || outSize == 0){return 0;}
    size_t idx = 0, pos = 0;
    outStr[0] = '\0';

    bool hasRex = false, rexW = false, rexR = false, rexX = false, rexB = false;
    if((bytes[idx] & 0xF0) == 0x40){
        uint8_t rex = bytes[idx++];
        hasRex = true;
		//	64-bit operand size
        rexW = (rex >> 3) & 1;
		//	ModR/M reg extension
        rexR = (rex >> 2) & 1;
		//	SIB index extension
        rexX = (rex >> 1) & 1;
		//	ModR/M r/m or opcode reg extension
        rexB = (rex >> 0) & 1;
        (void)rexX;
    }
    uint8_t opcode = bytes[idx++];

    switch(opcode){
        case 0x90: AppendStr(outStr, outSize, pos, "nop");   return idx;
        case 0xC3: AppendStr(outStr, outSize, pos, "ret");   return idx;
        case 0xF4: AppendStr(outStr, outSize, pos, "hlt");   return idx;
        case 0xFA: AppendStr(outStr, outSize, pos, "cli");   return idx;
        case 0xFB: AppendStr(outStr, outSize, pos, "sti");   return idx;
        case 0xCC: AppendStr(outStr, outSize, pos, "int3");  return idx;
        case 0xCF: AppendStr(outStr, outSize, pos, rexW ? "iretq" : "iretd"); return idx;
    }

    if(opcode >= 0x50 && opcode <= 0x5F){
        uint8_t reg = (opcode & 0x07) | (rexB ? 8 : 0);
        pos = AppendStr(outStr, outSize, pos, (opcode < 0x58) ? "push " : "pop ");
        AppendStr(outStr, outSize, pos, Reg64Names[reg]);
        return idx;
    }

    if(opcode >= 0xB8 && opcode <= 0xBF){
        uint8_t reg = (opcode & 0x07) | (rexB ? 8 : 0);
        pos = AppendStr(outStr, outSize, pos, "mov ");
        if(rexW){
            // 64-bit immediate requires 1 + 1 + 8 = 10 bytes; read available bytes safely
            uint64_t imm = 0;
            size_t avail = 8 - idx;
            for(size_t i = 0; i < avail; i++){imm |= ((uint64_t)bytes[idx++]) << (i * 8);}
            pos = AppendStr(outStr, outSize, pos, Reg64Names[reg]);
            pos = AppendStr(outStr, outSize, pos, ", ");
            AppendHex64(outStr, outSize, pos, imm);
        }else{
            uint32_t imm32 = 0;
            for(int i = 0; i < 4 && idx < 8; i++){imm32 |= ((uint32_t)bytes[idx++]) << (i * 8);}
            pos = AppendStr(outStr, outSize, pos, Reg32Names[reg]);
            pos = AppendStr(outStr, outSize, pos, ", ");
            AppendHex64(outStr, outSize, pos, imm32);
        }
        return idx;
    }
	
    const char *mnemonic = NULL;
    bool dirRegIsDest = false;
    switch(opcode){
        case 0x01:	{mnemonic = "add "; dirRegIsDest = false; break;}
        case 0x03:	{mnemonic = "add "; dirRegIsDest = true;  break;}
        case 0x29:	{mnemonic = "sub "; dirRegIsDest = false; break;}
        case 0x2B:	{mnemonic = "sub "; dirRegIsDest = true;  break;}
        case 0x31:	{mnemonic = "xor "; dirRegIsDest = false; break;}
        case 0x33:	{mnemonic = "xor "; dirRegIsDest = true;  break;}
        case 0x39:	{mnemonic = "cmp "; dirRegIsDest = false; break;}
        case 0x3B:	{mnemonic = "cmp "; dirRegIsDest = true;  break;}
        case 0x89:	{mnemonic = "mov "; dirRegIsDest = false; break;}
        case 0x8B:	{mnemonic = "mov "; dirRegIsDest = true;  break;}
        default:	{break;}
    }

    if(mnemonic && idx < 8){
        uint8_t modrm = bytes[idx++], 
				mod = (modrm >> 6) & 0x03, 
				reg = ((modrm >> 3) & 0x07) | (rexR ? 8 : 0), 
				rm  = (modrm & 0x07) | (rexB ? 8 : 0);
        const char **regs = rexW ? Reg64Names : Reg32Names;
        pos = AppendStr(outStr, outSize, pos, mnemonic);
        if(dirRegIsDest){
            pos = AppendStr(outStr, outSize, pos, regs[reg]);
            pos = AppendStr(outStr, outSize, pos, ", ");
            FormatRM(outStr, outSize, pos, bytes, &idx, mod, rm, rexW);
        }else{
            pos = FormatRM(outStr, outSize, pos, bytes, &idx, mod, rm, rexW);
            pos = AppendStr(outStr, outSize, pos, ", ");
            AppendStr(outStr, outSize, pos, regs[reg]);
        }
        return idx;
    }

    // Fallback for unmapped opcodes
    pos = AppendStr(outStr, outSize, pos, "db ");
    AppendHex64(outStr, outSize, pos, opcode);
}

static uint32_t ModRMSize(const uint8_t *p){
	const uint8_t mod = p[0] >> 6, rm = p[0] & 7;
	uint32_t n = 1;
	if(mod == 3){return n;}
	if(rm == 4){
		++n;	//	SIB
		if(mod == 0 && (p[1] & 7) == 5){n += 4;}	//	No base, disp32
	}else if(mod == 0 && rm == 5){n += 4;}			//	RIP-relative disp32
	if(mod == 1){n += 1;}else if(mod == 2){n += 4;}
	return n;
}

//	imm8 present for VEX/EVEX encoded instructions?
static uint32_t VexImm(uint8_t map, uint8_t op){
	if(map == 3){return 1;}
	if(map == 1 && ((op >= 0x70 && op <= 0x73) || op == 0xC2 || op == 0xC4 || op == 0xC5 || op == 0xC6)){return 1;}
	return 0;
}
//	Returns the length in bytes of the instruction at RIP, or 0 if it is invalid / undecodable in 64-bit mode.
uint32_t InstructionStep(uint64_t RIP){
	const uint8_t *const Start = (const uint8_t *)(uintptr_t)RIP;
	const uint8_t *p = Start;
	bool OpSize = false, AddrSize = false, RexW = false;

	//	Legacy prefixes
	for(;; ++p){
		switch(*p){
			case 0x66: OpSize = true;	continue;
			case 0x67: AddrSize = true;	continue;
			case 0xF0: case 0xF2: case 0xF3:
			case 0x26: case 0x2E: case 0x36: case 0x3E: case 0x64: case 0x65:	continue;
		}
		break;
	}
	//	REX
	if((*p & 0xF0) == 0x40){RexW = (*p & 0x08) != 0;	++p;}

	const uint8_t op = *p++;
	const uint32_t Iz = OpSize? 2: 4;	//	Immediate size for "Iz" operands (REX.W sign-extends imm32, same size)
	uint32_t Len = 0;

	if(op == 0x0F){
		const uint8_t op2 = *p++;
		if(op2 == 0x38){++p;		Len = ModRMSize(p);}								//	0F 38 xx /r
		else if(op2 == 0x3A){++p;	Len = ModRMSize(p) + 1;}						//	0F 3A xx /r ib
		else if(op2 == 0x0F){Len = ModRMSize(p) + 1;}								//	3DNow!: /r + suffix opcode
		else if((op2 >= 0x80 && op2 <= 0x8F)){Len = 4;}							//	Jcc rel32
		else if((op2 >= 0xC8 && op2 <= 0xCF) || (op2 >= 0x30 && op2 <= 0x37) ||
				op2 == 0x05 || op2 == 0x06 || op2 == 0x07 || op2 == 0x08 || op2 == 0x09 || op2 == 0x0B ||
				op2 == 0x0E || op2 == 0x77 || op2 == 0xA0 || op2 == 0xA1 || op2 == 0xA2 || op2 == 0xA8 ||
				op2 == 0xA9 || op2 == 0xAA){Len = 0;}								//	No operands (syscall, cpuid, bswap, ...)
		else{
			Len = ModRMSize(p);
			if((op2 >= 0x70 && op2 <= 0x73) || op2 == 0xA4 || op2 == 0xAC || op2 == 0xBA ||
				op2 == 0xC2 || op2 == 0xC4 || op2 == 0xC5 || op2 == 0xC6){Len += 1;}
		}
	}else if(op == 0xC5){			//	2-byte VEX
		const uint8_t vop = p[1];
		if(vop == 0x77){Len = 2;}	//	vzeroupper / vzeroall have no ModRM
		else{Len = 2 + ModRMSize(p + 2) + VexImm(1, vop);}
	}else if(op == 0xC4){			//	3-byte VEX
		const uint8_t map = p[0] & 0x1F, vop = p[2];
		Len = 3 + ModRMSize(p + 3) + VexImm(map, vop);
	}else if(op == 0x62){			//	EVEX
		const uint8_t map = p[0] & 0x07, vop = p[3];
		Len = 4 + ModRMSize(p + 4) + VexImm(map, vop);
	}else if(op == 0x8F && (p[0] & 0x1F) >= 8){	//	XOP (8F /0 is POP r/m, whose low 5 bits are < 8)
		const uint8_t map = p[0] & 0x1F;
		Len = 3 + ModRMSize(p + 3) + (map == 0x08? 1: (map == 0x0A? 4: 0));
	}else if(op < 0x40){
		switch(op & 7){
			case 0: case 1: case 2: case 3:	Len = ModRMSize(p);	break;
			case 4:	Len = 1;	break;
			case 5:	Len = Iz;	break;
			default:	return 0;	//	PUSH/POP seg, DAA etc. invalid in 64-bit mode (prefixes were consumed above)
		}
	}else if(op >= 0x50 && op <= 0x5F){Len = 0;}
	else if(op == 0x63){Len = ModRMSize(p);}
	else if(op == 0x68){Len = Iz;}
	else if(op == 0x69){Len = ModRMSize(p) + Iz;}
	else if(op == 0x6A){Len = 1;}
	else if(op == 0x6B){Len = ModRMSize(p) + 1;}
	else if(op >= 0x6C && op <= 0x6F){Len = 0;}
	else if(op >= 0x70 && op <= 0x7F){Len = 1;}
	else if(op == 0x80 || op == 0x83){Len = ModRMSize(p) + 1;}
	else if(op == 0x81){Len = ModRMSize(p) + Iz;}
	else if(op >= 0x84 && op <= 0x8F){Len = ModRMSize(p);}
	else if(op >= 0x90 && op <= 0x99){Len = 0;}
	else if(op >= 0x9B && op <= 0x9F){Len = 0;}
	else if(op >= 0xA0 && op <= 0xA3){Len = AddrSize? 4: 8;}	//	moffs
	else if(op >= 0xA4 && op <= 0xA7){Len = 0;}
	else if(op == 0xA8){Len = 1;}
	else if(op == 0xA9){Len = Iz;}
	else if(op >= 0xAA && op <= 0xAF){Len = 0;}
	else if(op >= 0xB0 && op <= 0xB7){Len = 1;}
	else if(op >= 0xB8 && op <= 0xBF){Len = RexW? 8: Iz;}
	else if(op == 0xC0 || op == 0xC1 || op == 0xC6){Len = ModRMSize(p) + 1;}
	else if(op == 0xC7){Len = ModRMSize(p) + Iz;}
	else if(op == 0xC2 || op == 0xCA){Len = 2;}
	else if(op == 0xC3 || op == 0xC9 || op == 0xCB || op == 0xCC || op == 0xCE || op == 0xCF){Len = 0;}
	else if(op == 0xC8){Len = 3;}
	else if(op == 0xCD){Len = 1;}
	else if(op >= 0xD0 && op <= 0xD3){Len = ModRMSize(p);}
	else if(op == 0xD7){Len = 0;}
	else if(op >= 0xD8 && op <= 0xDF){Len = ModRMSize(p);}	//	x87
	else if(op >= 0xE0 && op <= 0xE7){Len = 1;}
	else if(op == 0xE8 || op == 0xE9){Len = 4;}
	else if(op == 0xEB){Len = 1;}
	else if(op >= 0xEC && op <= 0xEF){Len = 0;}
	else if(op == 0xF1 || op == 0xF4 || op == 0xF5 || (op >= 0xF8 && op <= 0xFD)){Len = 0;}
	else if(op == 0xF6 || op == 0xF7){
		const uint8_t reg = (p[0] >> 3) & 7;
		Len = ModRMSize(p) + ((reg < 2)? (op == 0xF6? 1: Iz): 0);	//	TEST has an immediate
	}else if(op == 0xFE || op == 0xFF){Len = ModRMSize(p);}
	else if(op == 0x8F){Len = ModRMSize(p);}
	else{return 0;}	//	60,61,82,9A,D4,D5,D6,EA: invalid in 64-bit mode

	const uint32_t Total = (uint32_t)(p - Start) + Len;
	return (Total > 15)? 0: Total;
}

bool _1GPageSupport(void){
    uint32_t eax, ebx, ecx, edx;

    // First confirm the extended leaf exists
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000000), "c"(0));
    if(eax < 0x80000001){return false;}

    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000001), "c"(0));
    return (edx >> 26) & 1;
}

uint32_t __noinline GetMaxPhysicalAddressBits(void){
	uint32_t eax, ebx, ecx, edx;
	// CPUID leaf 0x80000008 returns physical/virtual address size limits
	// __cpuid(0x80000008, eax, ebx, ecx, edx);
	__asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000008), "c"(0));
	return eax & UINT8_MAX; // Bits 0-7 contain MAXPHYADDR (M)
}

__noinline bool IsCanonical(uint64_t addr){
    uint64_t top = addr >> GetMaxPhysicalAddressBits();
    return (top == 0 || top == (BitMaskH(GetMaxPhysicalAddressBits()) >> GetMaxPhysicalAddressBits()));
}