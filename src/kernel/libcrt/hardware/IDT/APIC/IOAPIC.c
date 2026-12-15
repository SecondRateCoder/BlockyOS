#include "IOAPIC.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPIC.h"

//	Converts Physical non-UEFI Mapped Address to Virtual Address
void *GetIOAPICVirtual(void *IOAPIC, uint32_t _IOAPICN){
	static __linkersection(.bss) uint64_t APIC[UINT8_MAX + 1];
	if(_IOAPICN >= UINT8_MAX){return InvalidPointer;}
	if(!APIC[_IOAPICN] && IOAPIC){
		APIC[_IOAPICN] = (uint64_t)AllocNonMapped(IOAPIC, 1, ReadWritable | SupervisorMode | PageLevelWriteThroughEnable | GlobalEnable, 0x00);}
	// _DebugPrintf("\nIOAPIC: 0x%0z", APIC[_IOAPICN]);
	return (void *)APIC[_IOAPICN];
}

//	We'll use AllocNoUpdate for allocating Memory that doesnt exist in the UEFI Memory Map.
static uint64_t FindIoApicPhysicalAddress(void *acpibase, uint32_t N){
	{void *Out = GetIOAPICVirtual(NULL, N);	if(Out){return (uint64_t)Out;}}
	RSDT_MADT_t *Table = SearchACPITable("APIC", acpibase);
	if(!Table || (Table->Header.Length < sizeof(*Table))){return InvalidPointer64;}
	uint8_t *Cursor = (uint8_t *)Table->Table, 
			*End = (uint8_t *)Table + Table->Header.Length;
	while(Cursor < End){
		const uint64_t Remaining = (uint64_t)(End - Cursor);
		if(Remaining < sizeof(RSDT_MADTEntry)){break;}
		RSDT_MADTEntry *Entry = (RSDT_MADTEntry *)Cursor;
		const uint8_t Length = Entry->RecordTypeLength;
		if((Length < sizeof(*Entry)) || (Length > Remaining)){break;}
		if((Entry->Type == RSDT_IOAPIC) && (Length >= sizeof(RSDT_IOAPIC_t))){
			if(!N){void *IOAPIC = GetIOAPICVirtual((void *)(uintptr_t)((RSDT_IOAPIC_t *)Cursor)->IOApicAddress, N);
				_DebugPrintf("\nIOAPIC Address: 0x%0z", IOAPIC);	return (uint64_t)IOAPIC;}
			--N;
		}
		Cursor += Length;
	}
	return InvalidPointer64;
}

bool DisableIoApicInterrupt(void *acpibase, uint32_t N, uint32_t Interrupt){
	uint32_t _Version = ReadIoApicRegister(acpibase, N, _IOAPICVER);
	IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
	if(Interrupt < (Version.MaxIRQNumber + 1)){
		IOAPICInterrupt_r r = ReadIoApicInterruptRegister(acpibase, N, Interrupt);
		r.Register.InterruptDisable = true;
		return WriteIoApicInterruptRegister(acpibase, N, Interrupt, r);
	}
	return false;
}
bool DisableIoApic(void *acpibase, uint32_t N){
	GatedExecution(Mtx, {
		uint32_t _Version = ReadIoApicRegister(acpibase, N, _IOAPICVER);
		IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
		if(!Version.Version){return false;}
		for(uint32_t interrupt = 0; interrupt <= Version.MaxIRQNumber; ++interrupt){
			if(!DisableIoApicInterrupt(acpibase, N, interrupt)){GatedReturn(Mtx, false);}
		}
	});
	return true;
}

bool EnableIoApicInterrupt(void *acpibase, uint32_t N, uint32_t Interrupt){
	GatedExecution(Mtx, {
		uint32_t _Version = ReadIoApicRegister(acpibase, N, _IOAPICVER);
		IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
		if(Interrupt < (Version.MaxIRQNumber + 1)){
				IOAPICInterrupt_r r = ReadIoApicInterruptRegister(acpibase, N, Interrupt);
				r.Register.InterruptDisable = false;
				GatedReturn(Mtx, WriteIoApicInterruptRegister(acpibase, N, Interrupt, r));
		}
	});
	return false;
}
uint32_t EnableIoApic(void *acpibase, uint32_t N, uint8_t Vector){
	uint32_t _Version = ReadIoApicRegister(acpibase, N, _IOAPICVER);
	IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
	if(!Version.Version){_DebugPrintf("\nInvalid IOAPIC Version"); return false;}
	GatedExecution(Mtx, {
		for(uint32_t interrupt = 0; interrupt <= Version.MaxIRQNumber; ++interrupt){
			const IOAPICInterrupt_r IR = {.Register = {.DeliveryMode = LowestPriority, .DestinationAPICID = GetLocalAPICID(), 
				.DestinationMode = PhysicalDestination, .InterruptDisable = true, .PinPolarity = false, 
				.RemoteInterruptRequestRegister = 0, .TriggerMode = EdgeTriggerMode, .Vector = Vector + interrupt}};
			WriteIoApicInterruptRegister(acpibase, N, interrupt, IR);
			if(!DisableIoApicInterrupt(acpibase, N, interrupt)){GatedReturn(Mtx, false);}
		}
	});
	return Version.MaxIRQNumber;
}

