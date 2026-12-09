#include "AHCI.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/PIT/PIT.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"

static bool AHCIComReset(HBADevicePort_t *P);
static bool AHCIGenerateCommand(const HBADevicePort_t *Port, HBACommandHeader_t *In, bool Write, bool BIST, bool Reset, uint32_t *FIS, uint32_t FISDwords, uint64_t Phys, uint64_t *Bytes);

bool HBAStopCmd(HBADevicePort_t *port){
	port->CommandStatus.Start = false;
	for(uint32_t t = 0; port->CommandStatus.CommandListInProgress; ++t){if(t > 500){return false;}	Sleep(MS, 1);}
	return true;
}
//	Full stop, which also disables FIS receive.
bool HBAStopAll(HBADevicePort_t *port){
	if(!HBAStopCmd(port)){return false;}
	port->CommandStatus.FISReciveEnable = false;
	for(uint32_t t = 0; port->CommandStatus.FISRecieveInProgress; ++t){if(t > 500){return false;}	Sleep(MS, 1);}
	return true;
}
bool HBAStartCmd(HBADevicePort_t *port){
	if(port->CommandStatus.Start && port->CommandStatus.CommandListInProgress){return true;}
	for(uint32_t t = 0; port->CommandStatus.CommandListInProgress; ++t){if(t > 500){return false;}	Sleep(MS, 1);}
	if((port->SATAStatus & 0xF) != 3){return false;}			//	no link
	if(port->TaskFileData.InterfaceBusy || port->TaskFileData.DataTransferRequest){return false;}	//	BSY or DRQ
	port->CommandStatus.FISReciveEnable = true;					//	FRE before ST
	port->CommandStatus.Start = true;
	return true;
}

ISRCallbackDefinition(AHCIHandler){
	_DebugPrintf("\nAHCI Interrupt");
	AHCIInterruptStackHeader_t *Int = (AHCIInterruptStackHeader_t *)Frame->StackHeader;
	//	Take on the Lowest Bits first as they have the Lowest relative Block Count.
	for(uint64_t cc = 0; cc < 64; ++cc){
		if((Int->ActiveTransferBitmap >> cc) & 0x1){
			if(Int->DataMap[cc].Mtx){
				_DebugPrintf("\nAHCI Interrupt Trigger for 0x%0z", cc);	
				{const uint32_t PIS = *(uint32_t *)&Int->DataMap[cc].Port->InterruptStatus;	*((uint32_t *)&Int->DataMap[cc].Port->InterruptStatus) = PIS;}
				UnlockMutex(*Int->DataMap[cc].Mtx);		Int->DataMap[cc] = (AHCIInterrupt_t){0};	Int->ActiveTransferBitmap &= ~(1ULL << cc);}}
	}
	UnlockMutex(Int->AHCIInterruptOccurMutex);
	ISRCallbackReturn;
}

