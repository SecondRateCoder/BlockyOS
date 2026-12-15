#include "HPET.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPIC.h"
#include "kernel/libcrt/hardware/IDT/APIC/IOAPIC.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"

ISRCallbackDefinition(HPETTimerDispatch);

typedef struct{
	HPETTimerCallback	Callback;
	void				*Context;
	uint64_t			PeriodTicks;
	uint8_t				Vector, IOAPIC, Pin;
	bool				Bound;		//	Vector + route have been allocated
	bool				Active, Periodic;
}HPETTimerState_t;

static __linkersection(.bss) volatile uint8_t *HPETBase;
static __linkersection(.bss) uint64_t HPETPeriodFS, HPETHz, HPETMask, HPETEpoch, HPETLast, HPETHigh;
static __linkersection(.bss) uint8_t HPETTimerTotal;
static __linkersection(.bss) bool HPETCounter64;
static __linkersection(.bss) HPETTimerState_t HPETState[HPETMaxTimers];

static inline uint64_t HPETRead(uint32_t Reg){return *(volatile uint64_t *)(HPETBase + Reg);}
static inline void HPETWrite(uint32_t Reg, uint64_t Value){*(volatile uint64_t *)(HPETBase + Reg) = Value;}

bool HPETIsPresent(void){return HPETBase != NULL;}
uint64_t HPETCounterMask(void){return HPETMask;}
uint64_t HPETFrequencyHz(void){return HPETHz;}
uint8_t HPETTimerCount(void){return HPETTimerTotal;}

uint64_t HPETReadCounter(void){
	if(!HPETBase){return 0;}
	//	Some chipsets mishandle 64-bit reads of a 32-bit counter, so use the native width.
	if(HPETCounter64){return HPETRead(HPETR_MainCounter);}
	return (uint64_t)*(volatile uint32_t *)(HPETBase + HPETR_MainCounter);
}

//	Split into seconds + remainder so nothing overflows 64 bits (Hz <= 1e9 by the sanity check on the period).
uint64_t HPETNSToCounter(uint64_t Nanoseconds){
	const uint64_t S = Nanoseconds / 1000000000ULL, R = Nanoseconds % 1000000000ULL;
	return (S * HPETHz) + ((R * HPETHz) / 1000000000ULL);
}
uint64_t HPETCounterToNS(uint64_t Ticks){
	if(!HPETHz){return 0;}
	const uint64_t S = Ticks / HPETHz, R = Ticks % HPETHz;
	return (S * 1000000000ULL) + ((R * 1000000000ULL) / HPETHz);
}

uint64_t HPETNow(void){
	if(!HPETBase){return 0;}
	uint64_t Now = HPETReadCounter();
	if(!HPETCounter64){
		//	Extend a 32-bit counter. Valid as long as this is called at least once per wrap.
		if(Now < HPETLast){HPETHigh += (1ULL << 32);}
		HPETLast = Now;
		Now += HPETHigh;
	}
	return HPETCounterToNS(Now - HPETEpoch);
}

void HPETDelayNS(uint64_t Nanoseconds){
	if(!HPETBase){return;}
	uint64_t Ticks = HPETNSToCounter(Nanoseconds);
	const uint64_t Chunk = HPETMask >> 1;	//	Keeps every wait well inside one counter wrap
	while(Ticks){
		const uint64_t Wait = (Ticks > Chunk)? Chunk: Ticks, Start = HPETReadCounter();
		while(((HPETReadCounter() - Start) & HPETMask) < Wait){__ihalt();}
		Ticks -= Wait;
	}
}
void __noinline HPETDelayMS(uint32_t Milliseconds){HPETDelayNS((uint64_t)Milliseconds * 1000000ULL);}
void __noinline HPETDelayS(uint32_t Seconds){HPETDelayMS((uint64_t)Seconds * 1000ULL);}

