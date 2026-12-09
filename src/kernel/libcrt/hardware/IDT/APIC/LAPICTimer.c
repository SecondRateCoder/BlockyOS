#include "LAPICTimer.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

uint32_t __noinline GetTimerVector(bool w, uint32_t vector){
	static uint32_t v = 0;
	if(w){v = vector;}
	return v;
}

bool AddTimerEvent(uint32_t Countdown, uint32_t Lifetime, 
	uint32_t Frequency, bool _HPET, void *Context, CommonMutex_t *Sig, LocalAPICTimerCallback Callback){
	_DebugPrintf("\nAdding Timer Event 0x%0z", (uint64_t)(uintptr_t)Callback);
	if(!Callback || !Frequency || !Lifetime){_DebugPrintf("\nAddTimerEvent: invalid callback or zero Tick");	return false;}
	GatedExecution(Mtx, {
		//	Vector 0 means the timer hasn't been initialised (it would otherwise resolve to the Divide Error gate).
		const uint8_t Vector = (uint8_t)GetTimerVector(false, 0);
		LocalAPICTimerEvent_t *Head = Vector? ISRGetStackHeader(Vector): NULL;
		if(!Head){_DebugPrintf("\nFailed to get TimerTable Stack Header (vector %z)", (uint64_t)Vector);
			GatedReturn(Mtx, false);}else{_DebugPrintf("\nLAPICT Stack Hdr: 0x%0z", Head);}
		//	Allocate before disabling interrupts, so the critical section stays short and never enters the allocator.
		LocalAPICTimerEvent_t *Fresh = (LocalAPICTimerEvent_t *)mcalloc(1, sizeof(LocalAPICTimerEvent_t));
		if(!Fresh){GatedReturn(Mtx, false);}
	
		LocalAPICTimerEvent_t *Tail = Head;
		while(Tail->Next){Tail = Tail->Next;}
		Tail->Next = Fresh;
		LocalAPICTimerEvent_t *Node = Fresh;
		Node->Callback = Callback;
		Node->context = Context;
		Node->Countdown = Countdown;
		Node->InitialFrequency = Frequency;
		Node->_Frequency = Frequency;
		Node->InfLifetime = (Lifetime == UINT32_MAX);
		Node->InitialLifetime = Lifetime;
		Node->_Lifetime = Lifetime;
		Node->PreferHPET = _HPET;
		Node->Signal = Sig;
		Node->Next = NULL;
		_DebugPrintf("\nAdded Timer Event 0x%0z:\t{CB: 0x%0z, Ctx: 0x%0z, Ctd: %z, InfL: %z, IFq: %z, IL: %z, Nxt: %z, HPET? : %z, Sig: 0x%0z(%z), Fq: %z, L: %z}", Node, 
			(uint64_t)Node->Callback, (uint64_t)Node->context, (uint64_t)Node->Countdown, (uint64_t)Node->InfLifetime, (uint64_t)Node->InitialFrequency, (uint64_t)Node->InitialLifetime, 
			(uint64_t)Node->Next, (uint64_t)Node->PreferHPET, (uint64_t)Node->Signal, (uint64_t)(Node->Signal?*Node->Signal:0), (uint64_t)Node->_Frequency, (uint64_t)Node->_Lifetime);
	});
	return true;
}

void PrintLAPICTimerEvents(){
	GatedExecution(Mtx, {
		const uint8_t Vector = (uint8_t)GetTimerVector(false, 0);
		LocalAPICTimerEvent_t *Node = Vector? ISRGetStackHeader(Vector): NULL;
		if(!Node){_DebugPrintf("\nNo Timer ISR");}
		while(Node){
			_DebugPrintf("\nTimer Event 0x%0z:\t{CB: 0x%0z, Ctx: 0x%0z, Ctd: %z, InfL: %z, IFq: %z, IL: %z, Nxt: 0x%0z, HPET? : %z, Sig: 0x%0z(%z), Fq: %z, L: %z}", Node, 
				(uint64_t)Node->Callback, (uint64_t)Node->context, (uint64_t)Node->Countdown, (uint64_t)Node->InfLifetime, (uint64_t)Node->InitialFrequency, (uint64_t)Node->InitialLifetime, 
				(uint64_t)Node->Next, (uint64_t)Node->PreferHPET, (uint64_t)Node->Signal, (uint64_t)(Node->Signal?*Node->Signal:0), (uint64_t)Node->_Frequency, (uint64_t)Node->_Lifetime);
			Node = Node->Next;
		}
	});
}

