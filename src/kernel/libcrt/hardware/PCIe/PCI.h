#pragma once

//*	Adapted from (https://wiki.osdev.org/PCI#Command_Register)

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "kernel/libcrt/ACPI/RSDP/MCFG.h"
#include "kernel/libcrt/ACPI/XSDP/MCFG.h"

// #define PCIeConfigurationACPISignature  "MCFG"
#define PCIConfigAddress		(0xCF8)
#define PCIDataAddress			(0xCFC)
#define PCICapabilitiesOffset	(0x34)

#define PCIEnableBit			(0x80000000UL)

#define PCIMaxBuses				(256)
#define PCIMaxDevices			(32)
#define PCIMaxSlots				(PCIMaxDevices)
#define PCIMaxFunctions	(8)

//	Standard (Conventional) PCI Capability IDs.
//	8-bit IDs, found by walking the linked list at PCICapabilitiesOffset (0x34) inside the first 256 Bytes of Configuration Space.
//	These are NOT PCIe Extended Capability IDs (PCIeCapabilityID_e in PCIe.h): the two ID spaces overlap, e.g 0x10 is the PCI Express Capability here, but SR-IOV in the Extended List.
//	Advanced Error Reporting is an Extended Capability (PCIAdvancedErrorReporting, in PCIe.h), 0x01 in THIS list is Power Management.
enumdef(uint16_t, PCICapabilityID_e){
	PCINullCapability = 0x00, 
	PCIPowerManagement = 0x01, 
	PCIAGPCapability = 0x02, 
	PCIVitalProductData = 0x03, 
	PCISlotIdentification = 0x04, 
	PCIMSICapability = 0x05, 
	PCICompactPCIHotSwap = 0x06, 
	PCIXCapability = 0x07, 
	PCIHyperTransport = 0x08, 
	PCIVendorSpecific = 0x09, 
	PCIDebugPort = 0x0A, 
	PCICompactPCICentralResourceControl = 0x0B, 
	PCIHotPlugCapability = 0x0C, 
	PCIBridgeSubsystemVendorID = 0x0D, 
	PCIAGP8x = 0x0E, 
	PCISecureDevice = 0x0F, 
	//	PCI Express Capability
	PCIGenericCapabilites = 0x10, 
	PCIMSIxCapability = 0x11, 
	PCISATADataIndexConfiguration = 0x12, 
	PCIAdvancedFeatures = 0x13, 
	PCIEnhancedAllocation = 0x14, 
	PCIFlatteningPortalBridge = 0x15, 
	//	Custom Type
	PCIGenericCapabilitesVersion1Plus = 0x29
};
enumdef(uint8_t, PCIDeviceType_e){PCIGeneralDevice = 0x0, PCItoPCIBridge = 0x1, PCItoCardBusBridge = 0x2};
typedef volatile struct{PCIDeviceType_e	Type	: 7;	uint8_t	MultipleFunctions	: 1;}__packed PCIHeaderType;

