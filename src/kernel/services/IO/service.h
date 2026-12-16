#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/libcrt/hardware/IDT/APIC/IOAPIC.h"
#include "kernel/libcrt/hardware/PCIe/PCIe.h"
#include "kernel/libcrt/hardware/PCIe/Devices.h"
#include "kernel/libcrt/memory/allocator/malloc.h"

#include "kernel/libcrt/mutex.h"
#include "controllers/NVMe.h"
#include "controllers/AHCI.h"

#define GPTNameSize		72
#define GPTNameLength	(GPTNameSize / sizeof(char16_t))
#define GPTLBA			(0x01)
typedef char16_t		GPTNameStr[GPTNameLength];
typedef uint64_t		LBA;
typedef uint128_t		GUID_t;


typedef struct DiskGPT_t{
	char		sig[8];
	uint32_t	rev;
	uint32_t	hSize;
	uint32_t	hChecksum;
	uint32_t	rsv;
	LBA			localLBA;
	LBA			alternateLBA;
	LBA			fUsable;
	LBA			lUsable;
	GUID_t		dGUID;
	LBA			partEntryLoc;
	uint32_t	nPartEntries;
	uint32_t	partEntrySize;
	uint32_t	partArrayChecksum;
}__packed DiskGPT_t;
typedef struct partdim{LBA base, high;}partdim;
typedef struct DiskGPTPartitionD_t{
	GUID_t		_GUID;
	GUID_t		uGUID;
	LBA			sLBA;
	LBA			eLBA;
	uint64_t	attr;
	GPTNameStr	name;
}__packed DiskGPTPartitionD_t;

typedef struct{
	uint32_t				Priviledge, 
							Device;
	PCIDeviceID_t			*DS;
	CommonMutex_t			*Mtx;
	struct{
		uint32_t			DeviceEnableBitmask;
		//	The Ports should be considered first.
		uint32_t			PortTypePreference[8];
		AHCIHandle_t	Out;
	}AHCI;
	struct{NVMeHandle	Out;}NVMe;
}GenericMassStorageDeviceConfig_t;

extern const PCIDeviceID_t SupportedIODevices[];
extern const uint8_t TotalSupportedIODevices;

#define ReSetGUID(SET, VALUE)	SET = (GUID_t){VALUE[0], VALUE[1]}

typedef uint64_t LBA;
typedef struct{
	PCIDeviceID_t						Device;
	CommonMutex_t						*Mutex;
	uint64_t							Queue;
	void								*Handle;
	uint32_t							RealBlockSize;
	uint32_t							CalcBlocks;
	LBA									PartitionBase;
	GenericMassStorageDeviceConfig_t	cfg;
}renv_t, *rawenv;

LibAPI const PCIDeviceID_t *GetStorageDS(uint32_t enc);
LibAPI rawenv OpenRawHandle(GenericMassStorageDeviceConfig_t *cfg, uint32_t BlockSize, LBA Partition);
LibAPI void CloseRawHandle(rawenv re);

LibAPI bool WriteRawHandleBlocks(bool synchronuous, rawenv re, LBA P, uint64_t BLOCKS, const void *DATA);
LibAPI bool WriteRawHandleBytes(bool synchronuous, rawenv re, LBA P, uint64_t BYTES, void *DATA);
LibAPI void *ReadRawHandleBlocks(bool synchronuous, rawenv re, LBA LBA, uint64_t BLOCKS);