#include "controllers/AHCI.h"
#include "controllers/NVMe.h"
#include "service.h"

const PCIDeviceID_t SupportedIODevices[] = {
	//	PDD_MassStorage_SATA_AHCI
	{0x00, 0x01, 0x06, 0x01}, 
	//	PDD_MassStorage_ATA_SingleDMA
	{0x00, 0x20, 0x05, 0x01}, 
	//	PDD_MassStorage_ATA_ChainedDMA
	{0x00, 0x30, 0x05, 0x01}, 
	//	PDD_MassStorage_SATA_Vendor
	{0x00, 0x00, 0x06, 0x01}, 
	//	PDD_MassStorage_SATA_SerialBus
	{0x00, 0x02, 0x06, 0x01}, 
	//	PDD_MassStorage_SAS
	{0x00, 0x00, 0x07, 0x01}, 
	//	PDD_MassStorage_SAS_SerialBus
	{0x00, 0x01, 0x07, 0x01}, 
	// GetPCIstruct(MassStorage_NVMe_NVMHCI), 
	{0x00, 0x01, 0x08, 0x01}, 
	// GetPCIstruct(MassStorage_NVMe_Express), 
	{0x00, 0x02, 0x08, 0x01}, 
	// GetPCIstruct(MassStorage_NVMe_Other), 
	{0x00, 0x80, 0x08, 0x01}
};
const uint8_t TotalSupportedIODevices = sizeof(SupportedIODevices) / sizeof(PCIDeviceID_t);

//*	Look for a Nth Connected and Discoverable Storage PCIeDeviceSpecifier
const PCIDeviceID_t *GetStorageDS(uint32_t enc){
	for(uint64_t cc = 0; cc < TotalSupportedIODevices; ++cc){
		uint16_t bus = 0, slot = 0, func;
		_DebugPrintf("\nQuerying {%z:%z:%z}", (uint64_t)SupportedIODevices[cc].ProgIF, (uint64_t)SupportedIODevices[cc].SubClass, (uint64_t)SupportedIODevices[cc].ClassCode);
		void *bse = NULL;
		if(PCIePCIGetDevice(SupportedIODevices + cc, enc, &bus, &slot, &func, &bse) && bse){return (SupportedIODevices + cc);}else 
		if(PCIGetDevice(SupportedIODevices + cc, enc, &bus, &slot, &func)){return (SupportedIODevices + cc);}
	}
	return NULL;
}

static bool CheckAHCI(PCIDeviceID_t *ds){for(uint8_t cc = 0; cc < 7; ++cc){if(CmpDID(SupportedIODevices[cc], *ds)){return true;}}	return false;}
static bool CheckNVMe(PCIDeviceID_t *ds){for(uint8_t cc = 7; cc < 10; ++cc){if(CmpDID(SupportedIODevices[cc], *ds)){return true;}}	return false;}
static bool CheckATAPI(PCIDeviceID_t *ds){for(uint8_t cc = 10; cc < TotalSupportedIODevices; ++cc){if(CmpDID(SupportedIODevices[cc], *ds)){return true;}}	return false;}

void *GetMassStorageHandle(GenericMassStorageDeviceConfig_t *config){
	uint16_t bus, slot, func;
	//	We initialise an ATA Device
	//	But since ATA has no Init, we js return InvalidPointer64.
	if(CheckAHCI(config->DS)){
		_DebugPrintf("\nGetting AHCI Controller");
		config->AHCI.Out = ConfigureAHCIController(config->DS, config->AHCI.DeviceEnableBitmask, config->Device, config->AHCI.PortTypePreference, ARRSIZE(config->AHCI.PortTypePreference));
		return &(config->AHCI.Out);
	}else if(CheckNVMe(config->DS)){
		_DebugPrintf("\nGetting NVMe Controller");
		config->NVMe.Out = ConfigureNVMeController(config->DS, config->Device, config->Priviledge);
		return &(config->NVMe.Out);
	}
	_DebugPrintf("\nNo Controller");
	return NULL;
}

uint64_t GetMassStorageLogicalBlockSize(void *Handle, PCIDeviceID_t *Device, CommonMutex_t *Mtx){
	if(CheckAHCI(Device)){
		return AHCIPortLBS(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port);
	}else if(CheckNVMe(Device)){
		NVMeIdentifyNamespaceData_t *IDN = NVMePollNamespace(Handle, Mtx);
		//	We acc need to process the Returned Data so we need to Poll the Mutex.
		MutexPoll(*Mtx);
		uint32_t SS = (1U << IDN->LBAF[IDN->ActiveLBAFormat].LBADataSize);
		mfree(IDN);		return SS;
	}
	return 0;
}