AHCIHandle_t ConfigureAHCIController(PCIDeviceID_t *DS, uint32_t DevEnableBitmask, uint32_t N, uint32_t *PortTypePreference, uint64_t PTPLength){
	uint16_t bus = 0, slot = 0, func = 0, offset = 0;
	PCIDevice_t *Header = NULL;
	PCIePCIGetDevice(DS, N, &bus, &slot, &func, (void **)&Header);
	GatedExecution(Mtx, {
		//	No Header Exists
		if(!Header){_DebugPrintf("\nCouldnt Find AHCI Controller");	GatedReturn(Mtx, (AHCIHandle_t){.Space = NULL});}
		HBAMemorySpace_t *Space = NULL;
		if(Header->HeaderType.Type == PCIGeneralDevice){
			bool Prefetchable = false, MS= false;
			Space = (HBAMemorySpace_t *)PCIReadBAR(DS, &Prefetchable, &MS, N, bus, slot, func, __offsetof(PCIHeader0x0_t, BAR[5]));
			if(!MS){GatedReturn(Mtx, (AHCIHandle_t){NULL});}
			if(!Prefetchable){void *Virt = NULL;	if((Virt = MapPTVirtual((void *)Space)) == InvalidPointer){
				Space = AllocNonMapped((void *)Space, __roundupt(sizeof(HBAMemorySpace_t) + (Space->HostCapability.NumberOfPorts * sizeof(HBADevicePort_t)), PAGE_SIZE) / PAGE_SIZE, 
				ReadWritable | SupervisorMode | PageLevelWriteThroughEnable, 0x00);}else{Space = Virt;}
			}
			if(!Space->HostCapability.SupportsAHCIModeOnly){Space->GlobalHostControl.AHCIEnable = 0x1;}
			//	We let the Integer overflow
			PCIMSICapability_t *MSI = SearchPCICapabilityN(DS, N, bus, slot, func, &offset, PCIMSICapability, 0, 0);
			if(MSI){
				uint8_t _IST = 0, Priv = 0, Vector = 0;	uint16_t Segment = 0;
				AllocateIST(&_IST, &Segment, &Priv);	AllocateInterruptVector(&Vector);
				AHCIInterruptStackHeader_t *IS = (AHCIInterruptStackHeader_t *)mcalloc(1, sizeof(AHCIInterruptStackHeader_t));
				*IS = (AHCIInterruptStackHeader_t){.ActiveTransferBitmap = 0UL, .AHCIInterruptOccurMutex = MutexEnableFlag, .CurrentBlockAverage = 0, 
					.DataMap = {0}, .MS = Space};
				ISRSetCallback(Vector, _IST, IS, GDTCodeSegment, Priv, false, (ISRCallback *)&AHCIHandlerISR);
				Space->GlobalHostControl.InterruptEnable = true;

				MSI->MessageVector.BaseAddressHighVal = 0x0FEEUL;
				MSI->MessageVector.DestinationLAPICID = GetLocalAPICID();
				MSI->MessageVector.DestinationMode = Fixed;
				MSI->MessageVector.MessageVectorHigh = 0;
				MSI->MessageVector.RedirectionHint = false;
				MSI->MessageControl.Enable = true;
				MSI->MessageControl._64BitMessage = true;
				MSI->MessageControl.MultipleMessageCount = PCIMSIMessageVal(1);
				MSI->MessageDisableBitMask = ~DevEnableBitmask;
				MSI->MessagePendingBitMask = 0x0;
				MSI->MessageData.Assert = false;
				MSI->MessageData.DeliveryMode = PhysicalDestination;
				MSI->MessageData.InterruptVector = Vector;
				MSI->MessageData.TriggerMode = EdgeTriggerMode;
				PCIWriteVOIDPTR(DS, N, bus, slot, func, offset, (void *)MSI, sizeof(PCIMSICapability_t) / 4);
			}else{GatedReturn(Mtx, (AHCIHandle_t){.Space = NULL});}

			_DebugPrintf("\nProcessing %z Ports", (uint64_t)Space->HostCapability.NumberOfPorts + 1);
			uint32_t PortIndex = UINT32_MAX, PortPrt = UINT32_MAX;	{
				HBACommandHeader_t *TempCMDVirt = AllocatePages(InvalidPointer, PAGE_SIZE, ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1)), *TempCMDPhys = MapPhysical((void *)TempCMDVirt);
				TempCMDVirt->CommandTableBase = (uint64_t)TempCMDVirt + nKB(1);
				void *_FISVirt = AllocatePages(InvalidPointer, PAGE_SIZE, ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1)), *_FISPhys = MapPhysical(_FISVirt);
				for(uint64_t cc = 0; cc <= Space->HostCapability.NumberOfPorts; ++cc){
					HBADevicePort_t *P = Space->Ports + cc;
					if(((Space->PortImplementedBitmask >> cc) & true) && (P->SATAStatus & 0x7)){
						if(!HBAStopAll(P)){_DebugPrintf("\nPort Stop Fail");	continue;}
						P->CommandListBaseHigh = ((uint64_t)TempCMDPhys >> 32) & UINT32_MAX;P->CommandListBaseLow = (uint64_t)TempCMDPhys & UINT32_MAX;
						P->FISBaseHigh = ((uint64_t)_FISPhys >> 32) & UINT32_MAX;			P->FISBaseLow = (uint64_t)_FISPhys & UINT32_MAX;
						P->SATAError = UINT32_MAX;
						{const uint32_t _Tmp = *(uint32_t* )&P->InterruptStatus;	*(uint32_t* )&P->InterruptStatus = _Tmp;}			// W1C
						if(!AHCIComReset(P)){_DebugPrintf("\nPort Reset Fail");	continue;}
						{*(uint32_t* )&P->CommandStatus |= (1UL << 4);}	// Enable FRE
						for(uint32_t t = 0; (P->TaskFileData.InterfaceBusy || P->TaskFileData.DataTransferRequest) && (t < 1000); ++t){Sleep(MS, 1);}
						if(P->TaskFileData.InterfaceBusy || P->TaskFileData.DataTransferRequest || P->TaskFileData.TransferError){
							_DebugPrintf("\nTransfer Busy/Error: 0b%2z", (uint64_t)P->TaskFileData.Raw);	continue;}
						for(uint64_t cc_ = 0; cc_ < PTPLength; ++cc_){if((PortTypePreference[cc_] == P->Signature) && ((Space->PortImplementedBitmask >> cc) & 0x1)){
							if(cc_ < PortPrt){_DebugPrintf("\nPort Type 0x%0z", P->Signature);	PortPrt = cc_;	PortIndex = cc;	break;}}}
						P->CommandListBaseHigh = UINT32_MAX;P->CommandListBaseLow = UINT32_MAX;
						P->FISBaseHigh = UINT32_MAX;		P->FISBaseLow = UINT32_MAX;
					}
				}
				FreePages((void *)TempCMDVirt);	FreePages((void *)_FISVirt);
				if(PortIndex == UINT32_MAX || PortPrt == UINT32_MAX){_DebugPrintf("\nFailed to get AHCI Port");	GatedReturn(Mtx, (AHCIHandle_t){0});}
			}
			HBADevicePort_t *Device = Space->Ports + PortIndex;
			if(!HBAStopAll(Device)){GatedReturn(Mtx, (AHCIHandle_t){0});}

			//	True INIT
			{*(uint32_t* )&Device->CommandStatus &= ~(1UL << 4);}	// Disable FRE
			const uint64_t Bytes = (Space->HostCapability.NumberOfCommandSlots + 1) * (nKB(2) + __roundup(UINT16_MAX * sizeof(HBAPRDEntry_t), nKB(1)));
			const void *Bfr = AllocatePages(InvalidPointer, Bytes, ReadWritable | SupervisorMode | PageLevelWriteThroughEnable | (Prefetchable? PageLevelCacheEnable: 0), 0x00, TypeMask1, sizeof(TypeMask1)), *BfrPhys = MapPhysical((void *)Bfr);
			for(uint64_t cc = 0; cc <= Space->HostCapability.NumberOfCommandSlots; ++cc){
				((HBACommandHeader_t *)Bfr)[cc].CommandTableBase = (uint64_t)BfrPhys + nKB(1) + ((nKB(2) + __roundup(UINT16_MAX * sizeof(HBAPRDEntry_t), nKB(1))) * cc);}
			Device->CommandIssue = 0;
			Device->CommandListBaseHigh = ((uint64_t)BfrPhys >> 32) & UINT32_MAX;
			Device->CommandListBaseLow = (uint64_t)BfrPhys & UINT32_MAX;
			Device->FISBaseHigh = ((((uint64_t)BfrPhys + Bytes) - nKB(1)) >> 32) & UINT32_MAX;
			Device->FISBaseLow = (((uint64_t)BfrPhys + Bytes) - nKB(1)) & UINT32_MAX;
			{*(uint32_t* )&Device->InterruptEnable = UINT32_MAX;	*(uint32_t* )&Device->InterruptStatus = UINT32_MAX;	Device->SATAError = UINT32_MAX;}
			{*(uint32_t* )&Device->CommandStatus |= (1UL << 4);}	// Enable FRE
			for(uint32_t t = 0; t < 1000; ++t){if(!(Device->TaskFileData.Raw & (ATA_DEV_BUSY | ATA_DEV_DRQ))){break;}	Sleep(MS, 1);}
			if(!HBAStartCmd(Device)){GatedReturn(Mtx, (AHCIHandle_t){0});}

			char *t = NULL;
			switch(Device->Signature){
				case SATA_SIG_ATA:	{t = "ATA";		break;}
				case SATA_SIG_ATAPI:{t = "ATAPI";	break;}
				case SATA_SIG_SEMB:	{t = "SEMP";	break;}
				case SATA_SIG_PM:	{t = "PM";		break;}
				default:			{_DebugPrintf("\nUnknown Port %z: Sig:%z", PortIndex, (uint64_t)Device->Signature);	PortIndex++;	GatedReturn(Mtx, (AHCIHandle_t){.Port = NULL, .Space = NULL});}
			}
			_DebugPrintf("\nPort[%z]:\t{CL:[%z:%z], FIS: [%z:%z], IS: 0b%2z, IE: %z, CSTs: 0b%2z, TFD: 0b%2z, Sig: 0x%0z(%s), Sts: 0x%0z, Ctrl: 0x%0z, Err: 0x%0z, Actv: 0x%0z, CIS: 0x%0z, Ntf: 0x%0z, FISBSC:  0x%0z: Vndr: {%z:%z:%z:%z}}", 
				(uint64_t)PortIndex, (uint64_t)Device->CommandListBaseHigh, (uint64_t)Device->CommandListBaseLow, (uint64_t)Device->FISBaseHigh, (uint64_t)Device->FISBaseLow, (uint64_t)*(uint32_t *)&Device->InterruptStatus, 
				(uint64_t)*(uint32_t *)&Device->InterruptEnable, (uint64_t)*(uint32_t *)&Device->CommandStatus, (uint64_t)*(uint32_t *)&Device->TaskFileData, (uint64_t)Device->Signature, t, (uint64_t)Device->SATAStatus, 
				(uint64_t)Device->SATAControl, (uint64_t)Device->SATAError, (uint64_t)Device->SATAActive, (uint64_t)Device->CommandIssue, (uint64_t)Device->SATANotification, (uint64_t)Device->FISBaseSwitchControl, (uint64_t)Device->Vendor[0], 
				(uint64_t)Device->Vendor[1], (uint64_t)Device->Vendor[2], (uint64_t)Device->Vendor[3]);
			GatedReturn(Mtx, (AHCIHandle_t){.Space = Space, .Port = Device});
		}else{_DebugPrintf("\nNon-Device PCI(e) Device");}
	});
}

