bits 64
default rel

section .text
;	https://wiki.osdev.org/Random_Number_Generator
extern mt_rng, mt_seed

global GetTrueRandom64
GetTrueRandom64:
	;   set EAX to request function 7
	mov eax, 7
	;   set ECX to request subfunction 0
	mov ecx, 0
	cpuid
	;   the result we want is in EBX
	shr ebx, 18
	;   test for the flag of interest
	and ebx, 1
mov ecx, 100   ; number of retries
.retry:
	rdseed eax
	jc .done      ; carry flag is set on success
	loop .retry
.fail:
	;	We'll let that function return itself.
	lea rax, HasSeeded
	mov rax, [rax]
	test rax, rax
	jz .call
	mov rcx, (0x6B116A61 ^ 0x72A7230D ^ 0x7744C934)
	call mt_seed
.call:
	jmp mt_rng
.done:
	ret

section .data
HasSeeded:	dq 0