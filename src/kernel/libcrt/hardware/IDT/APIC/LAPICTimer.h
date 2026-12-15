#pragma once

#include "LAPIC.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/mutex.h"
#include "kernel/libcrt/hardware/PIT/PIT.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"

struct LocalAPICTimerEvent_t;


//	@param timercount	This is the current APIC Timer.
//	@param persistent	This is data passed on Initialisation.
//	@param call			This is data passed by the previous call's return.
#define LocalAPICTimerCallbackDefinition(NAME)		\
	uint32_t __sysvabi NAME(uint32_t Ctr, void *Ctx, InterruptStackFrame_t *Frame)
typedef uint32_t __sysvabi(*LocalAPICTimerCallback)(uint32_t Ctr, void *Ctx, InterruptStackFrame_t *Frame);
typedef struct LocalAPICTimerEvent_t{
	void						*context;
	//	A callback can return false, to instantly delete itself.
	LocalAPICTimerCallback		Callback;
	//	The HPET is very Precise, 
	//		this allows a Callback to register with LAPIC but still be called through HPET.
	//	Tells LAPIC Callback to skip this Entry.
	bool						PreferHPET, InfLifetime;
	//	In calls per second. 
	//		By the Int32 Limit, is capped to 1 Call every ~2Ns.
	uint32_t					InitialFrequency, _Frequency, 
	//	Number of calls till we should start processing this Callback.
								Countdown, 
	//	Number of calls once we start processing this Callback before we delete it
								InitialLifetime, _Lifetime;
	//	Write a Value to this Ptr in order to signal the Event Decay.
	CommonMutex_t					*Signal;
	struct LocalAPICTimerEvent_t*Next;
}__packed LocalAPICTimerEvent_t;

LibAPI void PrintLAPICTimerEvents();
LibAPI uint32_t __noinline GetTimerVector(bool w, uint32_t vector);
LibAPI bool AddTimerEvent(uint32_t Countdown, uint32_t Lifetime, 
	uint32_t Frequency, bool _HPET, void *Context, CommonMutex_t *Sig, LocalAPICTimerCallback Callback);
LibAPI ISRCallbackDefinition(APICTimerEventHandler);
LibAPI bool InitialiseAndCalibrateAPICTimer(uint8_t Priviledge, uint32_t Hertz);