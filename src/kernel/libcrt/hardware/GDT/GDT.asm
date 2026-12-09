bits 64
default rel

section .text

global _LoadGDTR
;	bool _LoadGDTR(const void *gdtr_ptr [rdi], const uint16_t LTR[rsi], const uint16_t LDTR[rdx], const uint16_t CS[rcx], const uint16_t DS[r8])
_LoadGDTR:
    lgdt [rdi]
	xor rax, rax

	call _ReadLTR
	cmp ax, si
	je .noLTR
	mov ax, si
	ltr ax
.noLTR:
    ;	Reload data segment registers with kernel data selector (0x10)
    mov ax, cx
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

	push qword rdx
	lea rax, [rel .Reload]
	push rax
	retfq
.Reload:
    mov rax, 1
    ret

global _ReadGDTR
_ReadGDTR:
    sgdt [rdi]
    mov rax, 1
    ret

global _LoadLDTR
_LoadLDTR:
    lldt [rdi]             ; Load selector from register DI (do not dereference [rdi])
    mov rax, 1
    ret
global _ReadLDTR
_ReadLDTR:
    sldt [rdi]             ; Load selector from register DI (do not dereference [rdi])
    ret

global _ReadLTR
_ReadLTR:
    str ax             ; Store LDT selector into AX
    ret
global _LoadLTR
_LoadLTR:
    ltr di             ; Store LDT selector into AX
	mov rax, 1
    ret