static uint32_t AHCIBuildPRDT(HBAPRDEntry_t *T, uint32_t Max, uint64_t Virt, uint64_t Bytes){
	uint32_t N = 0;	uint64_t CurPhys = 0, Len = 0;
	while(Bytes){
		const uint64_t Chunk = __min((uint64_t)PAGE_SIZE - (Virt & (PAGE_SIZE - 1)), Bytes), 
						Phys = (uint64_t)MapPhysical((void *)Virt);
		if(N && ((CurPhys + Len) == Phys) && ((Len + Chunk) <= nMB(4))){Len += Chunk;}else{
			if(N){T[N - 1].DWORD3.DataByteCount = Len - 1;}
			if(N >= Max){return 0;}
			T[N] = (HBAPRDEntry_t){.DataBaseHigh = (uint32_t)(Phys >> 32), .DataBaseLow = (uint32_t)Phys};
			CurPhys = Phys;	Len = Chunk;	++N;
		}
		Virt += Chunk;	Bytes -= Chunk;
	}
	if(N){T[N - 1].DWORD3.DataByteCount = Len - 1;	T[N - 1].DWORD3.CompletionInterruptEnable = 1;}
	for(uint64_t cc = 0; cc < N; ++cc){_DebugPrintf("\n\tPRDT[%z]:\t{0x%0z-0x%0z}", (uint64_t)cc, 
		((uint64_t)T[cc].DataBaseHigh << 32) + T[cc].DataBaseLow, 
		((uint64_t)T[cc].DataBaseHigh << 32) + T[cc].DataBaseLow + T[cc].DWORD3.DataByteCount);}
	return N;
}
static bool AHCIGenerateCommand(const HBADevicePort_t *Port, HBACommandHeader_t *In, bool Write, bool BIST, bool Reset, uint32_t *FIS, uint32_t FISDwords, uint64_t Virt, uint64_t *Bytes){
	const AHCIH2D_t *H2DFIS = FIS && FISDwords? (const AHCIH2D_t *)FIS: NULL;
	const bool PacketCommand = (H2DFIS && H2DFIS->DWORD0.Command == OPTICAL_PACKET) || (Port && Port->Signature == SATA_SIG_ATAPI);
	// {//	Make sure the Inputted Virt lies on a Page's Start, and not within it.
	// 	const PageCoordinate _PC = U64ToPageCoordinate(Virt);
	// 	QuickPageWalk(_PC, Page){
	// 		switch(PageLvl){
	// 			case 3:	{if(Virt & BitMask(PAGE_SHIFT3)){_DebugPrintf("\nL3 Page Alignment Issue");	return false;}	break;}
	// 			case 2:	{if(Virt & BitMask(PAGE_SHIFT2)){_DebugPrintf("\nL2 Page Alignment Issue");	return false;}	break;}
	// 			case 1:	{if(Virt & BitMask(PAGE_SHIFT)){_DebugPrintf("\nL1 Page Alignment Issue");	return false;}	break;}
	// 			default:{_DebugPrintf("\nNon-Mapped Virtual");	return false;}
	// 		}
	// 	}
	// }
	_DebugPrintf("\nGenerating AHCI Command:\t{W: %z, BIST: %z, R: %z, FIS: 0x%0z, FISL(DW): %z, V: 0x%0z, Bytes: 0x%0z(%z)}", 
		(uint64_t)Write, (uint64_t)BIST, (uint64_t)Reset, FIS, (uint64_t)FISDwords, Virt, Bytes, Bytes? *Bytes: 0ULL);
	In->ATAPIbit = PacketCommand;
	In->PRDTableLength = 0;
	In->WriteFlag = Write;
	In->PRDTableByteCount = 0;
	In->BIST = BIST;
	In->PortMultiplier = 0;
	In->Reset = Reset;

	HBASubCommandDescriptor_t *SubCmd = (HBASubCommandDescriptor_t *)MapVirtual((void *)In->CommandTableBase);
	if(!SubCmd || SubCmd == InvalidPointer){_DebugPrintf("\tNo SubCmd"); return false;}

	// Every command start is a fresh, deterministic command table.
	memset(SubCmd, 0, sizeof(HBASubCommandDescriptor_t));
	if(FIS && FISDwords){memcpy(SubCmd->CommandFISStruct, FIS, __min(FISDwords * 4, (uint32_t)sizeof(SubCmd->CommandFISStruct)));}

	if(PacketCommand){
		AHCIH2D_t *PacketFIS = (AHCIH2D_t *)SubCmd->CommandFISStruct;
		PacketFIS->DWORD0.Type = AHCIH2D_FIS;
		PacketFIS->DWORD0.CommandOrControl = 1;
		PacketFIS->DWORD0.Command = OPTICAL_PACKET;
		uint8_t *CDB = SubCmd->ATAPICommand;
		const UsableDiskCommand_e ATACommand = H2DFIS? H2DFIS->DWORD0.Command: IDENTIFY_DEVICE;
		const uint16_t BlockCount = H2DFIS ? H2DFIS->DWORD3.Count : 0;

		switch(ATACommand){
			case READ_DMA_EXT:
			case READ_FPDMA_QUEUED:
				CDB[0] = 0x88; // READ(16)
				CDB[2] = H2DFIS->DWORD2.LBA5;
				CDB[3] = H2DFIS->DWORD2.LBA4;
				CDB[4] = H2DFIS->DWORD2.LBA3;
				CDB[5] = H2DFIS->DWORD1.LBA2;
				CDB[6] = H2DFIS->DWORD1.LBA1;
				CDB[7] = H2DFIS->DWORD1.LBA0;
				CDB[10] = (uint8_t)((BlockCount >> 24) & 0xFF);
				CDB[11] = (uint8_t)((BlockCount >> 16) & 0xFF);
				CDB[12] = (uint8_t)((BlockCount >> 8) & 0xFF);
				CDB[13] = (uint8_t)(BlockCount & 0xFF);
				break;
			case WRITE_DMA_EXT:
			case WRITE_FPDMA_QUEUED:
				CDB[0] = 0x8A; // WRITE(16)
				CDB[2] = H2DFIS->DWORD2.LBA5;
				CDB[3] = H2DFIS->DWORD2.LBA4;
				CDB[4] = H2DFIS->DWORD2.LBA3;
				CDB[5] = H2DFIS->DWORD1.LBA2;
				CDB[6] = H2DFIS->DWORD1.LBA1;
				CDB[7] = H2DFIS->DWORD1.LBA0;
				CDB[10] = (uint8_t)((BlockCount >> 24) & 0xFF);
				CDB[11] = (uint8_t)((BlockCount >> 16) & 0xFF);
				CDB[12] = (uint8_t)((BlockCount >> 8) & 0xFF);
				CDB[13] = (uint8_t)(BlockCount & 0xFF);
				break;
			case IDENTIFY_DEVICE:
				CDB[0] = 0x12; // INQUIRY
				CDB[4] = 36;
				break;
			case FLUSH_CACHE:
			case FLUSH_CACHE_EXT:
				CDB[0] = 0x35; // SYNCHRONIZE CACHE(10)
				break;
			default: if(Port->Signature == SATA_SIG_ATAPI){_DebugPrintf("\tInvalid ATAPI Command"); return false;}
		}

		const uint16_t TransferBytes = Bytes? (uint16_t)__min(*Bytes, (uint64_t)UINT16_MAX) : 0;
		PacketFIS->DWORD0.FeatureLow = (uint8_t)(TransferBytes & 0xFF);
		PacketFIS->DWORD2.FeatureHigh = (uint8_t)((TransferBytes >> 8) & 0xFF);
		In->CommandFISDWORDLength = sizeof(AHCIH2D_t) / 4;
	}else{In->CommandFISDWORDLength = FISDwords;}

	// _DebugPrintf("\nCMD.FIS{");
	// for(uint64_t cc = 0; cc < FISDwords; ++cc){_DebugPrintf("%0z ", (uint64_t)FIS[cc]);}
	// _DebugPrintf(", ATAPI: {%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z:%0z}", SubCmd->ATAPICommand[0], SubCmd->ATAPICommand[1], SubCmd->ATAPICommand[2], 
	// 	SubCmd->ATAPICommand[3], SubCmd->ATAPICommand[4], SubCmd->ATAPICommand[5], SubCmd->ATAPICommand[6], SubCmd->ATAPICommand[7], SubCmd->ATAPICommand[8], SubCmd->ATAPICommand[9], 
	// 	SubCmd->ATAPICommand[10], SubCmd->ATAPICommand[11], SubCmd->ATAPICommand[12], SubCmd->ATAPICommand[13], SubCmd->ATAPICommand[14], SubCmd->ATAPICommand[15]);
	if(Bytes){
		In->PRDTableLength = AHCIBuildPRDT(SubCmd->Table, UINT16_MAX, Virt, __min(*Bytes, UINT16_MAX * nMB(4)));
		if(!In->PRDTableLength){return false;}else{*Bytes -= __min(*Bytes, (uint64_t)UINT16_MAX * nMB(4));}
	}
	if(Bytes && *Bytes && !In->PRDTableLength){In->CommandFISDWORDLength = 0;	return false;}
	if(In->PRDTableLength){SubCmd->Table[In->PRDTableLength - 1].DWORD3.CompletionInterruptEnable = 1;}
	In->PRDTableByteCount = 0;
	return true;
}

