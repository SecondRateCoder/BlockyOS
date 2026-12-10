#pragma once
//*	https://wiki.osdev.org/Universal_Serial_Bus
#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/hardware/PCIe/PCIe.h"
#include "kernel/libcrt/hardware/PCIe/Devices.h"
#include "kernel/libcrt/memory/allocator/malloc.h"

#include "kernel/libcrt/hardware/PIT/PIT.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPICTimer.h"
/*


*/
enumdef(uint8_t,USBPacketID_e){
	//*	Token PIDs
	//	Host-Function Packet.
	PIDTokenOUT = 0b0001, 
	//	Function-Host Packet.
	PIDTokenIN = 0b1001, 
	//	Start-of-Frame Packet, Informs of the Frame Number.
	PIDTokenSOF = 0b0101, 
	//	Function-Host Setup Transaction, sent via a Control Pipe.
	PIDTokenSETUP = 0b1101, 

	//*	Data PIDs
	//	Even Data Packet.
	PIDDataDATA0 = 0b0011, 
	//	Odd Data Packet.
	PIDDataDATA1 = 0b1011, 
	//	High-speed, High-Bandwidth, Isochronuous Data Packet.
	PIDDataDATA2 = 0b0111, 
	//	High-speed, High-Bandwidth, Isochronuous or SPLIT Transaction Data Packet.
	PIDDataMDATA = 0b1111, 

	//*	Handshake PIDs
	//	Acknowledge the Reciept of a Data Packet.
	PIDHandshakeACK = 0b0010, 
	//	Indicate Data not Ready to be Transferred.
	PIDHandshakeNAK = 0b1010, 
	//	Indicate a Halted Endpoint, or an Unsupported Control Pipe Request.
	PIDHandshakeSTALL = 0b1110, 
	//	Indicate the Reciever has not yet responded, 
	//		The Host may need to start sending PING Packets.
	PIDHandshakeNYET = 0b0110, 

	//*	Special PIDs
	//	Precursor to a SPLIT Transaction
	PIDSpecialPRE = 0b1100, 
	//	Error Response Packet for a SPLIT Transaction
	PIDSpecialERR = 0b1100, 
	//	This Packet supports SPLIT Transactions
	PIDSpecialSPLIT = 0b1000, 
	//	High-speed control, bulk transfer Flow control.
	PIDSpecialPING = 0b0100
};
typedef struct{
	uint32_t	SYNC;
	uint8_t		PacketID			: 4;
	//	Copies the Field in PacketID
	uint8_t		PacketIDComplement	: 4;
	uint8_t		AddressNumber		: 7;
	uint8_t							: 1;
	uint8_t		EndpointNumber		: 4;
	uint8_t							: 4;
	uint8_t		Data[];
}__packed USBPacket_t;

enumdef(uint8_t, USBSetupPacketDataRecipient_e){
	USBSetupPacketDeviceRecipient = 0b00000, 
	USBSetupPacketInterfaceRecipient = 0b00001, 
	USBSetupPacketEndpointRecipient = 0b00010, 
	USBSetupPacketOtherRecipient = 0b00011
};
enumdef(uint8_t, USBSetupPacketDataRequestType_e){
	USBSetupPacketStandardRequest = 0b00, 
	USBSetupPacketClassRequest = 0b01, 
	USBSetupPacketVendorRequest = 0b10
};

enumdef(uint8_t, USBSetupPacketRequest_e){
	//*	SETUP Requests
	GetStatusRequest = 0x00, 
	ClearFeatureRequest = 0x01, 
	SetFeatureRequest = 0x03, 
	//	Sets the AddressNumber for a Device.
	//!	No DATA Stage
	//*	Default-State Device:
	//*		Non-0 Value:	Transition to Address State.
	//*			A Value of 0 has no effect
	//*	Address-State Device:
	//*		Non-0 Value:	The Device responds to the New Address
	//*			A Value of 0 transisitons the Device to a Default State.
	//*	Configured-State Device:
	//*		Any-Value:		UNDEFINED Behaviour
	SetAddressRequest = 0x05, 
	GetDescriptorRequest = 0x06, 
	SetDescriptorRequest = 0x07, 
	GetConfigurationRequest = 0x08, 
	SetConfigurationRequest = 0x09, 
	GetInterfaceRequest = 0x0A, 
	SetInterfaceRequest = 0x0B, 
	SyncFrameRequest = 0x0C
};
typedef struct{
	uint8_t		RequestType;
	uint8_t		Request;
	uint16_t	Value;
	uint16_t	Index;
	uint16_t	DataStageLength;
}__packed USBSetupPacketData_t;

