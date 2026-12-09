#pragma once

//*	https://wiki.osdev.org/Universal_Host_Controller_Interface
// #include "kernel/libcrt/hardware/PCIe/Devices.h"
#include "kernel/services/USB/service.h"
// #include "kernel/libcrt/hardware/PCIe/PCIe.h"
// #include "kernel/libcrt/hardware/PCIe/PCI.h"
#include "kernel/libcrt/hardware/IO/IO.h"

#define UHCIPortNStatusControl(N)	(UHCIPortStatusControl + (sizeof(UHCIPortStatusControl_t) * (N)))
enumdef(uint32_t, UHCIRegister_e){
	UHCICommandRegister = 0x00, 
	UHCIStatusRegister = 0x02, 
	UHCIInterruptEnable = 0x04, 
	//	Number of the currently processed entry of the Frame List. 
	UHCIFrameNumber = 0x06, 
	//	32-bit physical address of Frame List. 
	//	Address has to be aligned to 4 Kb (first 12 bits are zero). 
	//	The Frame List must contain 1024 entries. 
	UHCIFrameListBaseAddress = 0x08, 
	//	This port sets timing of frame. 
	//	Should be 0x40. 
	UHCIStartOfFrameModify = 0x0C, 
	UHCIPort1StatusControl = 0x010, 
	UHCIPortStatusControl = UHCIPort1StatusControl
};
typedef struct{
	uint16_t		Run				: 1;
	uint16_t		HostCtrlReset	: 1;
	uint16_t		GlobalReset		: 1;
	uint16_t		GlobalSuspend	: 1;
	uint16_t		GlobalResume	: 1;
	//	Clears Run bit after each transaction.
	uint16_t		SoftwareDebug	: 1;
	uint16_t		ConfigureSuccess: 1;
	//	0 = Max Size is 32 bytes
	//	1 = Max Size is 64 bytes
	uint16_t		MaxPacketSize	: 1;
	uint16_t		Reserved1		: 8;
}__packed UHCICommand_r;
typedef struct{
	uint16_t		InterruptPending				: 1;
	uint16_t		USBError						: 1;
	uint16_t		ResumeDetected					: 1;
	uint16_t		HostSystemError					: 1;
	uint16_t		HostControllerProcessingError	: 1;
	uint16_t		HostControllerHalted			: 1;
	uint16_t		Reserved1						: 10;
}__packed UHCIStatus_r;
typedef struct{
	uint16_t		ErrorInterruptEnable			: 1;
	uint16_t		ResumeInterruptEnable			: 1;
	uint16_t		InterruptOnTransferComplete		: 1;
	uint16_t		ShortPacketInterruptEnable		: 1;
	uint16_t		Reserved1						: 12;
}__packed UHCIInterruptEnable_r;
typedef struct{
	uint16_t				ConnectStatus		: 1;
	uint16_t Write1ToClear	ConnectStatusChange	: 1;
	uint16_t				PortEnable			: 1;
	uint16_t Write1ToClear	PortEnableChange	: 1;
	uint16_t				LineStatus			: 2;
	uint16_t				ResumeDetect		: 1;
	uint16_t				PortExist			: 1;
	uint16_t				LowSpeedDevice		: 1;
	uint16_t				PortReset			: 1;
	uint16_t									: 2;
	uint16_t				PortSuspended		: 1;
	uint16_t				Reserved1			: 3;
}__packed UHCIPortStatusControl_t;

enumdef(uint8_t, UHCIFrameListEntryType_e){TransferDescriptor = 0x00, QueueHead = 0x01};
typedef struct{
	uint32_t		EmptyFrame						: 1;
	uint32_t		MemoryStructureType				: 1;
	uint32_t		Reserved1						: 2;
	uint32_t		PhysicalPointer					: 28;
}__packed UHCIFrameListEntry_t;
//	For this Driver HorizontalPointer is for persistent Requests, whilst
//		VerticalPointer is for temporary Operations.
typedef struct{
	UHCIFrameListEntry_t	HorizontalPointer, 
							VerticalPointer;
}UHCIQueueHead_t;

typedef UHCIFrameListEntryType_e UHCITransferDescriptorNextDescriptorType;
typedef struct{
	struct{
		uint32_t	NullEntry						: 1;
		uint32_t	MemoryStructureType				: 1;
		//	This tells the Controller to point to the Entry pointed to here.
		uint32_t	ToNext							: 1;
		uint32_t	Reserved1						: 1;
		uint32_t	PhysicalPointer					: 28;
	}__packed		NextDescriptor;
	struct{
		uint32_t	TransferLength					: 11;
		uint32_t	Reserved1						: 6;
		uint32_t	BitStuffError					: 1;
		uint32_t	TimeoutCRC						: 1;
		uint32_t	NonAcknowledged					: 1;
		uint32_t	BabbleDetected					: 1;
		uint32_t	DataBufferError					: 1;
		uint32_t	Stalled							: 1;
		uint32_t	Active							: 1;
		uint32_t	InterruptOnComplete				: 1;
		uint32_t	Isochronous						: 1;
		uint32_t	LowSpeed						: 1;
		uint32_t	ErrorCounter					: 2;
		//	 Continue execution from horizontal QH pointer.
		uint32_t	ShortPacketDetect				: 2;
		uint32_t	Reserved2						: 3;
	}__packed		Status;
	struct{
		uint32_t	PacketType						: 8;
		uint32_t	Device							: 7;
		uint32_t	Endpoint						: 4;	
		uint32_t	DataToggle						: 1;	
		uint32_t	Reserved3						: 1;	
		uint32_t	MaximumLength					: 11;
	}__packed		PacketHeader;
	uint32_t		PhysicalBufferAddress;
	struct{
		uint128_t	Payload;
	}__packed Undefined;
}UHCITransferDescriptor_t;