bool AHCIAllocateCommandHeader(const HBAMemorySpace_t *MS, const HBADevicePort_t *Port, HBACommandHeader_t **Out){
	if(Out && Port && MS){
		const HBACommandHeader_t *Tab = MapVirtual((void *)(((uint64_t)Port->CommandListBaseHigh << 32) + Port->CommandListBaseLow));
		for(uint32_t cc = 0; cc <= MS->HostCapability.NumberOfCommandSlots; ++cc){
			if(Tab == InvalidPointer){_DebugPrintf("\nUnmapped Command Header");	continue;}
			if((((Port->CommandIssue | Port->SATAActive) >> cc) & 0x1) || Tab[cc].CommandFISDWORDLength){continue;}else{
				*Out = (HBACommandHeader_t *)Tab + cc;	return true;}
		}
	}
	return false;
}
bool AHCIReleaseCommandHeader(HBACommandHeader_t *In){
	In->CommandFISDWORDLength = 0;
	memset(MapVirtual((void *)In->CommandTableBase), 0, (UINT16_MAX * sizeof(HBAPRDEntry_t)) + sizeof(HBASubCommandDescriptor_t));
	return true;
}

static bool AHCIComReset(HBADevicePort_t *P){
	HBAStopAll(P);
	P->SATAControl = (P->SATAControl & ~0xFu) | 1;	//	DET=1
	Sleep(MS, 2);
	P->SATAControl &= ~0xFu;
	P->SATAError = UINT32_MAX;
	{uint32_t _Tmp = *(uint32_t *)&P->InterruptStatus;	*(uint32_t *)&P->InterruptStatus = _Tmp;}
	for(uint32_t t = 0; t < 1000000; ++t){if((P->SATAStatus & 0xF) == 3){
		P->SATAError = UINT32_MAX;	*(uint32_t *)&P->InterruptStatus = UINT32_MAX;	return true;}}
	return false;
}
void AHCISpinPort(HBAMemorySpace_t *MS, HBADevicePort_t *Port, HBACommandHeader_t *Cmd, bool Stop, CommonMutex_t *SpinnableMtx){
	_DebugPrintf("\nSpinning AHCI Port");
	if(!HBAStartCmd(Port)){_DebugPrintf("\nFailed to Start");	return;}
	if(AHCITriggerCommand(MS, Port, Cmd)){
		if(SpinnableMtx){_DebugPrintf("\nUsing AHCI Interrupt");	MutexPoll(*SpinnableMtx);}else{
			const uint32_t Index = ((uint64_t)MapPhysical((void *)Cmd) - (((uint64_t)Port->CommandListBaseHigh << 32) + Port->CommandListBaseLow)) / sizeof(HBACommandHeader_t);
			while((Port->CommandIssue >> Index) & true){_DebugPrintf(".");	Sleep(NS, 50);
				if(Port->InterruptStatus.TaskFileErrorStatus || Port->TaskFileData.TransferError){
					_DebugPrintf("\nTask File Error:\t0b%2z", Port->TaskFileData.Raw);	break;}
			}}
		if(Stop){HBAStopCmd(Port);}
		Cmd->CommandFISDWORDLength = 0;
	}else{_DebugPrintf("\nTrigger Fail");}
}
//*	Initialises a Mutex to be usable as a Gate.
void AHCIInitSpinnableMutex(uint64_t BlockCount, CommonMutex_t *Mtx, HBADevicePort_t *Port){
	uint8_t Vctr = 0;
	_DebugPrintf("\nInitialising Spinnable Mutex");
	QueryVectorByCallback(&Vctr, (ISRCallback *)&AHCIHandlerISR);
	AHCIInterruptStackHeader_t *Int = ISRGetStackHeader(Vctr);
	{GatedExecution(_Mtx, {
		Int->CurrentBlockAverage = ((Int->CurrentBlockAverage * 63) + BlockCount) / 64;
		if(!Int->CurrentBlockAverage){Int->CurrentBlockAverage = BlockCount;}
	});}
	uint8_t Index = BlockCount > Int->CurrentBlockAverage? (BlockCount / Int->CurrentBlockAverage): 1;
	if(Index >= 64){Index = (Index % 32) + 32;}
	GatedExecution(_Mtx, {
		while((Int->ActiveTransferBitmap >> Index) & 0x1){LockMutex(Int->AHCIInterruptOccurMutex);	__sti();	MutexPoll(Int->AHCIInterruptOccurMutex);}
		LockMutex(*Mtx);
		Int->DataMap[Index] = (AHCIInterrupt_t){.Mtx = Mtx, .Port = Port, .Blocks = BlockCount};
		Int->ActiveTransferBitmap |= (1ULL << Index);
	});
}