//	The BAR corresponds to Physical Memory Addresses used by the Target Device
typedef volatile struct{
	uint32_t	IsIOSpace				: 1;
	//	0x02: 64-bit BAR, 
	//	0x00: 32-bit BAR.
	uint32_t	Type					: 2;
	uint32_t	Prefetchable			: 1;
	uint32_t	_16ByteAlignedAddress	: 28;
}__packed MemorySpaceBAR;
//	Corresponds to Memory Addresses that point to the Device IO, e.g Internal Registers etc.
typedef volatile struct{
	uint32_t	IsIOSpace				: 1;
	uint32_t	Reserved1				: 1;
	uint32_t	_4ByteAlignedSystemPort	: 30;
}__packed IOSpaceBAR;
typedef union{
	MemorySpaceBAR	MSBAR;
	IOSpaceBAR		IOBAR;
}BAR_r;
typedef volatile struct{
	//	Will return 0, after BIST execution, if the test completed successfully.
	uint8_t			CompletionCode	: 4;
	uint8_t			Reserved1		: 2;
	//	When set to 1 the BIST is invoked. 
	//	This bit is reset when BIST completes. 
	//	If BIST does not complete after 2 seconds the device should be failed by system software.
	uint8_t			StartBIST		: 1;
	//	Will return 1 the device supports BIST.
	uint8_t			BISTCapable		: 1;
}__packed PCIBIST_r;
typedef volatile struct{
	uint32_t		RegisterOffset	: 8;
	uint32_t		FunctionNumber	: 3;
	uint32_t		DeviceNumber	: 5;
	uint32_t		BusNumber		: 8;
	uint32_t		Reserved1		: 7;
	uint32_t		Enable			: 1;
}__packed PCIConfig_r;
typedef volatile struct{
	//	If set to 1 the device can respond to I/O Space accesses; otherwise, the device's response is disabled.
	uint16_t		IOSpace				: 1;
	//	If set to 1 the device can respond to Memory Space accesses; otherwise, the device's response is disabled.
	uint16_t		MemorySpace			: 1;
	//	If set to 1 the device can behave as a bus master; otherwise, the device can not generate PCI accesses.
	uint16_t		BusMaster			: 1;
	//	If set to 1 the device can monitor Special Cycle operations; otherwise, the device will ignore them.
	const uint16_t	SpecialCycles		: 1;
	//	If set to 1 the device can generate the Memory Write and Invalidate command; otherwise, the Memory Write command must be used.
	const uint16_t	MemoryWrite			: 1;
	//	If set to 1 the device does not respond to palette register writes and will snoop the data; 
	//		otherwise, the device will trate palette write accesses like all other accesses.
	const uint16_t	VGAPaletteSnoop		: 1;
	//	If set to 1 the device will take its normal action when a parity error is detected; 
	//		otherwise, when an error is detected, the device will set bit 15 of the Status register (Detected Parity Error Status Bit), 
	//		but will not assert the PERR# (Parity Error) pin and will continue operation as normal.
	uint16_t		ParityErrorResponse	: 1;
	const uint16_t	Reserved1			: 1;
	//	If set to 1 the SERR# driver is enabled; otherwise, the driver is disabled.
	uint16_t		SERREnable			: 1;
	//	If set to 1 indicates a device is allowed to generate fast back-to-back transactions; 
	//		otherwise, fast back-to-back transactions are only allowed to the same agent.
	const uint16_t	FastBackToBackEnable: 1;
	//	If set to 1 the assertion of the devices INTx# signal is disabled; otherwise, assertion of the signal is enabled.
	uint16_t		InterruptDisable	: 1;
	uint16_t		Reserved2			: 5;
}__packed PCICommand_r;
typedef volatile struct{
	uint16_t				Reserved1				: 3;
	//	Represents the state of the device's INTx# signal. 
	//		If set to 1 and bit 10 of the Command register (Interrupt Disable bit) is set to 0 the signal will be asserted; 
	//		otherwise, the signal will be ignored.
	uint16_t				InterruptStatus			: 1;
	//	If set to 1 the device implements the pointer for a New Capabilities Linked list at offset 0x34; otherwise, the linked list is not available.
	uint16_t				CapabilitiesList		: 1;
	//	If set to 1 the device is capable of running at 66 MHz; otherwise, the device runs at 33 MHz.
	uint16_t				_66MHzCapable			: 1;
	//	In revision 2.1 of the specification this bit was used to indicate whether or not a device supported User Definable Features.
	uint16_t				UDFEnable				: 1;
	//	 If set to 1 the device can accept fast back-to-back transactions that are not from the same agent; otherwise, transactions can only be accepted from the same agent.
	uint16_t				FastBackToBackEnable	: 1;
	//	This bit is only set when the following conditions are met. 
	//	The bus agent asserted PERR# on a read or observed an assertion of PERR# on a write, 
	//		the agent setting the bit acted as the bus master for the operation in which the error occurred, 
	//		and bit 6 of the Command register (Parity Error Response bit) is set to 1.
	uint16_t Write1ToClear	MasterDataParityError	: 1;
	//	Read only bits that represent the slowest time that a device will assert DEVSEL# for any bus command except Configuration Space read and writes. 
	//	Where a value of 0x0 represents fast timing, a value of 0x1 represents medium timing, and a value of 0x2 represents slow timing.
	uint16_t				DEVSELTimig				: 2;
	//	This bit will be set to 1 whenever a target device terminates a transaction with Target-Abort.
	uint16_t Write1ToClear	SignalledTimedAbort		: 1;
	//	This bit will be set to 1, by a master device, whenever its transaction is terminated with Target-Abort.
	uint16_t Write1ToClear	RecievedTimedAbort		: 1;
	//	This bit will be set to 1, by a master device, whenever its transaction (except for Special Cycle transactions) is terminated with Master-Abort.
	uint16_t Write1ToClear	RecievedMasterAbort		: 1;
	//	This bit will be set to 1 whenever the device asserts SERR#.
	uint16_t Write1ToClear	SignalledSystemAbort	: 1;
	uint16_t Write1ToClear	DetectedParityError		: 1;
}__packed PCIStatus_r;

typedef union{
	uint32_t	Address;
	struct{
		uint32_t	Register	: 8;
		uint32_t	Function	: 3;
		uint32_t	Slot		: 5;
		uint32_t	Bus			: 8;
		uint32_t				: 7;
		uint32_t	Enable		: 1;
	}__packed;
}__packed PCILegacyAddress_t;
typedef union{
	uint64_t	Address;
	struct{
		uint64_t	Offset	: 12;
		uint64_t	Function: 3;
		uint64_t	Slot	: 5;
		uint64_t	Bus		: 8;
	}__packed;
}__packed PCIeAddress_t;

