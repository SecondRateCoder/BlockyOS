#include "kboot.h"
#include "ASCII.h"
#include "kernel/libcrt/hardware/RNG/RNG.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

#include "src/Boot/UEFI/standard.h"
#include "src/Boot/UEFI/tools/tools.h"
#include "src/Boot/UEFI/guid.h"

IDTTable64 __linkersection(.bss) __align(PAGE_SIZE) InterruptTable;
static volatile __linkersection(.bss) __align(PAGE_SIZE) GDTSystemSegmentDescriptor64 GDTTable[(GDTTableDefaultLength / 2)] = {0};
// static volatile __linkersection(.bss) ;
static volatile __linkersection(.bss) __align(PAGE_SIZE) TSS_t tss;

void InitialiseGDT(void *D_, const uint32_t StructSize, const uint64_t N){
    ((GDTDescriptor *)GDTTable)[0] = (GDTDescriptor){0};
    ((GDTDescriptor *)GDTTable)[1] = (GDTDescriptor){.ABPresent = true, .ABPriviledgeLevel = 0x00, .ABSystemSegmentBit = true,
        .ABExecutableBit = true, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false,
        .FLongModeBit = true, .F32BitModeBit = false, .FGranularity = true, .BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 15,
    };
    ((GDTDescriptor *)GDTTable)[2] = (GDTDescriptor){.ABPresent = true, .ABPriviledgeLevel = 0x00, .ABSystemSegmentBit = true,
        .ABExecutableBit = false, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false,
        .FLongModeBit = true, .F32BitModeBit = false, .FGranularity = true, .BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 15,
    };

	((GDTDescriptor *)GDTTable)[3] = (GDTDescriptor){.ABPresent = true, .ABPriviledgeLevel = 0x03, .ABSystemSegmentBit = true,
		.ABExecutableBit = true, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false, 
		.FLongModeBit = false, .F32BitModeBit = true, .FGranularity = true, .BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 15,
	};
	((GDTDescriptor *)GDTTable)[4] = (GDTDescriptor){.ABPresent = true, .ABPriviledgeLevel = 0x03, .ABSystemSegmentBit = true,
		.ABExecutableBit = false, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false,
		.FLongModeBit = false, .F32BitModeBit = true, .FGranularity = true, .BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 15,
	};
	
    const uint64_t T = (uint64_t)&tss;
	*((GDTSystemSegmentDescriptor64 *)((GDTDescriptor *)GDTTable + 5)) = (GDTSystemSegmentDescriptor64){
		.ABPresent = true, .ABPriviledgeLevel = 0, .ABSystemSegmentBit = false, .ABType = TSS64BitAvailable, .FGranularity = false, 
		.BaseLow = T & 0xFFFFFF, .BaseMiddle = (T >> 24) & UINT8_MAX, .BaseHigh = (T >> 32) & UINT32_MAX, 
		.LimitLow = (sizeof(TSS_t) - 1) & UINT16_MAX, .LimitHigh = ((sizeof(TSS_t) - 1) >> 16) & 0xF};
	uint64_t TotalPages = 0;
	uint64_t RSP0 = (AllocateCandidatePool(D_, StructSize, &TotalPages, N, 6, TypeMask1, sizeof(TypeMask1), AttributeMask))->PhysicalStart, 
			RSP1 = RSP0 + nKB(8), RSP2 = RSP1 + nKB(8);
	tss = (TSS_t){.io_map_base = UINT16_MAX, .IST = {0}, .RSP = {RSP0, RSP1, RSP2}};

    GDTR64 Tmp = {.Base = (UINT64)GDTTable, .Limit = ((sizeof(GDTDescriptor) * 5) + sizeof(GDTSystemSegmentDescriptor64)) - 1};
    _LoadGDTR(&Tmp, (sizeof(GDTDescriptor) * 5), GDTCodeSegment, GDTDataSegment);
	_LoadLDTR(0);
}

void InitialiseIDT(){
	for(uint32_t cc = 0; cc < IDTLength; ++cc){SetIDTe(InterruptTable, cc, 0, GDTCodeSegment, 0, 0, cc < IDTFirstFreeVector? _64BitTrapGate: _64BitInterruptGate, true);}
	InitialiseInterruptCallbacks();
	IDTCallbackInit(InterruptTable);
	IDTR64 temp = {.Base = (uint64_t)InterruptTable, .Limit = sizeof(InterruptTable) - 1};
	_LoadIDTR(&temp);
}

