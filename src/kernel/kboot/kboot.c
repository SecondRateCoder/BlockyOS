#include "kboot.h"
#include "ASCII.h"
#include "import.h"

#include "kernel/libcrt/hardware/RNG/RNG.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

#include "src/Boot/UEFI/standard.h"
#include "src/Boot/UEFI/tools/tools.h"
#include "src/Boot/UEFI/guid.h"

static __linkersection(.bss) rawenv re;
static __linkersection(.bss) void *vm;
static __linkersection(.bss) xhci_ctrl_t xhci;
static const EFI_GUID ACPI_20 = ACPI_20_TABLE_GUID, ACPI_10 = ACPI_TABLE_GUID;

IDTTable64 __linkersection(.bss) __align(PAGE_SIZE) InterruptTable;
static volatile __linkersection(.bss) __align(PAGE_SIZE) GDTSystemSegmentDescriptor64 GDTTable[(GDTTableDefaultLength / 2)] = {0};
static volatile __linkersection(.bss) __align(PAGE_SIZE) TSS_t tss;

void PrintExecutable(LoadedPeExecutable *exe, uint8_t indent);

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
LocalAPICTimerCallbackDefinition(SimpleFixedTimeOperations){
	if(!PreflushVideoMemory(Ctx, NULL)){_DebugPrintf("\nFailed to Flush VM");	__chalt(true);}	return UINT32_MAX;}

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
	for(uint64_t Ptr = 0; Ptr != UINT64_MAX ;){
		Ptr = (uint64_t)AllocatePages(InvalidPointer, GetTrueRandomRange64(PAGE_SIZE * 16, PAGE_SIZE2 * 16), ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));}
	__halt();
