#include "PIT.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPIC.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

static __linkersection(.bss) volatile uint128_t pit_ticks = {0x00};
#define PITTick         (1193182 / 1000)
#define MS_TO_TICKS(MS)	(MS * PITTick)

// Call this inside your IRQ0 handler routine
ISRCallbackDefinition(_PITTick){pit_ticks[0]++; if(!pit_ticks[0]){pit_ticks[1]++;} ISRCallbackReturn;}
bool InitialisePIT(void *acpibase, uint8_t IOAPIC, uint8_t LocalAPIC, uint8_t Priviledge){
	uint8_t _IST, Vector;
	uint16_t Segment = 0;
	GatedExecution(Mtx, {
		if(AllocateIST(&_IST, &Segment, &Priviledge) && AllocateInterruptVector(&Vector)){
			//  Search the MADT for the InterruptSourceOverride of PIN0
			uint32_t PIN = 0x00;
			void *_MADT = SearchACPITable("APIC", acpibase);
			if(*((uint8_t *)_MADT + __offsetof(RSDP_t, Version0.Revision)) >= XSDPRevision){
				XSDT_MADT_t *MADT = _MADT;
				uint8_t *Cur = (uint8_t *)MADT->Table, *End = (uint8_t *)MADT + MADT->Header.Length;
				while(Cur + 2 <= End){
					XSDT_MADTEntry *E = (void *)Cur;
					if(E->RecordTypeLength < 2 || Cur + E->RecordTypeLength > End){break;}
					if(E->Type == XSDT_IOAPICInterruptSourceOverride){
						XSDT_IOAPICInterruptSourceOverride_t *O = (void *)Cur;
						if(O->IRQSource == 0){PIN = O->GlobalSystemInterrupt;	break;}  // use your IRQ-source field name
					}
					Cur += E->RecordTypeLength;
				}
			}else{
				RSDT_MADT_t *MADT = _MADT;
				uint8_t *Cur = (uint8_t *)MADT->Table, *End = (uint8_t *)MADT + MADT->Header.Length;
				while(Cur + 2 <= End){
					RSDT_MADTEntry *E = (void *)Cur;
					if(E->RecordTypeLength < 2 || Cur + E->RecordTypeLength > End){break;}
					if(E->Type == RSDT_IOAPICInterruptSourceOverride){
						RSDT_IOAPICInterruptSourceOverride_t *O = (void *)Cur;
						if(O->IRQSource == 0){PIN = O->GlobalSystemInterrupt;	break;}  // use your IRQ-source field name
					}
					Cur += E->RecordTypeLength;
				}
			}
			IoApicSetRedirection(NULL, IOAPIC, Vector, PIN, LocalAPIC);
			EnableIoApicInterrupt(NULL, IOAPIC, PIN);
			_DebugPrintf("\nSetting ISR");
			if(!ISRSetCallback(Vector, _IST, NULL, GDTCodeSegment, Priviledge, false, (ISRCallback *)&_PITTickISR)){GatedReturn(Mtx, false);}
		}else{_DebugPrintf("\nFailed to Initialise PIT");	GatedReturn(Mtx, false);}
	});
	
	// Command byte: Channel 0, Access mode: lobyte/hibyte, Mode 2 (rate generator), Binary
	const PITCommand_r CMD = {.AccessMode = _2ByteAccessMode, 
		.ChannelSelect = Channel0, .Mode = 0, .OperatingMode = RateGenerator};
	__outb(PITCommandPort, CMD.Raw);
	
	// Send divisor low byte, then high byte
	__outb(PITChannel0Port, (uint8_t)(PITTick & UINT8_MAX));
	__outb(PITChannel0Port, (uint8_t)((PITTick >> 8) & UINT8_MAX));

	// SleepMSCallback = (GenericSleepMS)SleepMS;
	// SleepSCallback = (GenericSleepS)SleepS;
	// SleepNSCallback = (GenericSleepNS)SleepNS;

	return true;
}

void SleepMS(uint64_t milliseconds){
    uint64_t start_ticks = pit_ticks[0], 
    		target_ticks = start_ticks + (uint32_t)milliseconds;
    
	// Handle potential overflow gracefully if your system runs for a very long time, 
	// or use a simple active/hault wait loop:
	if(target_ticks > start_ticks){
		//  Wait for next interrupt (saves CPU cycles)
		while(pit_ticks[0] < target_ticks){__ihalt();}
		return;
	}
	// // Handle tick wrap-around edge case
	// while(pit_ticks >= start_ticks || pit_ticks < target_ticks){__asm__ volatile("hlt");}
}
void __noinline SleepS(uint64_t seconds){SleepMS(seconds * 1000ULL);}
void __noinline SleepNS(uint64_t nanoseconds){SleepMS(nanoseconds > 0x000F4240? (nanoseconds / 0x000F4240): 1);}

uint64_t PITInternalCount(uint8_t Channel){
	if(Channel > 2){return 0;}
	uint64_t out = 0;
	// DisableLocalAPIC(NULL);
	GatedExecution(Mtx, {
		PITCommand_r CMD = {0};
		CMD.ChannelSelect = Channel;
		__outb(PITCommandPort, CMD.Raw);
	
		out = __inb(Channel == 0? PITChannel0Port: (Channel == 1? PITChannel1Port: PITChannel2Port));
		out |= ((uint64_t)__inb(Channel == 0? PITChannel0Port: (Channel == 1? PITChannel1Port: PITChannel2Port)) << 8);
	});
	return out;
}

bool PITSetInternalCount(uint8_t Channel, uint16_t Count){
	if(Channel > 2){return false;}
	GatedExecution(Mtx, {
		__outb(Channel == 0? PITChannel0Port: (Channel == 1? PITChannel1Port: PITChannel2Port), Count & UINT8_MAX);
		__outb(Channel == 0? PITChannel0Port: (Channel == 1? PITChannel1Port: PITChannel2Port), (Count >> 8) & UINT8_MAX);
	});
	return true;
}