typedef volatile struct{uint8_t		RevisionID, ProgIF, SubClass, ClassCode;}__packed PCIDeviceID_t;
typedef volatile struct{
	uint16_t		VendorID, 
					DeviceID;
	PCICommand_r	Command;
	PCIStatus_r		Status;
	PCIDeviceID_t		DeviceSpec;
	//	 Specifies the system cache line size in 32-bit units.
	uint8_t			CacheLineSize, 
					LatencyTimer;
	PCIHeaderType	HeaderType;
	//	Represents that status and allows control of a devices BIST (built-in self test).
	PCIBIST_r		BIST;
}__packed PCIDevice_t;

typedef volatile struct{
	PCIDevice_t				This;
	BAR_r					BAR[6];
	//	Points to the Card Information Structure and is used by devices that share silicon between CardBus and PCI.
	uint32_t				CardbusCISPointer;
	uint16_t				SubsystemVendorID;
	uint16_t				SubsystemID;
	uint32_t				ExpansionROMBaseAddress;
	//	Points (i.e. an offset into this function's configuration space) to a linked list of new capabilities implemented by the device. 
	//	Used if bit 4 of the status register (Capabilities List bit) is set to 1. 
	//	The bottom two bits are reserved and should be masked before the Pointer is used to access the Configuration Space.
	uint8_t					CapabilitiesListOffset;
	uint8_t					Reserved0[3];
	uint32_t				Reserved1;
	//	Specifies which input of the system interrupt controllers the device's interrupt pin is connected to and is implemented by any device that makes use of an interrupt pin. 
	//	For the x86 architecture this register corresponds to the PIC IRQ numbers 0-15 (and not I/O APIC IRQ numbers) and a value of 0xFF defines no connection.
	uint8_t					InterruptLine;
	//	 Specifies which interrupt pin the device uses. Where a value of 0x1 is INTA#, 0x2 is INTB#, 0x3 is INTC#, 0x4 is INTD#, and 0x0 means the device does not use an interrupt pin.
	uint8_t					InterruptPIN;
	//	A read-only register that specifies the burst period length, in 1/4 microsecond units, that the device needs (assuming a 33 MHz clock rate).
	uint8_t					MinGrant;
	//	A read-only register that specifies how often the device needs access to the PCI bus (in 1/4 microsecond units).
	uint8_t					MaxLatency;
}PCIHeader0x0_t;

typedef volatile struct{
	PCIDevice_t	This;
	BAR_r		BAR[2];
	uint8_t		PrimaryBusNumber, 
				SecondaryBusNumber, 
				SubordinateBusNumber;
	uint8_t		SecondaryLatencyTimer;
	uint8_t		IOBaseLow, 
				IOLimitLow;
	uint16_t	SecondaryStatus;
	uint16_t	MemoryBase, 
				MemoryLimit;
	uint16_t	PrefetchableMemoryBaseLow, 
				PrefetchableMemoryLimitLow;
	uint32_t	PrefetchableMemoryBaseHigh, 
				PrefetchableMemoryLimitHigh;
	uint16_t	IOBaseHigh, 
				IOLimitHigh;
	uint8_t		CapabilitiesListOffset;
	uint8_t		Reserved[3];
	uint32_t	ExpansionROMBaseAddress;
	uint8_t		InterruptLine, 
				InterruptPIN;
	uint16_t	BridgeControl;
}PCIHeader0x1_t;

typedef volatile struct{
	PCIDevice_t	This;
	uint32_t	CardBusSocketBaseAddress;
	uint8_t		CapabilitiesListOffset;
	uint8_t		Reserved0;
	uint16_t	SecondaryStatus;
	uint8_t		PCIBusNumber;
	uint8_t		CardbusBusNumber;
	uint8_t		SubordinateBusNumber;
	uint8_t		CardbusLatencyTimer;
	uint32_t	MemoryBaseAddress0, 
				MemoryLimit0;
	uint32_t	MemoryBaseAddress1, 
				MemoryLimit1;
	uint32_t	IOBaseAddress0, 
				IOLimit0;
	uint32_t	IOBaseAddress1, 
				IOLimit1;
	uint8_t		InterruptLine, 
				InterruptPIN;
	uint16_t	BridgeControl;
	uint16_t	SubsystemDeviceID;
	uint16_t	SubsystemVendorID;
	uint32_t	_16BitPCLegacyModeBaseAddress;
}PCIHeader0x2_t;

typedef volatile struct{
	uint16_t	CAPID		: 8;
	uint16_t	Next		: 8;
}__packed PCICapabilitiesHeader_t;
//	Advanced Error Reporting is an Extended Capability, see PCIAERCapability_t in PCIe.h
typedef volatile struct{
	//	Version 1 doesn't have Root Capabilities nor the "2" fields.
	uint16_t	Version					: 4;
	uint16_t	DeviceType				: 4;
	uint16_t	SlotImplementedDevice	: 1;
	uint16_t	InterruptMessageNumber	: 5;
	uint16_t	Reserved1				: 2;
}__packed PCICapabilities_r;