bool __noinline AHCITriggerCommand(HBAMemorySpace_t *MS, HBADevicePort_t *Port, const HBACommandHeader_t *Cmd){
	const uint32_t Index = ((uint64_t)MapPhysical((void *)Cmd) - (((uint64_t)Port->CommandListBaseHigh << 32) + Port->CommandListBaseLow)) / sizeof(HBACommandHeader_t);
	if(Index <= MS->HostCapability.NumberOfCommandSlots){Port->CommandIssue |= (0x1ULL << Index);	return true;}else{
		_DebugPrintf("\nInvalid Index: %z:0x%0z:0x%0z", (uint64_t)Index, MapPhysical((void *)Cmd), (((uint64_t)Port->CommandListBaseHigh << 32) + Port->CommandListBaseLow));}
	return false;
}

HBACommandHeader_t *__noinline AHCIPostBIST(HBAMemorySpace_t *MS, HBADevicePort_t *Port){
	AHCIBidirectionalBist_t FIS = {.DWORD0 = {.Type = AHCIBidirectionalBootInfoSelfTest_FIS, .PortMultiplier = 0, .BistFlags = 0}};
	_DebugPrintf("\nBIST");
	HBACommandHeader_t *CMD = NULL;
	if(AHCIAllocateCommandHeader(MS, Port, &CMD)){
		return AHCIGenerateCommand(Port, CMD, true, true, false, (uint32_t *)&FIS, sizeof(FIS) / 4, 0, NULL)? CMD: NULL;
	}else{_DebugPrintf("\tBIST CMD Allocation Fail");}
	return NULL;
}
void __noinline AHCIPostReset(HBAMemorySpace_t *MS, HBADevicePort_t *Port){
	AHCIH2D_t FIS = {
		.DWORD0 = {.Type = AHCIH2D_FIS, .Command = 0, .CommandOrControl = 0, .FeatureLow = 0, .PortMultiplier = 0}, 
		.DWORD1 = {.Device = 0, .LBA0 = 0, .LBA1 = 0, .LBA2 = 0}, 
		.DWORD2 = {.FeatureHigh = 0, .LBA3 = 0, .LBA4 = 0, .LBA5 = 0}, 
		.DWORD3 = {.Control = 0x04, .Count = 0, .IsochronousCommandCompletion = 0}
	};
	HBACommandHeader_t *CMD = NULL;
	_DebugPrintf("\nRESET");
	if(AHCIAllocateCommandHeader(MS, Port, &CMD)){
		if(AHCIGenerateCommand(Port, CMD, true, false, true, (uint32_t *)&FIS, sizeof(FIS) / 4, 0, NULL)){
			AHCISpinPort(MS, Port, CMD, true, NULL);	Sleep(MS, 5);
			FIS.DWORD3.Control = 0x00;
			if(AHCIGenerateCommand(Port, CMD, true, false, true, (uint32_t *)&FIS, sizeof(FIS) / 4, 0, NULL)){AHCISpinPort(MS, Port, CMD, true, NULL);	return;}
		}
	}else{_DebugPrintf("\tRESET CMD Allocation Fail");}
	return;
}