bool InitialiseHPET(void *acpibase){
	if(HPETBase){return true;}
	HPETTable_t *T = SearchACPITable("HPET", acpibase);
	if(!T){return false;}
	if(T->Header.Length < sizeof(*T)){_DebugPrintf("\nHPET: table too short (%z)", (uint64_t)T->Header.Length);	return false;}
	if(T->Address.AddressSpaceID || !T->Address.Address){_DebugPrintf("\nHPET: unsupported address space %z", (uint64_t)T->Address.AddressSpaceID);	return false;}
	GatedExecution(Mtx, {
		const uint64_t Physical = T->Address.Address, Offset = Physical & 0xFFFULL;
		//	The register block is up to 0x500 bytes. Map two pages if it straddles a page boundary.
		void *Page = AllocNonMapped((void *)(Physical & ~0xFFFULL), ((Offset + 0x500) > 0x1000)? 2: 1, 
			ReadWritable | SupervisorMode | PageLevelWriteThroughEnable, 0x00);	//	TODO: also set cache-disable; this is MMIO.
		if(!Page || (Page == InvalidPointer)){_DebugPrintf("\nHPET: failed to map 0x%0z", Physical);	GatedReturn(Mtx, false);}
		volatile uint8_t *Base = (volatile uint8_t *)Page + Offset;
	
		const uint64_t Caps = *(volatile uint64_t *)(Base + HPETR_GeneralCapabilities), Period = Caps >> HPETCAP_PeriodShift;
		if(!Period || (Period > HPETMaxClockPeriodFS) || (Period < HPETMinClockPeriodFS)){
			_DebugPrintf("\nHPET: implausible clock period %z fs (caps 0x%0z)", Period, Caps);	GatedReturn(Mtx, false);
		}
	
		HPETBase = Base;
		HPETPeriodFS = Period;
		HPETHz = 1000000000000000ULL / Period;
		HPETCounter64 = (Caps & HPETCAP_Counter64) != 0;
		HPETMask = HPETCounter64? InvalidPointer64: UINT32_MAX;
		HPETTimerTotal = (uint8_t)(((Caps >> HPETCAP_NumTimersShift) & HPETCAP_NumTimersMask) + 1);
	
		//	Halt the counter, and make sure Legacy Replacement is off so the PIT keeps IRQ0 (firmware may have enabled it).
		HPETWrite(HPETR_GeneralConfiguration, HPETRead(HPETR_GeneralConfiguration) & ~(HPETCFG_Enable | HPETCFG_LegacyReplacement));
		for(uint8_t cc = 0; cc < HPETTimerTotal; ++cc){
			const uint64_t Cfg = HPETRead(HPETTimerConfig(cc));
			HPETWrite(HPETTimerConfig(cc), Cfg & ~(HPETT_IntEnable | HPETT_Periodic | HPETT_ValueSet | HPETT_FSBEnable | HPETT_IntTypeLevel));
			HPETWrite(HPETTimerComparator(cc), InvalidPointer64);
		}
		HPETWrite(HPETR_GeneralInterruptStatus, InvalidPointer64);
		//	The counter may only be written while halted.
		if(HPETCounter64){HPETWrite(HPETR_MainCounter, 0);}else{*(volatile uint32_t *)(HPETBase + HPETR_MainCounter) = 0;}
		HPETWrite(HPETR_GeneralConfiguration, HPETRead(HPETR_GeneralConfiguration) | HPETCFG_Enable);
	
		HPETEpoch = HPETReadCounter();
		HPETLast = HPETEpoch;
		HPETHigh = 0;
		_DebugPrintf("\nHPET: base 0x%0z period %z fs (%z Hz), timers %z, 64-bit counter %z, legacy cap %z", Physical, Period, HPETHz, 
			(uint64_t)HPETTimerTotal, (uint64_t)HPETCounter64, (uint64_t)((Caps & HPETCAP_LegacyReplacement) != 0));
	});
	return true;
}