enumdef(uint16_t, PCIeCapabilitiesDeviceType_e){
	PCIeEndpoint = 0x0, LegacyPCIeEndpoint = 0x1, 
	PCIeRootComplexRootPort = 0x4, PCIeSwitchUpstreamPort = 0x5, 
	PCIeSwitchDownstreamPort = 0x6, PCIePCIxBridge = 0x7, 
	PCIxPCIeBridge = 0x8, RCIntegratedEndpoint = 0x9, 
	RootComplexEventCollector = 0xA
};
typedef volatile struct{
	struct{
		uint32_t MaxLinkSpeed						: 4;
		uint32_t MaxLinkWidth						: 6;
		uint32_t ASPMSupport						: 2;
		uint32_t L0sExitLatency						: 3;
		uint32_t L1ExitLatency						: 3;
		uint32_t ClockPowerManagement				: 1;
		uint32_t SurpriseDownErrorReportingCapable	: 1;
		uint32_t DataLinkLayerLinkActiveReporting	: 1;
		uint32_t LinkBandwidthNotificationCapable	: 1;
		uint32_t ASPMOptionalityCompliance			: 1;
		uint32_t Reserved1							: 1;
		uint32_t PortNumber							: 8;
	}__packed Capabilities;
	struct{
		uint16_t ActiveStatePowerManagementControl	: 2;
		uint16_t Reserved1							: 1;
		uint16_t ReadCompletionBoundary				: 1;
		uint16_t LinkDisable						: 1;
		uint16_t RetrainLink						: 1;
		uint16_t CommonClockConfiguration			: 1;
		uint16_t ExtendedSynch						: 1;
		uint16_t EnableClockPowerManagement			: 1;
		uint16_t HardwareAutonomousWidthDisable		: 1;
		uint16_t LinkBandwidthManagementIntEnable	: 1;
		uint16_t LinkAutonomousBandwidthIntEnable	: 1;
		uint16_t Reserved2							: 4;
	}__packed Control;
	struct{
		uint16_t CurrentLinkSpeed				: 4;
		uint16_t NegotiatedLinkWidth			: 6;
		uint16_t Reserved1						: 1;
		uint16_t LinkTraining					: 1;
		uint16_t SlotClockConfiguration			: 1;
		uint16_t DataLinkLayerLinkActive		: 1;
		uint16_t LinkBandwidthManagementStatus	: 1;
		uint16_t LinkAutonomousBandwidthStatus	: 1;
	}__packed Status;
}__packed PCILinkRegisterSet;
typedef volatile struct{
	struct{
		uint32_t	MaxPayloadSize				: 3;
		//	The Function uses unused function numbers.
		//	Then multiple requests can be sent at the same time concurrently.
		uint32_t	NPhantomFunctions			: 2;
		//	Indicates tag ID capacity (0 = 32 tags / 5-bit, 1 = 256 tags / 8-bit).
		uint32_t	ExtendedTagFieldEnabled		: 1;
		//	Defines the maximum delay the device can tolerate when exiting the L0s low-power link state back to L0.
		uint32_t	EndpointL0AcceptableLatency	: 3;
		//	Defines the maximum delay the device can tolerate when exiting the L1s low-power link state back to L1.
		uint32_t	EndpointL1AcceptableLatency	: 3;
		uint32_t	Reserved1					: 3;
		//	Role-Based Error Reporting (bit 15): set to 1 if the device follows the PCIe 1.1+ error reporting rules. This is NOT the Advanced Error Reporting Capability.
		uint32_t	AdvancedErrorReporting		: 1;
		uint32_t	Reserved2					: 2;
		//	Contains the maximum power allocation set by the upstream slot.
		uint32_t	CapturedSlotPowerLimitValue	: 8;
		//	Contains the maximum power allocation set by the upstream slot.
		uint32_t	CapturedSlotPowerLimitScale	: 2;
		//	Set to 1 if software can independently reset this specific PCIe function without disturbing the rest of the physical chip or link.
		uint32_t	FunctionLevelReset			: 1;
	}__packed Capabilities;
	struct{
		uint16_t CorrectableErrorReportingEnable	: 1;
		uint16_t NonFatalErrorReportingEnable		: 1;
		uint16_t FatalErrorReportingEnable			: 1;
		uint16_t UnsupportedRequestReportingEnable	: 1;
		uint16_t EnableRelaxedOrdering				: 1;
		uint16_t MaxPayloadSize						: 3;
		uint16_t ExtendedTagFieldEnable				: 1;
		uint16_t PhantomFunctionsEnable				: 1;
		uint16_t AuxPowerPMEnable					: 1;
		uint16_t EnableNoSnoop						: 1;
		uint16_t MaxReadRequestSize					: 3;
		//	Also called Initiate Function Level Reset in newer specs
		uint16_t BridgeConfigurationRetryEnable		: 1;
	}__packed Control;
	struct{
		uint16_t CorrectableErrorDetected	: 1;
		uint16_t NonFatalErrorDetected		: 1;
		uint16_t FatalErrorDetected			: 1;
		uint16_t UnsupportedRequestDetected	: 1;
		uint16_t AuxPowerDetected			: 1;
		uint16_t TransactionsPending		: 1;
		uint16_t Reserved					: 10;
	}__packed Status;
}__packed PCIDeviceRegisterSet;
typedef volatile struct{
	struct{
		uint16_t CRSSoftwareVisibility	: 1;
		uint16_t Reserved1				: 15;
	}__packed Control;
	struct{
		uint16_t SystemErrorOnCorrectableEnable	: 1;
		uint16_t SystemErrorOnNonFatalEnable	: 1;
		uint16_t SystemErrorOnFatalEnable		: 1;
		uint16_t PMEInterruptEnable				: 1;
		uint16_t CRSSoftwareVisibilityEnable	: 1;
		uint16_t Reserved1						: 11;
	}__packed Capabilities;
	struct{
		uint32_t PMERequesterID	: 16;
		uint32_t PMEStatus		: 1;
		uint32_t PMEPending		: 1;
		uint32_t Reserved1		: 14;
	}__packed Status;
}PCIRootRegisterSet;