HBACommandHeader_t *AHCIPostIdentify(HBAMemorySpace_t *MS, HBADevicePort_t *Port, ATAIdentifyData_t *Out){
	AHCIH2D_t FIS = {
		.DWORD0 = {.Type = AHCIH2D_FIS, .Command = IDENTIFY_DEVICE, .CommandOrControl = 1, .FeatureLow = 0, .PortMultiplier = 0}, 
		.DWORD1 = {.Device = 0, .LBA0 = 0, .LBA1 = 0, .LBA2 = 0}, 
		.DWORD2 = {.FeatureHigh = 0, .LBA3 = 0, .LBA4 = 0, .LBA5 = 0}, 
		.DWORD3 = {.Control = 0, .Count = 0, .IsochronousCommandCompletion = 0}
	};
	HBACommandHeader_t *CMD = NULL;
	_DebugPrintf("\nIDENTIFY to 0x%0z", Out);
	if(AHCIAllocateCommandHeader(MS, Port, &CMD)){
		uint64_t Bytes = sizeof(ATAIdentifyData_t);
		return AHCIGenerateCommand(Port, CMD, false, false, false, (uint32_t *)&FIS, sizeof(FIS) / 4, (uint64_t)Out, &Bytes)? CMD: NULL;
	}else{_DebugPrintf("\tIDENTIFY CMD Allocation Fail");}
	return NULL;
}

