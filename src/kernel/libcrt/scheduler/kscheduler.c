#define FORCE_LOCAL_EXEC
#include "kernel/services/Exec/pe.h"

#include "kscheduler.h"

//	The Preffered Max number of Tickets is TICKET_MAX, but we will allow exceeding it

static __linkersection(.bss) Ticket_t *TicketCache;
static __linkersection(.bss) uint32_t TicketCount;
static __linkersection(.bss) struct{uint64_t base, limit;} *ExecutableRangeCache;
static __linkersection(.bss) InterruptStackFrame_t *StackFrameCache;

HPETTimerCallbackDefinition(KSchedulerCallback){
	if(TicketCount < 2){return;}
	Ticket_t Ticket = 0;
	uint32_t currlen = TicketCount;
	do{
		for(uint64_t cc_ = 0; cc_ < TicketCount; ++cc_){
			if(Frame->RIP >= ExecutableRangeCache[cc_].base && Frame->RIP < ExecutableRangeCache[cc_].limit){
				memcpy(StackFrameCache + cc_, Frame, sizeof(InterruptStackFrame_t));	break;}}
		Ticket = GetTrueRandomRange64(TICKET_MIN, TICKET_MAX);	_DebugPrintf("\nCurrent Ticket:\t0x%0z", (uint64_t)Ticket);
		uint32_t idx = 0, diff = 0;
		for(uint32_t cc = (TicketCount / 2); cc < TicketCount; ){
			const Ticket_t tdiff = TicketCache[cc] - Ticket;
			//	The current Ticket is greater than the Cached Ticket, move on to the Previous Half.
			if(TicketCache[cc] > Ticket){cc -= (currlen / 2);	currlen /= 2;}
			//	The current Ticket is less than the Cached Ticket, move on to the next half.
			if(TicketCache[cc] < Ticket){cc += (currlen / 2);	currlen /= 2;}
			if(currlen < 2){memcpy(Frame, StackFrameCache + cc, sizeof(InterruptStackFrame_t));	break;}else{cc++;}
		}
	}while(true);
}

__noinline bool StartKScheduler(uint8_t ioapic){
	return HPETStartTimer(ioapic, GetLocalAPICID(), 0, KSchedulerHPETTimer, /*12 Ms*/12000ULL, true, (HPETTimerCallback *)&KSchedulerCallbackHPET, NULL);
}
__noinline void StopKScheduler(){HPETStopTimer(KSchedulerHPETTimer);}

void SortTicketBuffer(){
	if(!TicketCount){return;}
	GatedExecution(Mtx, {
		bool swap = true;
		while(swap){
			swap = false;
			for(uint32_t cc = 0; cc < TicketCount; ++cc){
				for(uint32_t cc_ = cc + 1; cc_ < TicketCount; ++cc_){
					if(TicketCache[cc_] < TicketCache[cc]){
						//	Swap arr[cc_] with arr[cc]
						const Ticket_t swaptck = TicketCache[cc];
						const InterruptStackFrame_t swapfrm = StackFrameCache[cc];
						const __typeof(ExecutableRangeCache[cc]) swapstrct = ExecutableRangeCache[cc];
						TicketCache[cc] = TicketCache[cc_];						TicketCache[cc_] = swaptck;
						StackFrameCache[cc] = StackFrameCache[cc_];				StackFrameCache[cc_] = swapfrm;
						ExecutableRangeCache[cc] = ExecutableRangeCache[cc_];	ExecutableRangeCache[cc_] = swapstrct;
						swap = true;
					}
				}
			}
		}
	});
}

bool AddKShedulableProgram(LoadedPeExecutable *exec, uint8_t Tickets, KSchedulerID_t *ref){
	if(!Tickets || !ref){return false;}
	GatedExecution(Mtx, {
		if((TicketCount % 8) == 0 || Tickets > 8){
			ExecutableRangeCache = (__typeof(ExecutableRangeCache))mrealloc(ExecutableRangeCache, (TicketCount + __roundupt(Tickets, 8)) * sizeof(uint64_t) * 2);
			StackFrameCache = (InterruptStackFrame_t *)mrealloc(StackFrameCache, (TicketCount + __roundupt(Tickets, 8)) * sizeof(InterruptStackFrame_t));
			TicketCache = (Ticket_t *)mrealloc(TicketCache, (TicketCount + __roundupt(Tickets, 8)) * sizeof(Ticket_t));
		}	if(!ExecutableRangeCache || !StackFrameCache || !TicketCache){GatedReturn(Mtx, false);}	*ref = TicketCount;
		while(Tickets--){
			ExecutableRangeCache[TicketCount].base = (uint64_t)exec->Base;
			ExecutableRangeCache[TicketCount].limit = (uint64_t)exec->Base + (exec->This->Fmt.Opt.Pe32->mMagic == Pe32? 
				(uint64_t)exec->This->Fmt.Opt.Pe32->mSizeOfImage: (uint64_t)exec->This->Fmt.Opt.Pe32Plus->mSizeOfImage);
			TicketCache[TicketCount] = GetTrueRandomRange64(TICKET_MIN, TICKET_MAX);
			memset(StackFrameCache + TicketCount, 0, sizeof(InterruptStackFrame_t));
			_DebugPrintf("\nKSCHEDULER Program[%z]:\t{%z-%z, 0x%0z}", (uint64_t)TicketCount, (uint64_t)ExecutableRangeCache[TicketCount].base, 
				(uint64_t)ExecutableRangeCache[TicketCount].limit, (uint64_t)TicketCache[TicketCount]);
			TicketCount++;
		}	SortTicketBuffer();
	});
	return true;
}

bool RemoveKSchedulableProgram(KSchedulerID_t ref){
	GatedExecution(Mtx, {
		uint32_t n = 0;
		const struct{uint64_t base, limit;} _tmp = {.base = ExecutableRangeCache[ref].base, .limit = ExecutableRangeCache[ref].limit};
		while(ExecutableRangeCache[ref + n].base == _tmp.base && ExecutableRangeCache[ref + n].limit == _tmp.limit && (ref + n) < TicketCount){n++;}
		_DebugPrintf("\nRemoving\t%z Ticket Entries", n);
		memcpy(ExecutableRangeCache + ref, ExecutableRangeCache + ref + n + 1, sizeof(uint64_t) * 2 * ((ref + n) - TicketCount));
		memcpy(StackFrameCache + ref, StackFrameCache + ref + n + 1, sizeof(InterruptStackFrame_t) * ((ref + n) - TicketCount));
		memcpy(TicketCache + ref, TicketCache + ref + n + 1, sizeof(Ticket_t) * ((ref + n) - TicketCount));
		TicketCount = ref;
	});
}
