#include "LAPIC.h"
#include "kernel/libcrt/def.h"
#include "kernel/libcrt/hardware/PIT/PIT.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

/**	The Local APIC works by:	
 * 		When an Interuupt is Signalled:
 * 			If the Interrupt is Non-Maskable:
 * 				Process it Now, Pause any currently Handled Process if need be.
 * 			If the bit is set in the IRR(Interrupt Request Register) already:
 * 				The bit is set in both the ISR(In-Service Register) and IRR(Interrupt Request Register).
 * 			If the LocalAPIC is not ready to Dispatch it:
 * 				The Bit corresponding to the Interrupt is set in the IRR(Interrupt Request Register)
 * 			If the LocalAPIC discovers a bit higher than the bit of the Currently Handled Interrupt is set:
 * 				The Lower Interrupt Bit is paused(withouth raising an EOI) and the Higher Bit Interrupt is handled
 * 			If an Interrupt is raised but it's bit is set in the ISR(In-Service Register) and IRR(Interrupt Request Register):
 * 				The LocalAPIC will reject it.
 * 			When the LocalAPIC is Ready to Dispatch any Interrupts:
 * 				The Highest Bit in the IRR(Interrupt Request Register) is cleared
 * 				(Thus emulating a Priority System!)and the Corresponding bit is set in the ISR(In-Service Register).
 * 			When the EOI Signal(EOI Register gets 0 WriteAPICRegister) is sent:
 * 				The Highest bit in the ISR(In-Service Register) is cleared and the next Interrupt is Passed.
*/

static __linkersection(.bss) uint64_t LAPICEnabled = false;
uint32_t GetLocalAPICID(){
	uint32_t eax = 0x00, ebx = 0x00, ecx = 0x00, edx = 0x00;
	__cpuid(1, eax, ebx, ecx, edx);
	return (uint32_t)((uint8_t)(ebx >> 24) & UINT8_MAX);
}

//	Converts Physical non-UEFI Mapped Address to Virtual Address
void *GetLAPICVirtual(void *LAPIC, uint32_t _APICID){
	static __linkersection(.bss) uint64_t APIC[UINT8_MAX + 1];
	if(_APICID >= UINT8_MAX){return InvalidPointer;}
	if(!APIC[_APICID] && LAPIC){APIC[_APICID] = (uint64_t)AllocNonMapped(LAPIC, 1, ReadWritable | SupervisorMode | PageLevelWriteThroughEnable, 0x00);}
	// _DebugPrintf("\nLAPIC_VA: 0x%0z", APIC[_APICID]);
	return (void *)APIC[_APICID];
}

