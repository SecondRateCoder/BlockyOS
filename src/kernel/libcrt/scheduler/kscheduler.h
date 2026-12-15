#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/mutex.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPICTimer.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/PIT/PIT.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

#include "kernel/services/Exec/pe.h"

#define KSchedulerHPETTimer	1

/*	Lottery Scheduler, Takes an unadulterated LoadedPeExecutable etc.	*/

#define TICKET_MAX	(UINT16_MAX)
#define TICKET_MIN	(UINT16_MIN)
typedef uint16_t Ticket_t, KSchedulerID_t;

HPETTimerCallbackDefinition(KSchedulerCallback);

LibAPI __noinline bool StartKScheduler(uint8_t ioapic);
LibAPI __noinline void StopKScheduler();

LibAPI bool AddKShedulableProgram(LoadedPeExecutable *exec, uint8_t Tickets, KSchedulerID_t *ref);
LibAPI bool RemoveKSchedulableProgram(KSchedulerID_t ref);