enumdef(uint8_t, USBGetDescriptorRequest_e){
	GetDeviceRequest = 0x01, GetConfigurationDescriptorRequest = 0x02
};

enumdef(uint8_t, USBTransferType_e){
	USBTransferControl = 0,
	USBTransferIsochronous = 1,
	USBTransferBulk = 2,
	USBTransferInterrupt = 3
};

enumdef(uint8_t, USBDeviceSpeed_e){
	USBDeviceLowSpeed = 0,
	USBDeviceFullSpeed = 1,
	USBDeviceHighSpeed = 2
};

enumdef(uint8_t, USBDirection_e){
	USBDirectionOut = 0,
	USBDirectionIn = 1
};

enumdef(uint32_t, USBStatus_e){
	USBStatusSuccess = 0,
	USBStatusInvalidArgument,
	USBStatusUnsupported,
	USBStatusNoMemory,
	USBStatusTimeout,
	USBStatusStall,
	USBStatusNAK,
	USBStatusCRCError,
	USBStatusBufferError,
	USBStatusControllerError
};

enumdef(uint32_t, USBControllerType_e){
	USBControllerUHCI = 0,
	USBControllerOHCI,
	USBControllerEHCI
};

typedef struct{
	uint8_t		Len;
	uint8_t		Type;
	uint8_t		SpecReleaseNumber;
	uint8_t		ClassCode, SubClassCode, ProtocolCode;
	uint8_t		EndPoint0MaxPacketSize;
	uint8_t		VendorID, ProductID;
	uint8_t		DeviceReleaseNumber;
	uint8_t		ManufacturerStringDescriptorIndex;
	uint8_t		ProductStringDescriptorIndex;
	uint8_t		DeviceSerialStringDescriptorIndex;
	uint8_t		TotalPossibleConfigurations;
}__packed USBDeviceDescriptor_t;

typedef struct USBHostController USBHostController;
typedef struct USBPipe USBPipe;

typedef struct{
	uint8_t		deviceAddress;
	uint8_t		endpointAddress;
	USBTransferType_e transferType;
	USBDeviceSpeed_e speed;
	uint16_t	maxPacketSize;
	uint8_t		interval;
}USBEndpointConfig;

typedef struct{
	void		*buffer;
	uint32_t	length;
	uint32_t	actualLength;
	uint32_t	timeoutMs;
	USBSetupPacketData_t setup;
	bool		hasSetup;
}USBPacket;

typedef struct{
	USBStatus_e (*SetupPipe)(USBHostController *controller, USBPipe *pipe);
	USBStatus_e (*SubmitPacket)(USBHostController *controller, USBPipe *pipe, USBPacket *packet);
	void (*DestroyPipe)(USBHostController *controller, USBPipe *pipe);
}USBHostControllerOps;

struct USBHostController{
	USBHostControllerOps ops;
	void *controllerData;
	uint32_t controllerType;
};

struct USBPipe{
	USBHostController *controller;
	USBEndpointConfig endpoint;
	void *controllerData;
	uint8_t dataToggle;
	bool initialized;
};

LibAPI USBStatus_e USBSetupPipe(USBHostController *controller, USBPipe *pipe, const USBEndpointConfig *endpoint);
LibAPI void USBClosePipe(USBPipe *pipe);
LibAPI USBStatus_e PassPacket(USBPipe *pipe, const void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength);
LibAPI USBStatus_e ReceivePacket(USBPipe *pipe, void *data, uint32_t capacity, uint32_t timeoutMs, uint32_t *actualLength);
LibAPI USBStatus_e USBControlTransfer(USBPipe *pipe, const USBSetupPacketData_t *setup, void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength);
LibAPI void *USBAllocateDMA(uint64_t bytes, uint64_t *physicalAddress);
LibAPI void USBFreeDMA(void *buffer);
LibAPI USBStatus_e USBInitializeUHCI(uint32_t index, USBHostController *controller);
LibAPI USBStatus_e USBInitializeOHCI(uint32_t index, USBHostController *controller);
LibAPI USBStatus_e USBInitializeEHCI(uint32_t index, USBHostController *controller);

/*
	This Library will TRY to abstract USB to simply being Buffers, and Endpoints.
	Using PnP Interfacing, software/drivers will be loaded as Required
	How will it HOPEFULLY work:
		Setup Endpoints; this "line" from the USB Device/Hub/Controller will point to fixed, allocated Memory in System Memory.
			There will be one or more Data Packet Endpoints, but (likely) only one Command Packet Endpoint
			Although this whole debacle will be given up to the Driver to manage independently.
	
	P

*/