void *GetLAPICBase(void *ACPIBase, bool *_RDST, uint32_t _APICID){
	{void *Out = GetLAPICVirtual(NULL, _APICID);	if(Out){return Out;}}
	_DebugPrintf("\nGetCPULAPICBase ACPI=0x%0z", ACPIBase);
	void *MADT = SearchACPITable("APIC", ACPIBase);
	_DebugPrintf("\nGetCPULAPICBase MADT=0x%0z", MADT);
	if(!MADT){_DebugPrintf("\nGetCPULAPICBase: MADT not found");	return NULL;}
	RSDT_MADT_t *Table = (RSDT_MADT_t *)MADT;
	if(Table->Header.Length < sizeof(*Table)){
		_DebugPrintf("\nGetCPULAPICBase: invalid MADT length=%z minimum=%z", (uint64_t)Table->Header.Length, (uint64_t)sizeof(*Table));
		return NULL;
	}
	uint8_t *Cursor = (uint8_t *)Table->Table, 
			*End = (uint8_t *)Table + Table->Header.Length;
	uint64_t LocalAPICAddress = Table->LocalAPICAddress;
	bool CurrentCPUEnabled = false;
	if(_RDST){(*_RDST) = ((RSDP_t *)ACPIBase)->Version0.Revision < XSDPRevision;}
	_DebugPrintf("\nGetCPULAPICBase CPU=%z MADT-rev=%z length=%z base=0x%0z", (uint64_t)_APICID,
		(uint64_t)Table->Header.Revision, (uint64_t)Table->Header.Length, LocalAPICAddress);
	while(Cursor < End){
		const uint64_t Remaining = (uint64_t)(End - Cursor);
		if(Remaining < sizeof(RSDT_MADTEntry)){break;}
		RSDT_MADTEntry *Entry = (RSDT_MADTEntry *)Cursor;
		const uint8_t Length = Entry->RecordTypeLength;
		if((Length < sizeof(*Entry)) || (Length > Remaining)){
			_DebugPrintf("\nGetCPULAPICBase: malformed MADT record type=%z length=%z remaining=%z",
				(uint64_t)Entry->Type, (uint64_t)Length, Remaining);
			break;
		}
		if((Entry->Type == RSDT_ProcessorLocalAPIC) && (Length >= sizeof(RSDT_ProcessorLocalAPIC_t))){
			RSDT_ProcessorLocalAPIC_t *Local = (RSDT_ProcessorLocalAPIC_t *)Cursor;
			const bool Enabled = (Local->ApicID == _APICID) && __check(Local->Flags, RSDT_ProcessorEnabled);
			_DebugPrintf("\nGetCPULAPICBase LAPIC record id=%z flags=0x%0z match=%z", (uint64_t)Local->ApicID,
				(uint64_t)Local->Flags, (uint64_t)Enabled);
			CurrentCPUEnabled |= Enabled;
		}else if((Entry->Type == RSDT_LocalAPICAddressOverride) && (Length >= sizeof(RSDT_LocalAPICAddressOverride_t))){
			LocalAPICAddress = ((RSDT_LocalAPICAddressOverride_t *)Cursor)->LocalAPICAddress;
			_DebugPrintf("\nGetCPULAPICBase address override=0x%0z", LocalAPICAddress);
		}
		Cursor += Length;
	}
	_DebugPrintf("\nGetCPULAPICBase result enabled=%z base=0x%0z", (uint64_t)CurrentCPUEnabled, LocalAPICAddress);
	LocalAPICAddress = (uint64_t)GetLAPICVirtual((void *)LocalAPICAddress, _APICID);
	return (CurrentCPUEnabled && LocalAPICAddress)? (void *)LocalAPICAddress: NULL;
}

void *GetCPULAPICBase(void *ACPIBase, bool *_RDST){return GetLAPICBase(ACPIBase, _RDST, GetLocalAPICID());}


ISRCallbackDefinition(LVTLINT0){_DebugPrintf("\nLVT LINT0");	ISRCallbackReturn;}
ISRCallbackDefinition(LVTLINT1){_DebugPrintf("\nLVT LINT1");	ISRCallbackReturn;}
ISRCallbackDefinition(LVTThermalSensor){_DebugPrintf("\nLVT Timer Sensor");	ISRCallbackReturn;}
ISRCallbackDefinition(LVTPerformanceMonitoringCounters){_DebugPrintf("\nLVT Performance Monitoring Counters");	ISRCallbackReturn;}

ISRCallbackDefinition(LVTError){	
	uint32_t LAPIC_ESR = 0;
	WriteAPICRegister(GetLAPICBase(NULL, NULL, GetLocalAPICID()), LAR_ErrorStatus, LAPIC_ESR);
	ReadAPICRegister(GetLAPICBase(NULL, NULL, GetLocalAPICID()), LAR_ErrorStatus, LAPIC_ESR);
	_DebugPrintf("\nLAPIC LVT Error:\t{SendChecksumError: %z, RecieveChecksumError: %z, SendAcceptError: %z, RecieveAcceptError: %z, "
		"\n\tRedirectableIPI: %z, SendIllegalVector: %z, RecieveIllegalVector: %z, IllegalRegisterAddress: %z}", (uint64_t)(LAPIC_ESR & 0x1), 
		(uint64_t)((LAPIC_ESR >> 1) & 0x1), (uint64_t)((LAPIC_ESR >> 2) & 0x1), (uint64_t)((LAPIC_ESR >> 3) & 0x1), (uint64_t)((LAPIC_ESR >> 4) & 0x1), 
		(uint64_t)((LAPIC_ESR >> 5) & 0x1), (uint64_t)((LAPIC_ESR >> 6) & 0x1), (uint64_t)((LAPIC_ESR >> 7) & 0x1), (uint64_t)((LAPIC_ESR >> 8) & 0x1));
	__cli();	__chalt(true);
}
ISRCallbackDefinition(LVTCorrectedMachineCheckInterrupt){_DebugPrintf("\nLVT Corrected Machine Check Interrupt");	ISRCallbackReturn;}