//	To shut up the IOAPIC for the "vector 0x26 stuck?" Messages.
HPETTimerCallbackDefinition(Stub){return;}
LocalAPICTimerCallbackDefinition(LocalVideoFlush){if(!PreflushVideoMemory(Ctx, NULL)){_DebugPrintf("\nFailed to Flush VM");	__chalt(true);}	return UINT32_MAX;}

__attribute__((force_align_arg_pointer)) __noreturn void __sysvabi __main(__bootinfo *__restrict__ bootin){
	//* Set Up Temprary Page Table, Interrupt Descriptor Table (IDT) & GDT
	__cli();
	// __halt();
	// ();
	//	Initialise w/ LibCrt's Base.
	_DebugPrintf(
		"\n\n\nBootIn:\t{"
		"\n\tBCode: %z, BName: %s, LoadedExec: 0x%0z"
		"\n\tUEFICfgTable: 0x%0z, UEFICfgTableLength: %z"
		"\n\tMDVer: %z, MDBfrSize: %z, MDMapKey: %z, MDTable: 0x%0z, MDStructSize: %z, TotalMemorySize: %z"
		"\n\tStack: 0x%0z, StackSize: %z"
		"\n\tVideo: 0x%0z\t{"
		"\n\t\tHRes: %z, VRes: %z"
		"\n\t\tBitMask:\t{%0z:%0z:%0z:%0z}"
		"\n\t\tPxPScanLine: %z, PxFmt: %z"
		"\n\t}"
		"\n}", 
			(uint64_t)bootin->BootMisc.BootEntryCode, (uint64_t)bootin->BootMisc.BootEntryName, (uint64_t)bootin->BootMisc.This, 
			(uint64_t)bootin->BootDeviceInfo.UEFIConfigurationTable, (uint64_t)bootin->BootDeviceInfo.UEFIConfigurationTableLength, 
			(uint64_t)bootin->BootMemCfg.MDescriptorsVersion, (uint64_t)bootin->BootMemCfg.MemoryDescriptorBufferSize, (uint64_t)bootin->BootMemCfg.MemoryDescriptorMapKey, 
			(uint64_t)bootin->BootMemCfg.MemoryDescriptors, (uint64_t)bootin->BootMemCfg.MemoryDescriptorStructSize, (uint64_t)bootin->BootMemCfg.TotalMemorySize, 
			(uint64_t)bootin->BootStack.Stack, (uint64_t)bootin->BootStack.StackSize, 
			(uint64_t)bootin->BootVideo.videomemory, 
				(uint64_t)bootin->BootVideo.CurrentVideoMode.HorizontalResolution, (uint64_t)bootin->BootVideo.CurrentVideoMode.VerticalResolution, 
				(uint64_t)bootin->BootVideo.CurrentVideoMode.PixelInformation.ReservedMask, (uint64_t)bootin->BootVideo.CurrentVideoMode.PixelInformation.RedMask, 
				(uint64_t)bootin->BootVideo.CurrentVideoMode.PixelInformation.GreenMask, (uint64_t)bootin->BootVideo.CurrentVideoMode.PixelInformation.BlueMask, 
				(uint64_t)bootin->BootVideo.CurrentVideoMode.PixelsPerScanLine, (uint64_t)bootin->BootVideo.CurrentVideoMode.PixelFormat
	);

	InitialiseGDT(bootin->BootMemCfg.MemoryDescriptors, bootin->BootMemCfg.MemoryDescriptorStructSize, 
		bootin->BootMemCfg.MemoryDescriptorBufferSize / bootin->BootMemCfg.MemoryDescriptorStructSize);
	InitialiseIDT();
	
	const uint64_t ss = (uint64_t)bootin->BootMemCfg.MemoryDescriptorStructSize, 
		n = (uint64_t)bootin->BootMemCfg.MemoryDescriptorBufferSize / (uint64_t)bootin->BootMemCfg.MemoryDescriptorStructSize;
	if(!InitialiseAllocationState(bootin->BootMemCfg.MemoryDescriptors, ss, n, bootin->BootMemCfg.TotalMemorySize)){
		_DebugPrintf("\nFailed to Initialise Allocation State");	__chalt(true);}
#ifdef ALLOC_TEST
	for(uint64_t Ptr = 0; Ptr != UINT64_MAX;){
		Ptr = (uint64_t)AllocatePages(InvalidPointer, GetTrueRandomRange64(PAGE_SIZE * 16, PAGE_SIZE2 * 16), ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));}
	__halt();