//	Picks a free IOAPIC pin from the comparator's route capability mask. 
//	"Free" = currently masked in the IOAPIC and not already claimed by another HPET comparator. Prefers high pins (less likely to be ISA).
static bool HPETFindPin(uint8_t IOAPIC, uint32_t RouteCap, uint8_t *Pin){
	for(int cc = 31; cc >= 0; --cc){
		if(!(RouteCap & (1U << cc))){continue;}
		bool Claimed = false;
		for(uint8_t t = 0; t < HPETTimerTotal; ++t){if(HPETState[t].Bound && (HPETState[t].IOAPIC == IOAPIC) && (HPETState[t].Pin == cc)){Claimed = true;	break;}}
		if(Claimed){continue;}
		//	Pins past the IOAPIC's maximum read back as all-zero (not masked), so they are skipped here too.
		IOAPICInterrupt_r R = ReadIoApicInterruptRegister(NULL, IOAPIC, (uint32_t)cc);
		if(R.Register.InterruptDisable){*Pin = (uint8_t)cc;	return true;}
	}
	return false;
}

bool HPETStartTimer(uint8_t IOAPIC, uint8_t LocalAPIC, uint8_t Privilege, 
	uint8_t Timer, uint64_t Nanoseconds, bool Periodic, HPETTimerCallback *Callback, void *Context
){
	GatedExecution(Mtx, {
		if(!HPETBase || (Timer >= HPETTimerTotal) || !Callback || !Nanoseconds){GatedReturn(Mtx, false);}
		HPETTimerState_t *S = &HPETState[Timer];
		if(S->Active){HPETStopTimer(Timer);}
	
		const uint32_t CfgReg = HPETTimerConfig(Timer), CmpReg = HPETTimerComparator(Timer);
		uint64_t Cfg = HPETRead(CfgReg);
		if(Periodic && !(Cfg & HPETT_PeriodicCap)){_DebugPrintf("\nHPET: timer %z cannot be periodic", (uint64_t)Timer);	GatedReturn(Mtx, false);}
	
		uint64_t Ticks = HPETNSToCounter((Nanoseconds < HPETMinimumNanoseconds)? HPETMinimumNanoseconds: Nanoseconds);
		if(Ticks < HPETMinimumTicks){Ticks = HPETMinimumTicks;}
		if(Ticks > HPETMask){_DebugPrintf("\nHPET: duration exceeds counter range");	GatedReturn(Mtx, false);}
	
		//	First use: allocate a vector + IST, install the handler, and route the comparator.
		if(!S->Bound){
			uint8_t IST = 0, Vector = 0;
			uint16_t Segment = 0;
			if(!AllocateIST(&IST, &Segment, &Privilege) || !AllocateInterruptVector(&Vector)){_DebugPrintf("\nHPET: no IST/vector available");	GatedReturn(Mtx, false);}
			uint8_t Pin = 0;
	#if HPETUseFSB
			const bool FSB = (Cfg & HPETT_FSBCap) != 0;
			if(!FSB)
	#else
			const bool FSB = false;
	#endif
			{if(!HPETFindPin(IOAPIC, (uint32_t)(Cfg >> HPETT_RouteCapShift), &Pin)){
				_DebugPrintf("\nHPET: no free IOAPIC pin for timer %z", (uint64_t)Timer);	GatedReturn(Mtx, false);}}
			//	Handler first, then route, then enable (the opposite order of InitialisePIT, which can take an interrupt with no handler).
			if(!ISRSetCallback(Vector, IST, NULL, GDTCodeSegment, Privilege, false, (ISRCallback *)&HPETTimerDispatchISR)){GatedReturn(Mtx, false);}
			S->Vector = Vector;
			S->IOAPIC = IOAPIC;
			S->Pin = Pin;
			S->Bound = true;
			if(!FSB){
				//	Program the whole entry ourselves rather than via IoApicSetRedirection (which writes the Remote-IRR field instead of Vector).
				IOAPICInterrupt_r R = ReadIoApicInterruptRegister(NULL, IOAPIC, Pin);
				R.Register.Vector = Vector;
				R.Register.DeliveryMode = 0;	//	Fixed
				R.Register.DestinationMode = PhysicalDestination;
				R.Register.DestinationAPICID = LocalAPIC;
				R.Register.TriggerMode = EdgeTriggerMode;
				R.Register.PinPolarity = ActiveHigh;
				R.Register.InterruptDisable = false;
				if(!WriteIoApicInterruptRegister(NULL, IOAPIC, Pin, R)){S->Bound = false;	GatedReturn(Mtx, false);}
			}
			Cfg &= ~(HPETT_RouteMask | HPETT_FSBEnable);
			if(FSB){
				//	MSI-style: the comparator writes `Vector` to the LAPIC's address. Address in the high dword, data in the low dword.
				HPETWrite(HPETTimerFSBRoute(Timer), ((uint64_t)((uint64_t)MapPhysical(GetCPULAPICBase(NULL, NULL)) | ((uint32_t)LocalAPIC << 12)) << 32) | Vector);
				Cfg |= HPETT_FSBEnable;
			}else{Cfg |= ((uint64_t)Pin << HPETT_RouteShift) & HPETT_RouteMask;}
		}
	
		S->Callback = (HPETTimerCallback)Callback;
		S->Context = Context;
		S->Periodic = Periodic;
		S->PeriodTicks = Ticks;
	
		Cfg &= ~(HPETT_IntTypeLevel | HPETT_IntEnable | HPETT_Periodic | HPETT_ValueSet | HPETT_Force32);
		if(!HPETCounter64){Cfg |= HPETT_Force32;}
		if(Periodic){Cfg |= HPETT_Periodic | HPETT_ValueSet;}
		HPETWrite(CfgReg, Cfg);	//	Interrupt still disabled
	
		const uint64_t Now = HPETReadCounter();
		HPETWrite(CmpReg, (Now + Ticks) & HPETMask);	//	First expiry (absolute)
		if(Periodic){
			//	With VAL_SET the second write loads the period accumulator. Hardware wants a short gap between the two (Linux waits 1us).
			HPETDelayNS(1000);
			HPETWrite(CmpReg, Ticks);
		}
		S->Active = true;
		HPETWrite(CfgReg, HPETRead(CfgReg) | HPETT_IntEnable);
	});
	return true;
}