typedef volatile struct{
	uint32_t AttentionButtonPresent				: 1;
	uint32_t PowerControllerPresent				: 1;
	uint32_t MRLSensorPresent					: 1;
	uint32_t AttentionIndicatorPresent			: 1;
	uint32_t PowerIndicatorPresent				: 1;
	uint32_t HotPlugSurprise					: 1;
	uint32_t HotPlugCapable						: 1;
	uint32_t SlotPowerLimitValue				: 8;
	uint32_t SlotPowerLimitScale				: 2;
	uint32_t ElectromechanicalInterlockPresent	: 1;
	uint32_t NoCommandCompletedSupport			: 1;
	uint32_t PhysicalSlotNumber					: 13;
}__packed PCISlotCapabilities_r;
typedef volatile struct{
	uint16_t AttentionButtonPressedEnable		: 1;
	uint16_t PowerFaultDetectedEnable			: 1;
	uint16_t MRLSensorChangedEnable				: 1;
	uint16_t PresenceDetectChangedEnable		: 1;
	uint16_t CommandCompletedInterruptEnable	: 1;
	uint16_t HotPlugInterruptEnable				: 1;
	uint16_t AttentionIndicatorControl			: 2;
	uint16_t PowerIndicatorControl				: 2;
	uint16_t PowerControllerControl				: 1;
	uint16_t ElectromechanicalInterlockControl	: 1;
	uint16_t DataLinkLayerStateChangedEnable	: 1;
	uint16_t Reserved1							: 3;
}__packed PCISlotControl_r;
typedef volatile struct{
	uint16_t AttentionButtonPressed				: 1;
	uint16_t PowerFaultDetected					: 1;
	uint16_t MRLSensorChanged					: 1;
	uint16_t PresenceDetectChanged				: 1;
	uint16_t CommandCompleted					: 1;
	uint16_t MRLSensorState						: 1;
	uint16_t PresenceDetectState				: 1;
	uint16_t ElectromechanicalInterlockStatus	: 1;
	uint16_t DataLinkLayerStateChanged			: 1;
	uint16_t Reserved1							: 7;
}__packed PCISlotStatus_r;
typedef volatile struct{
	PCISlotCapabilities_r	Capabilities;
	PCISlotControl_r		Control;
	PCISlotStatus_r		Status;
}__packed PCISlotRegisterSet;
typedef volatile struct{
	//	0x10
	PCICapabilitiesHeader_t		Header;
	PCICapabilities_r			PCICapabilities;
	PCIDeviceRegisterSet		Device;
	PCILinkRegisterSet			Link;
	PCISlotRegisterSet			Slot;
	PCIRootRegisterSet			Root;
}__packed PCICapablitiesVersion1_t;
//	PCI Express Capability, Version 2 Registers. Located after the Version 1 Registers (0x24 onwards)
typedef volatile struct{
	struct{
		//	Completion Timeout Ranges: bit 0 = A (50us - 10ms), bit 1 = B (10ms - 250ms), bit 2 = C (250ms - 4s), bit 3 = D (4s - 64s)
		uint32_t CompletionTimeoutRangesSupported		: 4;
		uint32_t CompletionTimeoutDisableSupported		: 1;
		uint32_t ARIForwardingSupported					: 1;
		uint32_t AtomicOpRoutingSupported				: 1;
		uint32_t AtomicOp32BitCompleterSupported		: 1;
		uint32_t AtomicOp64BitCompleterSupported		: 1;
		uint32_t CAS128BitCompleterSupported			: 1;
		uint32_t NoRoEnabledPRPRPassing					: 1;
		//	The Function can send Latency Tolerance Reporting messages (NVMe SSDs)
		uint32_t LTRMechanismSupported					: 1;
		uint32_t TPHCompleterSupported					: 2;
		uint32_t LNSystemCLS							: 2;
		uint32_t _10BitTagCompleterSupported			: 1;
		uint32_t _10BitTagRequesterSupported			: 1;
		uint32_t OBFFSupported							: 2;
		uint32_t ExtendedFmtFieldSupported				: 1;
		uint32_t EndEndTLPPrefixSupported				: 1;
		uint32_t MaxEndEndTLPPrefixes					: 2;
		uint32_t EmergencyPowerReductionSupported		: 2;
		uint32_t EmergencyPowerReductionInitRequired	: 1;
		uint32_t Reserved1								: 4;
		uint32_t FRSSupported							: 1;
	}__packed Capabilities;
	struct{
		//	0: Default Range (50us - 50ms), 1: 50us - 100us, 2: 1ms - 10ms, 5: 16ms - 55ms, 6: 65ms - 210ms, 9: 260ms - 900ms, 10: 1s - 3.5s, 13: 4s - 13s, 14: 17s - 64s
		uint16_t CompletionTimeoutValue					: 4;
		uint16_t CompletionTimeoutDisable				: 1;
		uint16_t ARIForwardingEnable					: 1;
		uint16_t AtomicOpRequesterEnable				: 1;
		uint16_t AtomicOpEgressBlocking					: 1;
		uint16_t IDORequestEnable						: 1;
		uint16_t IDOCompletionEnable					: 1;
		uint16_t LTRMechanismEnable						: 1;
		uint16_t EmergencyPowerReductionRequest			: 1;
		uint16_t _10BitTagRequesterEnable				: 1;
		uint16_t OBFFEnable								: 2;
		uint16_t EndEndTLPPrefixBlocking				: 1;
	}__packed Control;
	uint16_t	Status;
}__packed PCIDeviceRegisterSet2;
typedef volatile struct{
	struct{
		uint32_t Reserved1								: 1;
		//	Bit 0 = 2.5 GT/s, 1 = 5 GT/s, 2 = 8 GT/s, 3 = 16 GT/s, 4 = 32 GT/s, 5 = 64 GT/s
		uint32_t SupportedLinkSpeedsVector				: 7;
		uint32_t CrosslinkSupported						: 1;
		uint32_t LowerSKPOSGenerationVectorSupported	: 7;
		uint32_t LowerSKPOSReceptionVectorSupported		: 7;
		uint32_t RetimerPresenceDetectSupported			: 1;
		uint32_t TwoRetimersPresenceDetectSupported		: 1;
		uint32_t Reserved2								: 6;
		uint32_t DRSSupported							: 1;
	}__packed Capabilities;
	struct{
		//	1 = 2.5 GT/s, 2 = 5 GT/s, 3 = 8 GT/s, 4 = 16 GT/s, 5 = 32 GT/s, 6 = 64 GT/s
		uint16_t TargetLinkSpeed						: 4;
		uint16_t EnterCompliance						: 1;
		uint16_t HardwareAutonomousSpeedDisable			: 1;
		uint16_t SelectableDeEmphasis					: 1;
		uint16_t TransmitMargin							: 3;
		uint16_t EnterModifiedCompliance				: 1;
		uint16_t ComplianceSOS							: 1;
		uint16_t CompliancePresetDeEmphasis				: 4;
	}__packed Control;
	struct{
		uint16_t CurrentDeEmphasisLevel					: 1;
		uint16_t Equalization8GTComplete				: 1;
		uint16_t EqualizationPhase1Successful			: 1;
		uint16_t EqualizationPhase2Successful			: 1;
		uint16_t EqualizationPhase3Successful			: 1;
		uint16_t LinkEqualizationRequest8GT				: 1;
		uint16_t RetimerPresenceDetected				: 1;
		uint16_t TwoRetimersPresenceDetected			: 1;
		uint16_t CrosslinkResolution					: 2;
		uint16_t Reserved1								: 2;
		uint16_t DownstreamComponentPresence			: 3;
		uint16_t DRSMessageReceived						: 1;
	}__packed Status;
}__packed PCILinkRegisterSet2;
//	Reserved in current revisions of the Specification
typedef volatile struct{
	uint32_t	Capabilities;
	uint16_t	Control, 
				Status;
}__packed PCISlotRegisterSet2;
typedef volatile struct{
	//	0x10
	PCICapablitiesVersion1_t	_V1;
	PCIDeviceRegisterSet2		Device;
	PCILinkRegisterSet2			Link;
	PCISlotRegisterSet2			Slot;
}__packed PCICapablitiesVersion2_t;
typedef volatile struct{
	uint16_t	Enable						: 1;
	//	Log2 of the Number of Messages the Function requests, see PCIMSIMessageCount()
	uint16_t	MultipleMessageCount		: 3;
	//	Log2 of the Number of Messages System Software has allocated to the Function, see PCIMSIMessageVal()
	uint16_t	MultipleMessageEnable		: 3;
	uint16_t	_64BitMessage				: 1;
	uint16_t	PerVectorMasking			: 1;
	uint16_t	ExtendedMessageDataCapable	: 1;
	uint16_t	ExtendedMessageDataEnable	: 1;
	uint16_t	Reserved1					: 5;
}__packed PCIMSIMessageControl_r;
//	The MSI Capability has 4 Layouts, selected by MessageControl._64BitMessage and MessageControl.PerVectorMasking.
//	This is the largest one (64-bit Address, Per-Vector Masking). For the others, use PCIMSIDataOffset(), PCIMSIMaskOffset(), PCIMSIPendingOffset() and PCIMSICapabilitySize(),
//		the Message Address High Dword (MessageVector.MessageVectorHigh) does not exist for 32-bit Functions, and everything behind it moves up by a Dword.
typedef volatile struct{
	PCICapabilitiesHeader_t				Header;
	PCIMSIMessageControl_r				MessageControl;
	//	64-bit Pointer to a Memory Address that writing to, WILL trigger an Interrupt.
	struct{
		uint32_t	Reserved1			: 2;
		uint32_t	DestinationMode		: 1;
		uint32_t	RedirectionHint		: 1;
		uint32_t	Reserved2			: 8;
		uint32_t	DestinationLAPICID	: 8;
		uint32_t	BaseAddressHighVal	: 12;
		uint32_t	MessageVectorHigh;
	}__packed							MessageVector;
	struct{
		uint16_t	InterruptVector	: 8;
		uint16_t	DeliveryMode	: 3;
		uint16_t					: 3;
		uint16_t	Assert			: 1;
		uint16_t	TriggerMode		: 1;
	}__packed							MessageData;
	uint16_t							Rsv0;
	//	Disable a Message by setting the Bit
	uint32_t							MessageDisableBitMask;
	uint32_t							MessagePendingBitMask;
}__packed PCIMSICapability_t;
//	Offsets are relative to the start of the Capability
static inline uint8_t PCIMSIDataOffset(const PCIMSIMessageControl_r *c){return c->_64BitMessage? 0x0C: 0x08;}
static inline uint8_t PCIMSIMaskOffset(const PCIMSIMessageControl_r *c){return PCIMSIDataOffset(c) + 4;}
static inline uint8_t PCIMSIPendingOffset(const PCIMSIMessageControl_r *c){return PCIMSIDataOffset(c) + 8;}
//	In Bytes, rounded up to a whole Dword
static inline uint8_t PCIMSICapabilitySize(const PCIMSIMessageControl_r *c){return PCIMSIDataOffset(c) + (c->PerVectorMasking? 12: 4);}

