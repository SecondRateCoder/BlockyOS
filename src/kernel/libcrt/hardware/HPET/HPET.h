#pragma once

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "kernel/libcrt/ACPI/ACPI.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"

//*	High Precision Event Timer (IA-PC HPET Specification 1.0a)
//*		https://wiki.osdev.org/HPET
//*
//*	The HPET is described by the ACPI "HPET" table, which gives the physical base of a 1KiB register block.
//*	A free-running main counter ticks at >= 10MHz (period given in femtoseconds), and up to 32 comparators
//*	can raise interrupts, either through an IOAPIC pin (Tn_INT_ROUTE_CAP says which) or via FSB/MSI delivery.

//	Set to 1 to prefer FSB(MSI) delivery when a comparator supports it (bypasses the IOAPIC entirely).
#ifndef HPETUseFSB
#define HPETUseFSB					0
#endif

#define HPETMaxTimers				32
#define HPETMaxClockPeriodFS		100000000ULL	//	Spec: period must be <= 100ns
#define HPETMinClockPeriodFS		1000000ULL		//	Sanity: reject > 1GHz (keeps the 64-bit maths below from overflowing)
#define HPETMinimumTicks			128ULL			//	Anything shorter risks the counter passing the comparator before it is armed
#define HPETMinimumNanoseconds		20000ULL

//	General Registers (Byte Offsets from the HPET Base)
enumdef(uint32_t, HPETRegisters_e){
	HPETR_GeneralCapabilities		= 0x000, 
	HPETR_GeneralConfiguration		= 0x010, 
	HPETR_GeneralInterruptStatus	= 0x020, 
	HPETR_MainCounter				= 0x0F0
};
#define HPETTimerConfig(N)			(0x100u + (0x20u * (uint32_t)(N)))
#define HPETTimerComparator(N)		(0x108u + (0x20u * (uint32_t)(N)))
#define HPETTimerFSBRoute(N)		(0x110u + (0x20u * (uint32_t)(N)))

//	General Capabilities and ID Register
#define HPETCAP_NumTimersShift		8
#define HPETCAP_NumTimersMask		0x1FULL
#define HPETCAP_Counter64			(1ULL << 13)
#define HPETCAP_LegacyReplacement	(1ULL << 15)
#define HPETCAP_PeriodShift			32		//	Upper 32 bits: COUNTER_CLK_PERIOD in femtoseconds

//	General Configuration Register
#define HPETCFG_Enable				(1ULL << 0)
#define HPETCFG_LegacyReplacement	(1ULL << 1)

//	Timer N Configuration and Capability Register
#define HPETT_IntTypeLevel			(1ULL << 1)		//	0 = Edge, 1 = Level
#define HPETT_IntEnable				(1ULL << 2)
#define HPETT_Periodic				(1ULL << 3)
#define HPETT_PeriodicCap			(1ULL << 4)		//	RO
#define HPETT_Size64Cap				(1ULL << 5)		//	RO
#define HPETT_ValueSet				(1ULL << 6)		//	Auto-clears after the next comparator write
#define HPETT_Force32				(1ULL << 8)
#define HPETT_RouteShift			9
#define HPETT_RouteMask				(0x1FULL << HPETT_RouteShift)
#define HPETT_FSBEnable				(1ULL << 14)
#define HPETT_FSBCap				(1ULL << 15)	//	RO
#define HPETT_RouteCapShift			32				//	Upper 32 bits: bitmask of usable IOAPIC pins

typedef struct{
	uint8_t			AddressSpaceID;		//	0 = System Memory
	uint8_t			RegisterBitWidth;
	uint8_t			RegisterBitOffset;
	uint8_t			AccessSize;
	uint64_t		Address;
}__packed HPETGenericAddress_t;

typedef struct{
	ACPIStdHeader_t			Header;
	uint32_t				EventTimerBlockID;
	HPETGenericAddress_t	Address;
	uint8_t					HPETNumber;
	uint16_t				MinimumClockTick;
	uint8_t					PageProtection;
}__packed HPETTable_t;

//	Called from the interrupt handler when a comparator fires.
//	Keep it short; the EOI is sent after it returns.
typedef void (*HPETTimerCallback)(uint8_t Timer, void *Context, InterruptStackFrame_t *Frame);
#define HPETTimerCallbackDefinition(NAME)	void NAME##HPET(uint8_t Timer, void *Context, InterruptStackFrame_t *Frame)

//	Locates the HPET through ACPI, maps it, disables Legacy Replacement (so the PIT keeps IRQ0), 
//	zeroes and starts the main counter. Safe to call more than once. Returns false if there is no usable HPET.
LibAPI bool InitialiseHPET(void *acpibase);
LibAPI bool HPETIsPresent(void);

//	Counter Access and Time Conversion. 
//	HPETReadCounter returns the raw counter (32-bit counters wrap, so only compare deltas masked with HPETCounterMask()).
LibAPI uint64_t HPETReadCounter(void);
LibAPI uint64_t HPETCounterMask(void);
LibAPI uint64_t HPETFrequencyHz(void);
LibAPI uint8_t HPETTimerCount(void);
LibAPI uint64_t HPETCounterToNS(uint64_t Ticks);
LibAPI uint64_t HPETNSToCounter(uint64_t Nanoseconds);
//	Monotonic nanoseconds since InitialiseHPET. Must be called at least once per counter wrap on 32-bit counters (~5 minutes at 14.3MHz).
LibAPI uint64_t HPETNow(void);

//	Polled busy-wait. Does not need interrupts, so it is usable for calibrating the LAPIC timer.
LibAPI void HPETDelayNS(uint64_t Nanoseconds);
LibAPI void HPETDelayMS(uint32_t Milliseconds);
LibAPI void __noinline HPETDelayS(uint32_t Seconds);

//	Arms comparator `Timer`. 
//	The first call for a timer allocates an IST + vector and routes it (IOAPIC pin chosen from Tn_INT_ROUTE_CAP, or FSB); later calls reuse them.
//	Nanoseconds is clamped up to HPETMinimumNanoseconds. Periodic needs Tn_PER_INT_CAP (timer 0 on every real HPET).
LibAPI bool HPETStartTimer(uint8_t IOAPIC, uint8_t LocalAPIC, uint8_t Privilege, 
	uint8_t Timer, uint64_t Nanoseconds, bool Periodic, HPETTimerCallback *Callback, void *Context);
LibAPI void HPETStopTimer(uint8_t Timer);