#endif

	void *ACPIBase = NULL;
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
	
	_DebugPrintf("\nInitialising VMA");
	uint64_t Init = InitaliseVMA(bootin->BootVideo.videomemory, &bootin->BootVideo.CurrentVideoMode);
	_DebugPrintf("\tVMA Out: %z", Init);
	if(!Init){_DebugPrintf("\nFailed to Initialise Video Memory");	__chalt(true);}
	__sti();
	
	uint32_t X = 32, Y = 32, W = bootin->BootVideo.CurrentVideoMode.HorizontalResolution, H = bootin->BootVideo.CurrentVideoMode.VerticalResolution;
	vm = AllocateVideoMemory(X, Y, &W, &H, NULL);
	if(!SelectVideoContext(vm, (void **)ASCII, ASCIILength)){_DebugPrintf("\nFailed to Set Video Context");	__chalt(true);}
	
	_DebugPrintf("\nInitialising PCIe Mapping");
	MapPCIeTable(ACPIBase);

	// RSDT_FADT_t *FADT = SearchACPITable("FACP", ACPIBase);
	// ACPIStdHeader_t *SSDTHdr = (ACPIStdHeader_t *)SearchACPITable("SSDT", ACPIBase);
	// ACPIStdHeader_t *DSDTHdr = (ACPIStdHeader_t *)(FADT->X_DSDT? FADT->X_DSDT: FADT->DSDT);
	// AMLStreamID_t SSDTStream = 0, DSDTStream = 0;
	// AMLStatus_e SSDTSts = 0, DSDTSts = 0;
	// if((SSDTSts = AML_StreamLoadTable((const void *)SSDTHdr, SSDTHdr->Length, &SSDTStream)) != AML_OK || 
	// 	(DSDTSts = AML_StreamLoad((const void *)DSDTHdr, DSDTHdr->Length, &DSDTStream)) != AML_OK){
	// 		_DebugPrintf("\nFailed to load SSDT/DSDT AML Byte Stream");}
	// _DebugPrintf("\nDSDT Stream ID: %z(%z)\tSSDT Stream ID: %z(%z)", (uint64_t)DSDTStream, (uint64_t)DSDTSts, (uint64_t)SSDTStream, (uint64_t)SSDTSts);
	
	InitStaticMutex(Mtx);
	GenericMassStorageDeviceConfig_t cfg = (GenericMassStorageDeviceConfig_t){
		.AHCI = {.DeviceEnableBitmask = UINT32_MAX, .Out = {0}, 
		.PortTypePreference = {SATA_SIG_ATA, SATA_SIG_ATAPI, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX}}, 
		.Device = 0, .Device = 0, .DS = (PCIDeviceID_t *)GetStorageDS(0), .Mtx = &Mtx, .NVMe = {.Out = {0}}, .Priviledge = 0};
	if(!cfg.DS){ERRORPrintf(0, EFI_BLUE, 1, "No attached Mass Storage Device");}
	re = OpenRawHandle(&cfg, 512, 0x00);
	conf_fsroot *root = re? fmount(re, *(GUID_t *)&bootin->BootMisc.GUID, *(GUID_t *)&bootin->BootMisc.AGUID): NULL;
	if(!root){ERRORPrintf(UINT32_MAX, GetTrueRandomRange64(UINT16_MAX, UINT64_MAX), 1, "Failed to Mount FRAT Root"); while(true){;}}
	//	BindExecutable assumes that the Input was allocated from us,m from bootin it wasnt, so we need to lowk regenerate the Memory
	{	LoadedPeExecutable **tmpbfr = (LoadedPeExecutable **)mcalloc(__roundupt(bootin->BootMisc.This->NDependencies, 2), sizeof(LoadedPeExecutable *));
		memcpy(tmpbfr, bootin->BootMisc.This->Dependencies, __roundupt(bootin->BootMisc.This->NDependencies, 2) * sizeof(LoadedPeExecutable *));
		bootin->BootMisc.This->Dependencies = tmpbfr;
<<<<<<< Updated upstream
=======
	}	LoadedPeExecutable *driver = BindExecutable(re, root, false, 8, fpath, bootin->BootMisc.This);
	PrintExecutable(bootin->BootMisc.This, 0);
	KSchedulerID_t this = 0;
	AddKShedulableProgram(bootin->BootMisc.This, 1, &this);
	StartKScheduler(0);
	
	if(driver){
		LoadKbdDynImport(driver);
		_DebugPrintf("\nKeyboardInit:\t0x%0z", xhci_scan_ports);
		KeyboardInitFPTR(&xhci);
		_DebugPrintf("\tPost");
>>>>>>> Stashed changes
	}

	LoadedPeExecutable *shellexe = BindExecutable(re, root, false, 8, "SYSD/Shell.exe", bootin->BootMisc.This);
	PrintExecutable(bootin->BootMisc.This, 0);

	// KSchedulerID_t this = 0;
	// AddKShedulableProgram(bootin->BootMisc.This, 1, &this);
	
	char *fpath = xhci_get_driver(KernelUSBDriversFolder, 0x01, 0x03, 0x01, 0, &xhci);
	_DebugPrintf("\nPATH:\t%s", fpath);
	LoadedPeExecutable *kbddriver = fpath? BindExecutable(re, root, false, 8, fpath, bootin->BootMisc.This): NULL;
	if(kbddriver){LoadKbdDynImport(kbddriver);	KeyboardInitFPTR(&xhci);}
	AddTimerEvent(0, UINT32_MAX, 8, false, vm, NULL, (LocalAPICTimerCallback)&SimpleFixedTimeOperations);
	
	KeyPress_t kp = {0};
	char *tmp = NULL;
	uint32_t tmplen = 0;
	ParseComamndString_f shell = (ParseComamndString_f)bootin->BootMisc.Shell->EntryPoint;
	_DebugPrintf("\nShell Entry: 0x%0z", shell);
	while(true){
		if(WaitTillKeyPressFPTR(&kp, UINT64_MAX)){
			if((tmplen % 8) == 0){tmp = mrealloc(tmp, (tmplen + 8) * sizeof(char));}
			tmp[tmplen] = kp.Ascii;
			VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "%c", kp.Ascii);
			if(kp.Ascii == '\n'){tmp[tmplen] = 0;
				ShellCommandErr_t err = shell(tmp);
				VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "[%z]:%s", err.Err, err.Message);}
			tmplen++;
		}
	}

	StartKScheduler(0);
	// fpath = xhci_get_driver(KernelUSBDriversFolder, 0x02, 0x03, 0x01, 0, &xhci);
	// _DebugPrintf("\nPATH:\t%s", fpath);
	// LoadedPeExecutable *mousedriver = fpath? BindExecutable(re, root, false, 8, fpath, bootin->BootMisc.This): NULL;
	// if(mousedriver){LoadMouseDynImport(mousedriver);	MouseInitFPTR(&xhci);}
	// while(true){_DebugPrintf("Mouse:\t%z:%z", absll(GetMouseXFPTR()), absll(GetMouseYFPTR()));}
	while(true){;}
}

void PrintExecutable(LoadedPeExecutable *exe, uint8_t indent){
	_DebugPrintf("\n");
	for(uint8_t cc = 0; cc < indent; ++cc){_DebugPrintf("\t");}
	_DebugPrintf("{.name: %s, .base: 0x%0z, .entry: 0x%0z, .nsections: %z, .ndep: %z}", 
		(uint64_t)exe->Name, (uint64_t)exe->Base, (uint64_t)exe->EntryPoint, (uint64_t)exe->NSections, (uint64_t)exe->NDependencies);
	for(uint32_t cc = 0; cc < exe->NDependencies; ++cc){PrintExecutable(exe->Dependencies[cc], indent + 1);}
}