void HPETStopTimer(uint8_t Timer){
	if(!HPETBase || (Timer >= HPETTimerTotal)){return;}
	HPETWrite(HPETTimerConfig(Timer), HPETRead(HPETTimerConfig(Timer)) & ~(HPETT_IntEnable | HPETT_Periodic | HPETT_ValueSet));
	HPETWrite(HPETR_GeneralInterruptStatus, 1ULL << Timer);
	HPETState[Timer].Active = false;
}

//	Shared by every HPET comparator; the vector in the frame says which one fired.
ISRCallbackDefinition(HPETTimerDispatch){
	// _DebugPrintf("\nHPET ISR");
	// PrintIFrame(*Frame);
	const uint8_t Vector = (uint8_t)Frame->VectorNumber;
	for(uint8_t cc = 0; cc < HPETTimerTotal; ++cc){
		HPETTimerState_t *S = &HPETState[cc];
		if(!S->Bound || (S->Vector != Vector)){continue;}
		const bool Fire = S->Active;
		HPETTimerCallback CB = S->Callback;
		void *Ctx = S->Context;
		if(!S->Periodic){
			S->Active = false;
			HPETWrite(HPETTimerConfig(cc), HPETRead(HPETTimerConfig(cc)) & ~HPETT_IntEnable);
		}
		HPETWrite(HPETR_GeneralInterruptStatus, 1ULL << cc);	//	Only matters for level-triggered, harmless for edge
		if(Fire && CB){/*_DebugPrintf("\nHPET: 0x%0z", CB);*/	CB(cc, Ctx, Frame);}
		break;
	}
	ISRCallbackReturn;
}
