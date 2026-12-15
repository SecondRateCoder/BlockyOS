#pragma once

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "APIC/LAPIC.h"
#include "ISRCallback.h"
#include "IDT.h"

typedef struct InterruptStackFrame_t{
	uint8_t		SSE[512];
	uint64_t	CR3, CR2, R15, R14, R13, R12, R11, R10, R9, R8;
	uint64_t	RDI, RSI, RBP, RDX, RCX, RBX, RAX;
	
	uint64_t	VectorNumber;
	uint64_t	ErrorCode;
	
	uint64_t	RIP;
	uint64_t	CS;
	uint64_t	RFLAGS;
	uint64_t	RSP;
	uint64_t	SS;
	uint64_t 	_IST, 
				_Segment;
	//	For some reason Bochs is pushing this down by two writes, so we account with Reserved Bytes
	// uint64_t	Rsv[2];
	void  		*StackHeader;
	// struct InterruptStackFrame_t	Faults[];
}__packed InterruptStackFrame_t;

typedef void *__sysvabi(*ISRCallback)(InterruptStackFrame_t *Frame);
typedef ISRCallback ISRCallbackTable[IDTLength];
extern volatile ISRCallbackTable __align(64) InterruptCallbacks;
LibAPI extern void common_isr_stub(void);


LibAPI void InitialiseInterruptCallbacks();
LibAPI __noinline void LapicEOI(void);
#define ISRCallbackReturn		LapicEOI();		return NULL
#define ISRCallbackTrapReturn					return NULL
#define ISRCallbackDefinition(NAME)	void *__sysvabi NAME##ISR(InterruptStackFrame_t *Frame)

LibAPI void *ISRGetStackHeader(uint32_t Vector);
LibAPI bool __noinline MarkInterruptVectorAllocated(uint8_t Vector);
LibAPI bool __noinline __used AllocateInterruptVector(uint8_t *Vector);
LibAPI bool QueryVectorByCallback(uint8_t *Vector, ISRCallback *CB);
LibAPI bool ISRUSetCallback(uint32_t Vector);
LibAPI bool AllocateIST(uint8_t *IST, uint16_t *Segment, uint8_t *Priv);
LibAPI ISRCallback *ISRSetCallback(uint8_t Vector, uint8_t IST, void *StackHeader, 
	uint16_t Segment, uint8_t Priv, bool TrapGate, ISRCallback *New);
LibAPI void __noinline PrintIFrame(InterruptStackFrame_t SF);