//	Identity Mapping goes on L2 Pages. We NEED a 2MB Alignment
static __linkersection(.bss) struct{union{ATAIdentifyData_t ATA;	ATAPIIdentify_t ATAPI;};	uint32_t IsATA; uint8_t _Align[PAGE_SIZE - 516];} *IDCache;
uint64_t AHCIPortLBS(HBAMemorySpace_t *MS, HBADevicePort_t *Port){
	const uint32_t N = ((uint64_t)Port - (uint64_t)MS->Ports) / sizeof(HBADevicePort_t);
	if(!IDCache){IDCache = AllocatePages(InvalidPointer, sizeof(*IDCache) * AHCIMaxPorts, ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));}
	if(!IDCache[N].ATA.current_capacity_sectors){
		HBACommandHeader_t *_HBA = AHCIPostIdentify(MS, Port, &IDCache[N].ATA);
		if(_HBA){AHCISpinPort(MS, Port, _HBA, false, NULL);}
		IDCache[N].IsATA = (Port->Signature != SATA_SIG_ATAPI);}
	const uint16_t SectorInfo = IDCache[N].IsATA? IDCache[N].ATA.physical_logical_sector_size: 0;
	if((SectorInfo & 0xC000) == 0x4000 && (SectorInfo & 0x1000) && IDCache[N].ATA.logical_sector_size_words){
		_DebugPrintf("\t\tLSB:\t0x%0z", IDCache[N].ATA.logical_sector_size_words * 2);
		return (uint64_t)IDCache[N].ATA.logical_sector_size_words * 2;}
	return 512;
}
HBACommandHeader_t **AHCIPostRead(HBAMemorySpace_t *MS, HBADevicePort_t *Port, uint64_t Address, uint64_t Virtual, uint64_t DWords, uint32_t *TabCnt){
	const uint64_t SectorSize = AHCIPortLBS(MS, Port);
	if(((DWords * 4) % SectorSize) != 0 || Address % SectorSize){return NULL;}
	_DebugPrintf("\nREAD from 0x%0z of %z to VA: 0x%0z", Address, DWords, Virtual);
	DWords *= 4;	DWords = __roundupt(DWords, SectorSize);
	HBACommandHeader_t **Out = NULL;
	while(DWords){
		Out = (HBACommandHeader_t **)mrealloc(Out, sizeof(HBACommandHeader_t *) * (*TabCnt + 1));
		const uint64_t SectorCount = __min(DWords / SectorSize, (uint64_t)UINT16_MAX), 
						ChunkBytes = SectorCount * SectorSize;
		uint64_t LBA = Address / SectorSize, _Bytes = ChunkBytes;
		AHCIH2D_t FIS = {
			.DWORD0 = {.Type = AHCIH2D_FIS, .Command = READ_DMA_EXT, .CommandOrControl = 1, .FeatureLow = 0, .PortMultiplier = 0}, 
			.DWORD1 = {.Device = 1<<6, .LBA0 = LBA & UINT8_MAX, .LBA1 = (LBA >> 8) & UINT8_MAX, .LBA2 = (LBA >> 16) & UINT8_MAX}, 
			.DWORD2 = {.FeatureHigh = 0, .LBA3 = (LBA >> 24) & UINT8_MAX, .LBA4 = (LBA >> 32) & UINT8_MAX, .LBA5 = (LBA >> 40) & UINT8_MAX}, 
			.DWORD3 = {.Control = 0, .Count = (uint16_t)SectorCount, .IsochronousCommandCompletion = 0}
		};
		if(AHCIAllocateCommandHeader(MS, Port, Out + *TabCnt)){
			if(!AHCIGenerateCommand(Port, Out[*TabCnt], false, false, false, (uint32_t *)&FIS, sizeof(FIS) / 4, (uint64_t)Virtual, &_Bytes)){
				while(*TabCnt && (*TabCnt)--){AHCIReleaseCommandHeader(Out[*TabCnt]);}	mfree(Out);	return NULL;}
		}else{_DebugPrintf("\nREAD CMD Allocation Fail");	return Out;}
		const uint64_t PostedBytes = ChunkBytes - _Bytes;
		Address += PostedBytes;
		Virtual += PostedBytes;
		DWords -= PostedBytes;
		(*TabCnt)++;
	}
	_DebugPrintf("\tPosted READ");
	return Out;
}