static __linkersection(.bss) volatile uint32_t APICTimerTicks;
ISRCallbackDefinition(APICTimerEventHandler){
	++APICTimerTicks;
	LocalAPICTimerEvent_t *Head = (LocalAPICTimerEvent_t *)Frame->StackHeader, 
						*Previous = NULL, *E = Head;
	while(E){
		LocalAPICTimerEvent_t *Next = E->Next;
		if(!E->Callback){Previous = E; E = Next; continue;}
		if(E->Countdown){E->Countdown--; Previous = E; E = Next; continue;}
		if(E->_Frequency){E->_Frequency--; Previous = E; E = Next; continue;}
		E->_Frequency = E->InitialFrequency;
		bool Remove = false;
		if(!E->PreferHPET){
			if(E->InfLifetime){if(!E->_Lifetime){E->_Lifetime = E->InitialLifetime;}
			}else if(E->_Lifetime){E->_Lifetime--;	if(!E->_Lifetime){Remove = true;}}
			if(!Remove){//	_DebugPrintf("\nCB: 0x%0z", E->Callback);
				uint32_t Lifetime = E->Callback(E->InitialLifetime - E->_Lifetime, E->context);
				if(!Lifetime){Remove = true;}else{E->InitialLifetime = Lifetime;}
			}
		}
		if(Remove){
			if(E->Signal){UnlockMutex(*E->Signal);}
			if(E == Head){
				if(Next){
					LocalAPICTimerEvent_t Saved = *Next;
					*E = Saved;
					mfree(Next);
					E = Head;
					continue;
				}
				memset(E, 0, sizeof(*E));
				break;
			}
			if(Previous){Previous->Next = Next;}
			mfree(E);
			E = Next;
			continue;
		}
		Previous = E;
		E = Next;
	}
	ISRCallbackReturn;
}

bool InitialiseAndCalibrateAPICTimer(uint8_t Priviledge, uint32_t Hertz){
    void *Base = GetCPULAPICBase(NULL, NULL);
	GatedExecution(Mtx, {
		//	Stop the APIC timer first and set divider to 16
		uint8_t InterruptVector, _IST;
		uint16_t Segment = 0;
		_DebugPrintf("\nAllocating Interrupt");
		if(!AllocateIST(&_IST, &Segment, &Priviledge) || !AllocateInterruptVector(&InterruptVector)){GatedReturn(Mtx, false);}
		void *Tmp = (void *)mcalloc(1, sizeof(LocalAPICTimerEvent_t));
		// _DebugPrintf("\nLAPICT StackHdr: 0x%0z", Tmp);
		ISRSetCallback(InterruptVector, _IST, Tmp, Segment, Priviledge, false, (ISRCallback *)&APICTimerEventHandlerISR);
		GetTimerVector(true, InterruptVector);
	
		WriteAPICRegister(Base, LAR_TimerInitialCount, 0);
		WriteAPICRegister(Base, LAR_TimerDivideConfiguration, 0x3); // Divide by 16
	
		//	Set APIC timer to Periodic mode with a dummy vector for calibration phase
		//	Bit 17 = Periodic mode (1), Masked (1) so it doesn't fire interrupts yet
		WriteAPICRegister(Base, LAR_LVTTimer, InterruptVector | (1 << 17) | (1 << 16));
	
		//	Load max count to start counting down
		WriteAPICRegister(Base, LAR_TimerInitialCount, 0xFFFFFFFF);
		
		// _DebugPrintf("\nSleeping...");
		bool WasLAPICEnabled = IsLAPICEnabled();
		EnableLocalAPIC(NULL);
		__sti();
		if(HPETIsPresent()){HPETDelayMS(10);}else{SleepMS(10);}
		__cli();
		if(!WasLAPICEnabled){DisableLocalAPIC(NULL);}
		// _DebugPrintf("\nSleeping...");
		
		//	Read current APIC count to see how many ticks elapsed in 10ms
		uint32_t ticks_in_10ms;
		ReadAPICRegister(Base, LAR_TimerCurrentCount, ticks_in_10ms);
		ticks_in_10ms = UINT32_MAX - ticks_in_10ms;
	
		//	Stop the timer
		WriteAPICRegister(Base, LAR_TimerInitialCount, 0);
		
		//	Re-enable APIC timer in periodic mode with the actual vector and calculated count
		//	Keep divide by 16
		WriteAPICRegister(Base, LAR_TimerDivideConfiguration, 0x3);
		//	Periodic, unmasked
		WriteAPICRegister(Base, LAR_LVTTimer, InterruptVector | (1 << 17));
		WriteAPICRegister(Base, LAR_TimerInitialCount, (ticks_in_10ms * 100) / Hertz);
	});
	return true;
}