bool InitLocalAPIC(void *ACPIBase, uint8_t InterruptBase, bool Enable){
	_DebugPrintf("\nInitLocalAPIC begin ACPI=0x%0z vector=0x%0z enable=%z", ACPIBase, (uint64_t)InterruptBase, (uint64_t)Enable);
	//	Ensure Higher than 32
	//	Mask all master PIC interrupts
	__outb(0x21, 0xFF);
	//	Mask all slave PIC interrupts
	__outb(0xA1, 0xFF);
	if(InterruptBase < 32){_DebugPrintf("\nInitLocalAPIC rejected vector below 32");	return false;}
	uint64_t APIC_CTRL_MSR = ReadMSR(0x1B);
	APIC_CTRL_MSR |= (1ULL << 11);
	WriteMSR(0x1B, APIC_CTRL_MSR);
	MarkInterruptVectorAllocated(InterruptBase);
	bool _RSDT = false;
	void *Base = GetCPULAPICBase(ACPIBase, &_RSDT);
	_DebugPrintf("\nInitLocalAPIC base=0x%0z root=%s", Base, _RSDT? "RSDT": "XSDT");
	if(!Base){_DebugPrintf("\nInitLocalAPIC failed: no enabled local APIC base");	return false;}
	
	// WriteAPICRegister(Base, LAR_TriggerMode, LATM_EdgeTriggerMode);
	if(Enable){LAPICEnabled = true;}else{LAPICEnabled = false;}
	WriteAPICRegister(Base, LAR_ProcessorPriority, 0UL);
	WriteAPICRegister(Base, LAR_TaskPriority, 0UL);

	uint32_t Value = (uint32_t)InterruptBase | (Enable? LocalAPICEnableBit: 0);

	WriteAPICRegister(Base, LAR_SpuriousInterruptVector, Value);
	uint32_t Current = 0;
	ReadAPICRegister(Base, LAR_SpuriousInterruptVector, Current);
	_DebugPrintf("\nInitLocalAPIC SVR readback=0x%0z", (uint64_t)Current);
	WriteAPICRegister(Base, LAR_DestinationFormat, 0b1111UL);

	uint8_t IV = 0, IST0 = 0, Priv = 0;
	// Non-Maskable Interrupts
	const uint32_t LVTR0 = (AllocateInterruptVector(&IV)? IV: 0), 
					LVTR1 = (AllocateInterruptVector(&IV)? IV: 0), 
					LVTR2 = (AllocateInterruptVector(&IV)? IV: 0), 
					LVTR3 = (AllocateInterruptVector(&IV)? IV: 0), 
					LVTR4 = (AllocateInterruptVector(&IV)? IV: 0), 
					LVTR5 = (AllocateInterruptVector(&IV)? IV: 0);
	uint16_t Segment = 0;
	//	Should be the same Segment and Privilege.
	if(!LVTR0 || !LVTR1 || !LVTR2 || !LVTR3 || !LVTR4 || !LVTR5 || !AllocateIST(&IST0, &Segment, &Priv)){
		_DebugPrintf("\nFailed to allocate New IVector");	return false;}
	ISRSetCallback(LVTR0, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTLINT0ISR);
	WriteAPICRegister(Base, LAR_LVT_LINT0, LVTR0 | (0b100 << 8));
	ISRSetCallback(LVTR1, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTLINT1ISR);
	WriteAPICRegister(Base, LAR_LVT_LINT1, LVTR1 | (0b100 << 8));
	ISRSetCallback(LVTR2, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTThermalSensorISR);
	WriteAPICRegister(Base, LAR_LVTThermalSensor, LVTR2 | (0b100 << 8));
	ISRSetCallback(LVTR3, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTPerformanceMonitoringCountersISR);
	WriteAPICRegister(Base, LAR_LVTPerformanceMonitoringCounters, LVTR3 | (0b100 << 8));
	
	ISRSetCallback(LVTR4, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTErrorISR);
	WriteAPICRegister(Base, LAR_LVTError, LVTR4 | (0b100 << 8));
	ISRSetCallback(LVTR5, IST0, NULL, GDTCodeSegment, Priv, false, (ISRCallback *)&LVTCorrectedMachineCheckInterruptISR);
	WriteAPICRegister(Base, LAR_LVT_LINT0, LVTR5 | (0b100 << 8));
	return true;
}