typedef volatile struct{
	PCICapabilitiesHeader_t				Header;
	struct{
		//	N - 1
		uint16_t	TableSize				: 11;
		uint16_t	Reserved1				: 3;
		uint16_t	InterruptDisable		: 1;
		uint16_t	MSIxEnable				: 1;
	}__packed MessageControl;
	struct{
		//	N - 1
		uint32_t	MSIxBARIndex	: 3;
		uint32_t	MSIxByteOffset	: 29;
	}__packed TableControl;
	struct{
		//	N - 1
		uint32_t	PBABARIndex		: 3;
		uint32_t	PBAByteOffset	: 29;
	}__packed PendingBitArray;
}__packed PCIMSIxCapability_t;
typedef volatile struct{
	struct{
		uint32_t	Reserved1			: 2;
		uint32_t	LogicalAddressMode	: 1;
		uint32_t	RedirectionHint		: 1;
		uint32_t	Reserved2			: 8;
		uint32_t	DestinationID		: 8;
		//	0x0FEE, or the High 12 Bits of the LocalAPIC Base Address.
		uint32_t	Signature			: 12;
	}__packed	MessageAddressLow;
	uint32_t	MessageAddressHigh;
	struct{
		uint32_t	Vector		: 8;
		uint32_t	DeliveryMode: 3;
		uint32_t	Reserved1	: 3;
		uint32_t	Level		: 1;
		uint32_t	TriggerMode	: 1;
		uint32_t	Reserved2	: 16;
	}__packed	MessageData;
	struct{
		uint32_t	Masked		: 1;
		uint32_t	Reserved1	: 31;
	}__packed	VectorControl;
}__packed MSIxTableEntry_t;