bool GetMassStorageData(void *Handle, PCIDeviceID_t *Device, 
	uint64_t Queue, uint64_t Position, uint64_t Bytes, void *Data, CommonMutex_t *Mtx
){
	if(CheckAHCI(Device)){
		uint32_t TabCnt = 0;
		HBACommandHeader_t **Tab = AHCIPostRead(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Position, (uint64_t)Data, Bytes / 4, &TabCnt);
		while(TabCnt--){
			AHCITriggerCommand(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Tab[TabCnt]);
			//	Temporarily js Spin the Port instead of using the Mutex; both will have us waiting anyways.
			if(Mtx){AHCISpinPort(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Tab[TabCnt], false, NULL);}
		}
		if(Tab){mfree(Tab);}
		return true;
	}else if(CheckNVMe(Device)){return (void *)NVMeIOReadBytes(Handle, (Queue >> 32) & UINT32_MAX, Queue & UINT32_MAX, Position, Bytes, Data, Mtx);}
	return false;
}

bool StoreMassStorageData(void *Handle, PCIDeviceID_t *Device, 
	uint64_t Queue, uint64_t Position, uint64_t Bytes, const void *Data, CommonMutex_t *Mtx
){
	if(CheckAHCI(Device)){
		uint32_t TabCnt = 0;
		HBACommandHeader_t **Tab = AHCIPostWrite(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Position, (uint64_t)Data, Bytes / 4, &TabCnt);
		while(TabCnt--){
			AHCITriggerCommand(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Tab[TabCnt]);
			//	Temporarily js Spin the Port instead of using the Mutex; both will have us waiting anyways.
			if(Mtx){AHCISpinPort(((AHCIHandle_t *)Handle)->Space, ((AHCIHandle_t *)Handle)->Port, Tab[TabCnt], false, NULL);}
		}
		if(Tab){mfree(Tab);}
		return true;
	}else if(CheckNVMe(Device)){return (void *)NVMeIOWriteBytes(Handle, (Queue >> 32) & UINT32_MAX, Queue & UINT32_MAX, Position, Bytes, Data, Mtx);}
	return false;
}

rawenv OpenRawHandle(GenericMassStorageDeviceConfig_t *cfg, uint32_t BlockSize, LBA Partition){
	_DebugPrintf("\nSearching for PCI Device:\t{%0z:%0z:%0z}", (uint64_t)cfg->DS->ProgIF, (uint64_t)cfg->DS->SubClass, (uint64_t)cfg->DS->ClassCode);
	rawenv re = (rawenv)mcalloc(1, sizeof(renv_t));
	if(!re){return NULL;}
	re->Device = *cfg->DS;
	re->Mutex = cfg->Mtx;
	re->cfg = *cfg;
	re->Handle = GetMassStorageHandle(&re->cfg);
	uint64_t LBS = GetMassStorageLogicalBlockSize(re->Handle, cfg->DS, cfg->Mtx);
	re->CalcBlocks = __roundupt(BlockSize, LBS) / LBS;
	re->PartitionBase = Partition;
	re->RealBlockSize = LBS;
	re->Queue = 0;
	return re;
}
void CloseRawHandle(rawenv re){
	if(CheckNVMe(&re->Device)){NVMeFlushVolatileData(re->Handle, (re->Queue >> 32) & UINT32_MAX, re->Queue & UINT32_MAX, re->Mutex);}
	MutexPoll(*re->Mutex);
	mfree(re);
}
void *ReadRawHandleBlocks(bool synchronuous, rawenv re, LBA P, uint64_t BLOCKS){
	GatedExecution(Mtx, {
		P = (re->PartitionBase * re->RealBlockSize) + ((P - re->PartitionBase) * re->RealBlockSize * re->CalcBlocks);
		BLOCKS *= re->CalcBlocks * re->RealBlockSize;
		void *Out = (void *)AllocatePages(InvalidPointer, BLOCKS, ReadWritable | UserMode | PageLevelCacheEnable, 0x00, TypeMask1, sizeof(TypeMask1));
		if(synchronuous){UnlockMutex(*re->Mutex);}
		GetMassStorageData(re->Handle, &re->Device, re->Queue, P, BLOCKS, Out, synchronuous? re->Mutex: NULL);
		if(synchronuous){MutexPoll(*re->Mutex);}
		GatedReturn(Mtx, Out);
	});
}

bool WriteRawHandleBlocks(bool synchronuous, rawenv re, LBA P, uint64_t BLOCKS, const void *DATA){
	GatedExecution(Mtx, {
		P = (re->PartitionBase * re->RealBlockSize) + ((P - re->PartitionBase) * re->RealBlockSize * re->CalcBlocks);
		BLOCKS *= re->CalcBlocks * re->RealBlockSize;
		if(synchronuous){UnlockMutex(*re->Mutex);}
		StoreMassStorageData(re->Handle, &re->Device, re->Queue, P, BLOCKS, DATA, synchronuous? re->Mutex: NULL);
		if(synchronuous){MutexPoll(*re->Mutex);}
		GatedReturn(Mtx, true);
	});
}
bool WriteRawHandleBytes(bool synchronuous, rawenv re, LBA P, uint64_t BYTES, void *DATA){
	void *temp = ReadRawHandleBlocks(synchronuous, re, P, BYTES);
	memcpy(temp + (P % re->RealBlockSize), DATA, BYTES - (P % re->RealBlockSize));
	bool out = WriteRawHandleBlocks(synchronuous, re, P, BYTES, temp);
	mfree(temp);
	return out;
}