HBACommandHeader_t **AHCIPostWrite(HBAMemorySpace_t *MS, HBADevicePort_t *Port, uint64_t Address, uint64_t Virtual, uint64_t DWords, uint32_t *TabCnt){
	const uint64_t SectorSize = AHCIPortLBS(MS, Port);
	if(((DWords * 4) % SectorSize) != 0 || Address % SectorSize){return NULL;}
	_DebugPrintf("\nWRITE to 0x%0z of %z to VA: 0x%0z", Address, DWords, Virtual);
	DWords *= 4;	DWords = __roundupt(DWords, SectorSize);
	HBACommandHeader_t **Out = NULL;
	while(DWords){
		Out = (HBACommandHeader_t **)mrealloc(Out, sizeof(HBACommandHeader_t *) * (*TabCnt + 1));
		const uint64_t SectorCount = __min(DWords / SectorSize, (uint64_t)UINT16_MAX), ChunkBytes = SectorCount * SectorSize;
		uint64_t LBA = Address / SectorSize, _Bytes = ChunkBytes;
		AHCIH2D_t FIS = {
			.DWORD0 = {.Type = AHCIH2D_FIS, .Command = WRITE_DMA_EXT, .CommandOrControl = 1, .FeatureLow = 0, .PortMultiplier = 0}, 
			.DWORD1 = {.Device = 1<<6, .LBA0 = LBA & UINT8_MAX, .LBA1 = (LBA >> 8) & UINT8_MAX, .LBA2 = (LBA >> 16) & UINT8_MAX}, 
			.DWORD2 = {.FeatureHigh = 0, .LBA3 = (LBA >> 24) & UINT8_MAX, .LBA4 = (LBA >> 32) & UINT8_MAX, .LBA5 = (LBA >> 40) & UINT8_MAX}, 
			.DWORD3 = {.Control = 0, .Count = (uint16_t)SectorCount, .IsochronousCommandCompletion = 0}
		};
		if(AHCIAllocateCommandHeader(MS, Port, Out + *TabCnt)){
			if(!AHCIGenerateCommand(Port, Out[*TabCnt], true, false, false, (uint32_t *)&FIS, sizeof(FIS) / 4, (uint64_t)Virtual, &_Bytes)){
				while(*TabCnt && (*TabCnt)--){AHCIReleaseCommandHeader(Out[*TabCnt]);}	mfree(Out);	return NULL;}
		}else{_DebugPrintf("\nWrite CMD Allocation Fail");	return Out;}
		const uint64_t PostedBytes = ChunkBytes - _Bytes;
		Address += PostedBytes;
		Virtual += PostedBytes;
		DWords -= PostedBytes;
		(*TabCnt)++;
	}
	_DebugPrintf("\tPosted WRITE");
	return Out;
}