//	MSI-x Table Size is encoded as N - 1
#define PCIMSIxTableSize(MessageControl)	((uint32_t)((MessageControl).TableSize) + 1)

//	Power Management (0x01). Moves a Function between D0 (On) and D3 (Off), storage controllers must be back in D0 before their Registers are accessed.
enumdef(uint8_t, PCIPowerState_e){PCIPowerD0 = 0x0, PCIPowerD1 = 0x1, PCIPowerD2 = 0x2, PCIPowerD3Hot = 0x3};
typedef volatile struct{
	uint16_t	Version							: 3;
	uint16_t	PMEClock						: 1;
	uint16_t	ImmediateReadiness				: 1;
	uint16_t	DeviceSpecificInitialization	: 1;
	uint16_t	AuxCurrent						: 3;
	uint16_t	D1Support						: 1;
	uint16_t	D2Support						: 1;
	uint16_t	PMESupportD0					: 1;
	uint16_t	PMESupportD1					: 1;
	uint16_t	PMESupportD2					: 1;
	uint16_t	PMESupportD3Hot					: 1;
	uint16_t	PMESupportD3Cold				: 1;
}__packed PCIPowerManagementCapabilities_r;
typedef volatile struct{
	//	PCIPowerState_e
	uint16_t	PowerState		: 2;
	uint16_t	Reserved1		: 1;
	//	If set, the Function keeps its configuration across D3hot -> D0
	uint16_t	NoSoftReset		: 1;
	uint16_t	Reserved2		: 4;
	uint16_t	PMEEnable		: 1;
	uint16_t	DataSelect		: 4;
	uint16_t	DataScale		: 2;
	uint16_t Write1ToClear	PMEStatus	: 1;
}__packed PCIPowerManagementControlStatus_r;
typedef volatile struct{
	PCICapabilitiesHeader_t				Header;
	PCIPowerManagementCapabilities_r	Capabilities;
	PCIPowerManagementControlStatus_r	ControlStatus;
	uint8_t								BridgeSupportExtensions;
	uint8_t								Data;
}__packed PCIPowerManagementCapability_t;