#endif

	void *ACPIBase = NULL;
	static const EFI_GUID ACPI_20 = ACPI_20_TABLE_GUID, ACPI_10 = ACPI_TABLE_GUID;
	for(uint32_t cc = 0; cc < bootin->BootDeviceInfo.UEFIConfigurationTableLength; ++cc){
		if(!memcmp(&(bootin->BootDeviceInfo.UEFIConfigurationTable[cc].VendorGuid), (void *)&ACPI_20, sizeof(EFI_GUID)) || 
			!memcmp(&(bootin->BootDeviceInfo.UEFIConfigurationTable[cc].VendorGuid), (void *)&ACPI_10, sizeof(EFI_GUID))
		){ACPIBase = bootin->BootDeviceInfo.UEFIConfigurationTable[cc].VendorTable;			break;}
	}
	if(!ACPIBase){_DebugPrintf("\nFailed to get ACPI");	__chalt(true);}else{PrintACPI(ACPIBase);}

	_DebugPrintf("\nInitialising LAPIC");
	if(!InitLocalAPIC(ACPIBase, LocalAPICDefaultBaseInterrupt, true)){_DebugPrintf("\nFailed to Initialise LAPIC");	__chalt(true);}
	
	_DebugPrintf("\nInitialising IOAPIC");
	if(!EnableIoApic(ACPIBase, 0, 0)){_DebugPrintf("\nFailed to Initialise IOAPIC");	__chalt(true);}
	
	if(SearchACPITable("HPET", ACPIBase)){_DebugPrintf("\nInitialising HPET");
		if(!InitialiseHPET(ACPIBase)){_DebugPrintf("\nFailed to Initialise HPET");	__chalt(true);}
		HPETStartTimer(0, GetLocalAPICID(), 0x00, 0, 1000000/*1s*/, true, (HPETTimerCallback *)&StubHPET, NULL);
	}else{_DebugPrintf("\nInitialising PIT");
		if(!InitialisePIT(ACPIBase, 0x00, GetLocalAPICID(), 0x00)){_DebugPrintf("\nFailed to Initialise PIT");	__chalt(true);}}
		
	_DebugPrintf("\nInitialising LAPIC Timer");
	if(!InitialiseAndCalibrateAPICTimer(0, 4096)){_DebugPrintf("\nFailed to Initialise LAPIC Timer");	__chalt(true);}
	__sti();

	uint64_t Init = InitaliseVMA(bootin->BootVideo.videomemory, &bootin->BootVideo.CurrentVideoMode);
	_DebugPrintf("\nVMA Out: %z", Init);
	if(!Init){_DebugPrintf("\nFailed to Initialise Video Memory");	__chalt(true);}
	
	uint32_t X = 32, Y = 32, W = 512, H = 512;
	static __linkersection(.bss) void *vm;	vm = AllocateVideoMemory(X, Y, &W, &H, NULL);
	if(!SelectVideoContext(vm, (void **)ASCII, ASCIILength)){_DebugPrintf("\nFailed to Set Video Context");	__chalt(true);}
	AddTimerEvent(0, UINT32_MAX, 8, false, vm, NULL, (LocalAPICTimerCallback)&LocalVideoFlush);
	PrintLAPICTimerEvents();

	RSDT_FADT_t *FADT = SearchACPITable("FACP", ACPIBase);
	ACPIStdHeader_t *SSDTHdr = (ACPIStdHeader_t *)SearchACPITable("SSDT", ACPIBase);
	ACPIStdHeader_t *DSDTHdr = (ACPIStdHeader_t *)(FADT->X_DSDT? FADT->X_DSDT: FADT->DSDT);
	AMLStreamID_t SSDTStream = 0, DSDTStream = 0;
	AMLStatus_e SSDTSts = 0, DSDTSts = 0;
	if((SSDTSts = AML_StreamLoadTable((const void *)SSDTHdr, SSDTHdr->Length, &SSDTStream)) != AML_OK || 
		(DSDTSts = AML_StreamLoad((const void *)DSDTHdr, DSDTHdr->Length, &DSDTStream)) != AML_OK){
			_DebugPrintf("\nFailed to load SSDT/DSDT AML Byte Stream");}
	_DebugPrintf("\nDSDT Stream ID: %z(%z)\tSSDT Stream ID: %z(%z)", (uint64_t)DSDTStream, (uint64_t)DSDTSts, (uint64_t)SSDTStream, (uint64_t)SSDTSts);
	
	_DebugPrintf("\nInitialising PCIe Mapping");
	MapPCIeTable(ACPIBase);
	
	static __linkersection(.bss) rawenv re;
	InitStaticMutex(Mtx);
	GenericMassStorageDeviceConfig_t cfg = (GenericMassStorageDeviceConfig_t){
		.AHCI = {.DeviceEnableBitmask = UINT32_MAX, .Out = {0}, .PortTypePreference = {SATA_SIG_ATA, SATA_SIG_ATAPI, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX}}, 
		.Device = 0, .Device = 0, .DS = GetStorageDS(0), .Mtx = &Mtx, .NVMe = {.Out = {0}}, .Priviledge = 0};
	if(!cfg.DS){ERRORPrintf(0, EFI_BLUE, 1, "No attached Mass Storage Device");}
	re = OpenRawHandle(&cfg, 512, 0x00);
	conf_fsroot *root = re? fmount(re, *(GUID_t *)&bootin->BootMisc.GUID, *(GUID_t *)&bootin->BootMisc.AGUID): NULL;
	if(!root){ERRORPrintf(UINT32_MAX, GetTrueRandomRange64(UINT16_MAX, UINT64_MAX), 1, "Failed to Mount FRAT Root"); while(true){;}}

	USBHostController controller = {0};
	if(USBInitializeEHCI(0, &controller) == USBStatusSuccess){_DebugPrintf("\nEHCI USB Controller");}else 
	if(USBInitializeOHCI(0, &controller) == USBStatusSuccess){_DebugPrintf("\nOHCI USB Controller");}else 
	if(USBInitializeUHCI(0, &controller) == USBStatusSuccess){_DebugPrintf("\nUHCI USB Controller");}else{_DebugPrintf("\nNo USB Controller");}
	if(controller.ops.SubmitPacket){
		
		for(uint32_t cc = 0; cc < 128; ++cc){
			USBEndpointConfig endpoint = {
				.deviceAddress = cc, .endpointAddress = 0x00,  // Endpoint 2, OUT
				.transferType = USBTransferControl, 
				.speed = USBDeviceHighSpeed, 
				.maxPacketSize = sizeof(USBDeviceDescriptor_t), .interval = 0};
			USBSetupPacketData_t stp = {
				.RequestType = 0x80, .Request = GetDescriptorRequest, 
				.Value = (GetDeviceRequest << 8), .Index = 0, .DataStageLength = sizeof(USBDeviceDescriptor_t)};
			USBPipe pipe = {0};				uint32_t Transferred = 0;
			USBDeviceDescriptor_t DD = {0};	USBStatus_e sts = 0;
			if((sts = USBSetupPipe(&controller, &pipe, &endpoint)) != USBStatusSuccess){
				_DebugPrintf("\tPipe Setup Failure\t%z\tsts: %0z", (uint64_t)cc, (uint64_t)sts);}
			if((sts = USBControlTransfer(&pipe, &stp, &DD, sizeof(DD), 1, &Transferred)) != USBStatusSuccess){
				_DebugPrintf("\nControl Transfer Failure\t%z\tsts: %0z", (uint64_t)cc, (uint64_t)sts);}
			_DebugPrintf("\n[%z]:\t{.L: %z, .T: 0x%0z, .Spec: %0z, .Code: {%0z:%0z:%0z}, .E0MaxPck: %z, .ID: {%0z:%0z}, .Release: %0z, .ManIdx: 0x%0z, .PrdIdx: 0x%0z, .DevSerialIdx: 0x%0z, .MaxCfg: %z}", cc, 
				(uint64_t)DD.Len, (uint64_t)DD.Type, (uint64_t)DD.SpecReleaseNumber, (uint64_t)DD.ClassCode, (uint64_t)DD.SubClassCode, (uint64_t)DD.ProtocolCode, (uint64_t)DD.EndPoint0MaxPacketSize, 
				(uint64_t)DD.VendorID, (uint64_t)DD.ProductID, (uint64_t)DD.DeviceReleaseNumber, (uint64_t)DD.ManufacturerStringDescriptorIndex, (uint64_t)DD.ProductStringDescriptorIndex, 
				(uint64_t)DD.DeviceSerialStringDescriptorIndex, (uint64_t)DD.TotalPossibleConfigurations);
		}
	
	
		// uint8_t payload[] = {0x01, 0x02, 0x03};
		// uint32_t sent = 0;
		// USBStatus_e status = PassPacket(&pipe, payload, sizeof(payload), 100, &sent);
		// USBClosePipe(&pipe);
	}

	while(true){;}
	//* Take Over the Page Tables(Virtual Memory)
	//* Initialize a Stack
	//* Enable Hardware Interrupts(STI)
}