bool __noinline IsLAPICEnabled(){return LAPICEnabled;}
void EnableLocalAPIC(void *ACPIBase){
	GatedExecution(Mtx, {
		bool _RSDT = false;
		uint32_t Temp = 0;
		void *Base = GetCPULAPICBase(ACPIBase, &_RSDT);
		if(!Base){GatedReturn(Mtx, );}
		LAPICEnabled = true;
		ReadAPICRegister(Base, LAR_SpuriousInterruptVector, Temp);
		WriteAPICRegister(Base, LAR_SpuriousInterruptVector, Temp | LocalAPICEnableBit);
	});
}
void DisableLocalAPIC(void *ACPIBase){
	GatedExecution(Mtx, {
		bool _RSDT = false;
		uint32_t Temp = 0;
		void *Base = GetCPULAPICBase(ACPIBase, &_RSDT);
		if(!Base){GatedReturn(Mtx, );}
		LAPICEnabled = false;
		ReadAPICRegister(Base, LAR_SpuriousInterruptVector, Temp);
		WriteAPICRegister(Base, LAR_SpuriousInterruptVector, Temp & ~LocalAPICEnableBit);
	});
}

void SendIPI(void *ACPIBase, uint32_t apic_id, uint32_t icr_low){
	GatedExecution(Mtx, {
		bool _RSDT = false;
		void *Base = GetCPULAPICBase(ACPIBase, &_RSDT);
		if(!Base){GatedReturn(Mtx, );}
		*(volatile uint32_t *)((uint8_t *)Base + LAR_InterruptCommandRegister + 0x10) = apic_id << 24;
		WriteAPICRegister(Base, LAR_InterruptCommandRegister, icr_low);
	});
}

void *BootCore(void *ACPIBase, uint8_t ApicID, uint8_t *InterruptVector, void *Code, UINT64 CodeLength){
	//	Initialise the Memory at Location
	void *Tmp = NULL;
	GatedExecution(Mtx, {
		*InterruptVector = 0;
		// EnableInputAddress(true, true);
		while((Tmp = AllocatePages((void *)(*InterruptVector * PAGE_SIZE), CodeLength, (ReadWritable | SupervisorMode | ExecuteEnable), 0x00, TypeMask1, sizeof(TypeMask1))) == InvalidPointer){
			(*InterruptVector)++;}
		memcpy(Tmp, Code, CodeLength);
		//	Send INIT IPI (Assert)
		//	Delivery Mode = 101b (INIT), Level = 1, Trigger = Edge
		SendIPI(ACPIBase, ApicID, 0x00004500);
		if(HPETIsPresent()){HPETDelayMS(10);}else{SleepMS(10);}
	
		//	Send First Startup IPI (SIPI)
		//	Delivery Mode = 110b (Startup), Vector = sipi_vector (e.g. 0x08 for 0x8000)
		SendIPI(ACPIBase, ApicID, 0x00004600 | *InterruptVector);
		if(HPETIsPresent()){HPETDelayMS(10);}else{SleepMS(10);}
	
		//	Send Second Startup IPI (SIPI) for hardware reliability
		SendIPI(ACPIBase, ApicID, 0x00004600 | *InterruptVector);
		if(HPETIsPresent()){HPETDelayMS(10);}else{SleepMS(10);}
	});
	return Tmp;
}