//	Vendor Specific (0x09). Length is in Bytes, includes the Header. Used by e.g VirtIO Devices
typedef volatile struct{
	PCICapabilitiesHeader_t	Header;
	uint8_t					Length;
}__packed PCIVendorSpecificCapability_t;
//	Subsystem Vendor ID (0x0D)
typedef volatile struct{
	PCICapabilitiesHeader_t	Header;
	uint16_t				Reserved1;
	uint16_t				SubsystemVendorID, 
							SubsystemID;
}__packed PCISubsystemIDCapability_t;
//	Conventional PCI Advanced Features (0x13). Function Level Reset for Functions that are not PCIe
typedef volatile struct{
	PCICapabilitiesHeader_t	Header;
	uint8_t					Length;
	struct{
		uint8_t	TransactionsPendingCapable	: 1;
		uint8_t	FunctionLevelResetCapable	: 1;
		uint8_t	Reserved1					: 6;
	}__packed				Capabilities;
	struct{
		uint8_t	InitiateFunctionLevelReset	: 1;
		uint8_t	Reserved1					: 7;
	}__packed				Control;
	struct{
		uint8_t	TransactionsPending			: 1;
		uint8_t	Reserved1					: 7;
	}__packed				Status;
}__packed PCIAdvancedFeaturesCapability_t;

//	SATA Data/Index Configuration (0x12). Tells software where an AHCI HBA's Index/Data Register Pair is.
enumdef(uint8_t, PCISATABARLocation_e){
	PCISATABAR0 = 0x4, PCISATABAR1 = 0x5, PCISATABAR2 = 0x6, PCISATABAR3 = 0x7, PCISATABAR4 = 0x8, PCISATABAR5 = 0x9, 
	//	Located in Configuration Space, BAROffset is relative to the start of this Capability
	PCISATAConfigurationSpace = 0xF
};
typedef volatile struct{
	PCICapabilitiesHeader_t	Header;
	struct{
		uint16_t	MinorRevision	: 4;
		uint16_t	MajorRevision	: 4;
		uint16_t	Reserved1		: 8;
	}__packed				Revision;
	struct{
		//	PCISATABARLocation_e
		uint32_t	BARLocation		: 4;
		//	In Dwords
		uint32_t	BAROffset		: 20;
		uint32_t	Reserved1		: 8;
	}__packed				IndexData;
}__packed PCISATACapability_t;

LibAPI uint8_t PCIMSIMessageVal(uint8_t cnt);
LibAPI uint8_t PCIMSIMessageCount(uint8_t val);
LibAPI uint64_t __noinline PCIeBSFO(uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset);

//	Compile-time layout checks. Define PCI_NO_LAYOUT_ASSERTS to disable them, e.g if the compiler lays out Bit-Fields differently.
// #ifndef PCI_NO_LAYOUT_ASSERTS
// #define PCILayoutAssert(T, Size)	_Static_assert(sizeof(T) == (Size), #T " has an incorrect size")
// PCILayoutAssert(PCICommand_r, 2);
// PCILayoutAssert(PCIStatus_r, 2);
// PCILayoutAssert(PCIDevice_t, 16);
// PCILayoutAssert(PCICapabilitiesHeader_t, 2);
// PCILayoutAssert(PCICapablitiesVersion1_t, 0x24);
// PCILayoutAssert(PCICapablitiesVersion2_t, 0x3C);
// PCILayoutAssert(PCIMSIMessageControl_r, 2);
// PCILayoutAssert(PCIMSICapability_t, 0x18);
// PCILayoutAssert(PCIMSIxCapability_t, 12);
// PCILayoutAssert(MSIxTableEntry_t, 16);
// PCILayoutAssert(PCIPowerManagementCapability_t, 8);
// PCILayoutAssert(PCISubsystemIDCapability_t, 8);
// PCILayoutAssert(PCIAdvancedFeaturesCapability_t, 6);
// PCILayoutAssert(PCISATACapability_t, 8);
// #endif