uint32_t _ReadIoApic(void *addr, uint32_t reg){
	GatedExecution(Mtx, {
		uint32_t volatile *ioapic = (uint32_t volatile *)addr;
		*ioapic = (reg & UINT8_MAX);
		GatedReturn(Mtx, ioapic[4]);
	});
}
uint32_t ReadIoApicRegister(void *acpibase, uint32_t N, uint32_t reg){
	const uint64_t Physical = FindIoApicPhysicalAddress(acpibase, N);
	if(!Physical || (Physical == InvalidPointer64)){return 0;}
	return Physical? _ReadIoApic((void *)Physical, reg): 0;
}

void _WriteIoApic(void *addr, uint32_t reg, uint32_t value){
	GatedExecution(Mtx, {
		uint32_t volatile *ioapic = (uint32_t volatile *)addr;
		*ioapic = (reg & 0xff);
		ioapic[4] = value;
	});
}
void WriteIoApicRegister(void *acpibase, uint32_t N, uint32_t reg, uint32_t value){
	const uint64_t Physical = FindIoApicPhysicalAddress(acpibase, N);
	if(!Physical || (Physical == InvalidPointer64)){return;}
	if(Physical){_WriteIoApic((void *)Physical, reg, value);}
}

IOAPICInterrupt_r ReadIoApicInterruptRegister(void *acpibase, uint32_t IOAPICN, uint32_t Interrupt){
	GatedExecution(Mtx, {
		uint32_t _Version = ReadIoApicRegister(acpibase, IOAPICN, _IOAPICVER);
		IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
		if(Version.Version && (Interrupt <= Version.MaxIRQNumber)){
			IOAPICInterrupt_r out = {0};
			((uint32_t *)&out)[0] = ReadIoApicRegister(acpibase, IOAPICN, _IOAPICREDTBL(Interrupt, false));
			((uint32_t *)&out)[1] = ReadIoApicRegister(acpibase, IOAPICN, _IOAPICREDTBL(Interrupt, true));
			_DebugPrintf("\nIOAPIC Interrupt Register Read:\t\t{Delivery: %z, DestAPIC: %z, DestMode: %z, IntDisable: %z, PinPolarity: %z, RemoteIRR: %z, Trigger: %z, Vector: %z}", 
				(uint64_t)out.Register.DeliveryMode, (uint64_t)out.Register.DestinationAPICID, (uint64_t)out.Register.DestinationMode, (uint64_t)out.Register.InterruptDisable, 
				(uint64_t)out.Register.PinPolarity, (uint64_t)out.Register.RemoteInterruptRequestRegister, (uint64_t)out.Register.TriggerMode, (uint64_t)out.Register.Vector);
			GatedReturn(Mtx, out);
		}
	});
	return (IOAPICInterrupt_r){0};
}

bool WriteIoApicInterruptRegister(void *acpibase, uint32_t IOAPICN, uint32_t Interrupt, IOAPICInterrupt_r R){
	GatedExecution(Mtx, {
		uint32_t _Version = ReadIoApicRegister(acpibase, IOAPICN, _IOAPICVER);
		IOAPICVersion_r Version = *((IOAPICVersion_r *)(&_Version));
		if(Version.Version && (Interrupt <= Version.MaxIRQNumber)){
			_DebugPrintf("\nIOAPIC Interrupt Register Write:\t{Delivery: %z, DestAPIC: %z, DestMode: %z, IntDisable: %z, PinPolarity: %z, RemoteIRR: %z, Trigger: %z, Vector: %z}", 
				(uint64_t)R.Register.DeliveryMode, (uint64_t)R.Register.DestinationAPICID, (uint64_t)R.Register.DestinationMode, (uint64_t)R.Register.InterruptDisable, 
				(uint64_t)R.Register.PinPolarity, (uint64_t)R.Register.RemoteInterruptRequestRegister, (uint64_t)R.Register.TriggerMode, (uint64_t)R.Register.Vector);
			WriteIoApicRegister(acpibase, IOAPICN, _IOAPICREDTBL(Interrupt, false), ((uint32_t *)&R)[0]);
			WriteIoApicRegister(acpibase, IOAPICN, _IOAPICREDTBL(Interrupt, true), ((uint32_t *)&R)[1]);
			GatedReturn(Mtx, true);
		}
	});
	return false;
}

void IoApicSetRedirection(void *acpibase, uint32_t IOAPICN, uint8_t InterruptVector, uint8_t IRQ, uint8_t LocalAPIC){
	GatedExecution(Mtx, {
		IOAPICInterrupt_r IR = ReadIoApicInterruptRegister(acpibase, IOAPICN, IRQ);
		IR.Register.Vector = InterruptVector;
		IR.Register.DestinationAPICID = LocalAPIC;
		_DebugPrintf("\nSetting IOAPIC Redirection\tPIN: %z to Interrupt: %z", IRQ, InterruptVector);
		WriteIoApicInterruptRegister(acpibase, IOAPICN, IRQ, IR);
		{ReadIoApicInterruptRegister(acpibase, IOAPICN, InterruptVector);}
	});
}