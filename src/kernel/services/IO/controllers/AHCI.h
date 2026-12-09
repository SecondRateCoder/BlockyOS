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

#define ATA_DEV_BUSY            0x80
#define ATA_DEV_DRQ             0x08
#define AHCI_TRANSFERBLOCKSIZE	nKB(8)

#define AHCIMaxPorts			(32)

#define HBA_PxCMD_ST    	    0x0001
#define HBA_PxCMD_FRE   	    0x0010
#define HBA_PxCMD_FR    	    0x4000
#define HBA_PxCMD_CR    	    0x8000

#define AHCI_DEV_NULL 0
#define AHCI_DEV_SATA 1
#define AHCI_DEV_SEMB 2
#define AHCI_DEV_PM 3
#define AHCI_DEV_SATAPI 4

#define HBA_PORT_IPM_ACTIVE 1
#define HBA_PORT_DET_PRESENT 3

//	SATA drive
#define	SATA_SIG_ATA	0x00000101
//	SATAPI drive
#define	SATA_SIG_ATAPI	0xEB140101
//	Enclosure management bridge
#define	SATA_SIG_SEMB	0xC33C0101
//	Port multiplier
#define	SATA_SIG_PM	0x96690101

enumdef(uint8_t, GenericDiskCommand_e, UsableDiskCommand_e){
	IDENTIFY_DEVICE = 0xEC, 
	AHCI_BIST = 0x58, 
	//	48-bit LBA
	READ_DMA_EXT = 0x25, 
	//	48-bit LBA
	WRITE_DMA_EXT = 0x35, 
	//	Instructs the drive to write any cached volatile data safely onto the physical storage media
	FLUSH_CACHE = 0xE7, FLUSH_CACHE_EXT = 0xEA, 
	//	Native Command Queuing DMA
	READ_FPDMA_QUEUED = 0x60, 
	//	Native Command Queuing DMA
	WRITE_FPDMA_QUEUED = 0x61, 
	//	Used for optical media devices (CD/DVD/Blu-ray drives) attached to an AHCI port, 
	//		wrapping SCSI command blocks inside SATA packets.
	OPTICAL_PACKET = 0xA0
};
enumdef(uint8_t, AHCIDevicePortICC_e){
	NoopICC = 0, ActiveICC = 0x01, PartialICC = 0x02, 
	SlumberICC = 0x06, DevSleepICC = 0x08
};

//	Data payload is sent and received through PRDT (Physical Region Descriptor Table)
typedef volatile struct{
	//	0x00, command list base address, 1K-byte aligned
	uint32_t CommandListBaseLow, CommandListBaseHigh;
	//	0x08, FIS base address, 256-byte aligned.
	//	physical  address  for  received FISes
	uint32_t FISBaseLow, FISBaseHigh;
	//	0x10, interrupt status
	struct{
		uint32_t	D2HFISTransferred				: 1;
		uint32_t	PIOFISTransferred				: 1;
		uint32_t	DMAFISTransferred				: 1;
		uint32_t	SetDeviceBitsFISTransferred		: 1;
		uint32_t	UnknownFISRecieved				: 1;
		uint32_t	InterruptablePRD				: 1;
		uint32_t	PortConnectStatusChange			: 1;
		uint32_t	DeviceMechanicalPresenceChange	: 1;
		uint32_t									: 14;
		uint32_t	PhyRdyStatusChange				: 1;
		uint32_t	IncorrectPortMultiplierStatus	: 1;
		uint32_t	DataRequestOverflow				: 1;
		uint32_t									: 1;
		uint32_t	InterfaceNonFatalErrorStatus	: 1;
		uint32_t	InterfaceFatalErrorStatus		: 1;
		uint32_t	HostBusDataErrorStatus			: 1;
		uint32_t	HostBusFatalErrorStatus			: 1;
		uint32_t	TaskFileErrorStatus				: 1;
		uint32_t	ColdPortDetectStatus			: 1;
	}__packed InterruptStatus;
	//	0x14, interrupt enable
	struct{
		uint32_t	D2HFISTransferred				: 1;
		uint32_t	PIOFISTransferred				: 1;
		uint32_t	DMAFISTransferred				: 1;
		uint32_t	SetDeviceBitsFISTransferred		: 1;
		uint32_t	UnknownFISRecieved				: 1;
		uint32_t	InterruptablePRD				: 1;
		uint32_t	PortConnectStatusChange			: 1;
		uint32_t	DeviceMechanicalPresenceChange	: 1;
		uint32_t									: 14;
		uint32_t	PhyRdyStatusChange				: 1;
		uint32_t	IncorrectPortMultiplierStatus	: 1;
		uint32_t	DataRequestOverflow				: 1;
		uint32_t									: 1;
		uint32_t	InterfaceNonFatalErrorStatus	: 1;
		uint32_t	InterfaceFatalErrorStatus		: 1;
		uint32_t	HostBusDataErrorStatus			: 1;
		uint32_t	HostBusFatalErrorStatus			: 1;
		uint32_t	TaskFileErrorStatus				: 1;
		uint32_t	ColdPortDetectStatus			: 1;
	}__packed InterruptEnable;
	//	0x18, command and status
	struct{
		uint32_t	Start							: 1;
		uint32_t	SpinUp							: 1;
		uint32_t	PowerOn							: 1;
		uint32_t	CommandListOverride				: 1;
		uint32_t	FISReciveEnable					: 1;
		uint32_t									: 3;
		uint32_t	CurrentCommandSlot				: 5;
		uint32_t	MechanicalPresenceSwitchState	: 1;
		uint32_t	FISRecieveInProgress			: 1;
		uint32_t	CommandListInProgress			: 1;
		uint32_t	ColdPresenceState				: 1;
		uint32_t	PortMultiplierAttached			: 1;
		uint32_t	HotPlugCapable					: 1;
		uint32_t	MechanicalPresenceSwitchAttached: 1;
		uint32_t	ColdPresenceDetectionCapable	: 1;
		uint32_t	ExternalSATAPort				: 1;
		uint32_t	PortMultiplierFISSwitchCapable	: 1;
		uint32_t	AutoPartialToSlumberStateCapable: 1;
		uint32_t	IsATAPIPort						: 1;
		uint32_t	LEDOnATAPIPortEnable			: 1;
		uint32_t	AggressiveLinkPowerManagement	: 1;
		uint32_t	AggressiveSlumber				: 1;
		uint32_t	InterfaceCommunicationControl	: 1;
	}__packed CommandStatus;
	//	0x1C, Reserved
	uint32_t rsv0;
	//	0x20, task file data
	union{
		uint32_t		Raw;
		struct{
			uint32_t	TransferError		: 1;
			uint32_t						: 2;
			uint32_t	DataTransferRequest	: 1;
			uint32_t						: 3;
			uint32_t	InterfaceBusy		: 1;
			uint32_t	ErrorVal			: 8;
			uint32_t						: 16;
		}__packed;
	}TaskFileData;
	//	0x24, signature
	uint32_t Signature;
	//	0x28, SATA status (SCR0:SStatus)
	uint32_t SATAStatus;
	//	0x2C, SATA control (SCR2:SControl)
	uint32_t SATAControl;
	//	0x30, SATA error (SCR1:SError)
	uint32_t SATAError;
	//	0x34, SATA active (SCR3:SActive)
	uint32_t SATAActive;
	//	0x38, command issue
	uint32_t CommandIssue;
	//	0x3C, SATA notification (SCR4:SNotification)
	uint32_t SATANotification;
	//	0x40, FIS-based switch control
	uint32_t FISBaseSwitchControl;
	//	0x44 ~ 0x6F, Reserved
	uint32_t rsv1[11];
	//	0x70 ~ 0x7F, vendor specific
	uint32_t Vendor[4];
}__packed HBADevicePort_t;

enumdef(uint8_t, HBAHostCapabilityISS_e){
	//	1.5 GBps
	Gen1ISS = 0x1, 
	//	3 GBps
	Gen2ISS = 0x2, 
	//	6 GBps
	Gen3ISS = 0x3
};
typedef const volatile struct{
	uint32_t		NumberOfPorts					: 5;
	uint32_t		ExternalSATA					: 1;
	uint32_t		EnclosureManagement				: 1;
	uint32_t		CoalescingCommandCompletion		: 1;
	uint32_t		NumberOfCommandSlots			: 5;
	uint32_t		PartialStateCapable				: 1;
	uint32_t		SlumberStateCapable				: 1;
	uint32_t		PIOMultipleDRQBlock				: 1;
	uint32_t		FISbaseSwitchingSupport			: 1;
	uint32_t		PortMultiplier					: 1;
	uint32_t		SupportsAHCIModeOnly			: 1;
	uint32_t		InterfaceSpeedSupport			: 4;
	uint32_t		CommandListOverride				: 1;
	uint32_t		ActivityLED						: 1;
	uint32_t		AggressiveLinkPowerManagement	: 1;
	uint32_t		StaggeredSpinUp					: 1;
	uint32_t		MechanicalPresenceSwitch		: 1;
	uint32_t		SNotificationRegister			: 1;
	uint32_t		NativeCommandQueueing			: 1;
	uint32_t		_64BitAddressing				: 1;
}__packed HBAHostCapability_r;
typedef const volatile struct{
	uint32_t		HandoffCapable					: 1;
	uint32_t		NVMHCIPresent					: 1;
	uint32_t		AutoPartialSlumberTransition	: 1;
	uint32_t		DeviceSleepCapable				: 1;
	uint32_t		AggressiveDeviceSleepManagement	: 1;
	uint32_t		DevSleepEntranceSlumberOnly		: 1;
	uint32_t										: 26;
}__packed HBAHostCapabilitiesExtended_r;
typedef volatile struct{
	uint32_t Write1ToClear	HBAReset				: 1;
	uint32_t 				InterruptEnable			: 1;
	const uint32_t			MSI_SingleMessageRevert	: 1;
	uint32_t				Reserved1				: 28;
	//	If CAP.SupportsAHCIModeOnly is '0', then GHC.AE shall be read-write and shall have a reset value of '0'. 
	//	If CAP.SupportsAHCIModeOnly is '1', then AE shall be read-only and shall have a reset value of '1'
	uint32_t				AHCIEnable				: 1;
}__packed HBAGlobalHostControl_r;
typedef volatile struct{
	uint32_t	Enable				: 1;
	uint32_t	Reserved1			: 2;
	//	Specifies the interrupt used by the CCC feature. This interrupt must be marked as unused in the Ports Implemented (PI) register by the corresponding bit being set to ‘0’. 
	//	Thus, the CCC interrupt corresponds to the interrupt for an unimplemented port on the controller. 
	//	When a CCC interrupt occurs, the IS.IPS[INT] bit shall be asserted to ‘1’. This field also specifies the interrupt vector used for MSI.
	uint32_t	Interrupt			: 5;
	uint32_t	CommandCompletions	: 8;
	//	Accuracy will be within 5%.
	uint32_t	TimeoutValue1MS		: 16;
}__packed HBACommandCompletionCoalescingControl_r;
typedef volatile struct{
	uint32_t Write1ToClear	MessageRecieved		: 1;
	uint32_t				Reserved1			: 7;
	uint32_t				TransmitMessage		: 1;
	uint32_t				Reset				: 1;
	uint32_t				Reserved2			: 6;
	uint32_t				LEDMessageType		: 1;
	uint32_t				SAFTEMessageType	: 1;
	uint32_t				SES2MessageType		: 1;
	uint32_t				SGPIOMessageType	: 1;
	uint32_t				SingleMessageBuffer	: 1;
	uint32_t				TransmitOnly		: 1;
	uint32_t				HardwareActivityLED	: 1;
	uint32_t				PortMultiplierEnable: 1;
	uint32_t				Reserved3			: 4;
}__packed HBAEnclosureManagementControl_r;

//	A controller can support up to 32 ports. 
//	HBA memory registers can be divided into two parts: Generic Host Control registers and Port Control registers. 
//	Generic Host Control registers controls the behavior of the whole controller, while each port owns its own set of Port Control registers. 
//	The actual ports a controller supported and implemented can be calculated from the Capacity register (HBA_MEM.cap) and the Port Implemented register (HBA_MEM.pi). 
//		Each port can attach a single SATA device. 
//		Host sends commands to the device using Command List and device delivers information to the host using Received FIS structure. 
//		They are located at HBA_PORT.clb/clbu, and HBA_PORT.fb/fbu. 
//		The most important part of AHCI initialization is to set correctly these two pointers and the data structures they point to. 
//		Each port points to a Command List which contains the actual command to process.
typedef volatile struct{
	// 0x00 - 0x2B, Generic Host Control
	// 0x00, Host capability
	HBAHostCapability_r						HostCapability;
	// 0x04, Global host control
	HBAGlobalHostControl_r					GlobalHostControl;
	// 0x08, Interrupt status
	//		There are four kinds of FIS which may be sent to the host by the device. 
	//		When an FIS has been copied into the host specified memory, an according bit will be set.
	uint32_t								InterruptStatus;
	// 0x0C, Port implemented
	uint32_t								PortImplementedBitmask;
	// 0x10, Version
	uint32_t								Version;
	// 0x14, Command completion coalescing control
	HBACommandCompletionCoalescingControl_r	CommandCompletionCoalescingControl;
	// 0x18, Command completion coalescing ports
	uint32_t								CommandCompletionCoalescingPorts;
	// 0x1C, Enclosure management location
	uint32_t								EnclosureManagementLocation;
	// 0x20, Enclosure management control
	HBAEnclosureManagementControl_r			EnclosureManagementControl;
	// 0x24, Host capabilities extended
	HBAHostCapabilitiesExtended_r			HostCapabilitiesExt;
	// 0x28, BIOS/OS handoff control and status
	uint32_t								HandoffControlStatus;
	
	// 0x2C - 0x9F, Reserved
	uint8_t									rsv[0xA0-0x2C];
	
	// 0xA0 - 0xFF, Vendor specific registers
	uint8_t									Vendor[0x100-0xA0];
	
	// 0x100 - 0x10FF, Port control registers
	// 1 ~ 32
	HBADevicePort_t							Ports[AHCIMaxPorts];
}__packed HBAMemorySpace_t;

typedef volatile struct{
	uint8_t		CommandFISDWORDLength	: 5;		
	// ATAPI
	uint8_t		ATAPIbit				: 1;		
	// Write, 1: H2D, 0: D2H
	uint8_t		WriteFlag				: 1;		
	// Prefetchable
	uint8_t		Prefetchable			: 1;		
	// Reset
	uint8_t		Reset					: 1;		
	// BIST
	uint8_t		BIST					: 1;		
	// Clear busy upon R_OK
	uint8_t		ClearBusy				: 1;		
	// Reserved
	uint8_t  	Reserved1				: 1;		
	// Port multiplier port
	uint8_t		PortMultiplier			: 4;		
	// Physical region descriptor table length in entries
	uint16_t	PRDTableLength;
	// Physical region descriptor byte count transferred
	uint32_t	PRDTableByteCount;		
	// Command table descriptor base address
	uint64_t	CommandTableBase;
	// Reserved
	uint32_t rsv1[4];
}__packed HBACommandHeader_t;

typedef struct{
	uint32_t 		DataBaseLow, DataBaseHigh;
	//	Reserved
	uint32_t		rsv;
	struct{
		//	Byte count, 4M max
		uint32_t	DataByteCount				: 22;
		//	Reserved
		uint32_t	Reserved2					: 9;
		//	Interrupt on completion
		uint32_t	CompletionInterruptEnable	: 1;
	}DWORD3;
}__packed HBAPRDEntry_t;
typedef struct{
	//	0x00
	//	The structure that describes a Command/Function.
	//	Command FIS
	uint8_t								CommandFISStruct[64];
	//	ATAPI command, 12 or 16 bytes
	uint8_t								ATAPICommand[16];
	//	Reserved
	uint8_t								rsv[48];

	// 0x80
	HBAPRDEntry_t	Table[];	// Physical region descriptor table entries, 0 ~ 65535
}__packed HBASubCommandDescriptor_t;

enumdef(uint8_t, AHCIFrameInformationStructureType_e){
	//	Register FrameInformationStructure - host to device
	AHCIH2D_FIS						= 0x27, 
	//	Register FrameInformationStructure - device to host
	AHCID2H_FIS						= 0x34, 
	//	DMA activate FrameInformationStructure - device to host
	AHCID2HDirectMemoryAccess_FIS		= 0x39, 
	//	DMA setup FrameInformationStructure - bidirectional
	AHCIBidirectionalDirectMemoryAccess_FIS		= 0x41, 
	//	Data FrameInformationStructure - bidirectional
	AHCIBidirectionalData_FIS					= 0x46, 
	//	BIST activate FrameInformationStructure - bidirectional
	AHCIBidirectionalBootInfoSelfTest_FIS		= 0x58, 
	//	PIO setup FrameInformationStructure - device to host
	AHCID2HProgrammedInputOutput_FIS	= 0x5F, 
	//	Set device bits FrameInformationStructure - device to host
	AHCID2HDeviceBits_FIS				= 0xA1, 
};
#define MaxRegisterSize	\
	__max(sizeof(AHCISetDeviceBits_t), __max(sizeof(AHCIBidirectionalBist_t), \
		__max(sizeof(AHCIH2D_t), __max(sizeof(AHCID2H_t), \
			__max(sizeof(AHCIBidirectionalData_t), __max(sizeof(AHCID2HProgrammableInputOutput_t), \
				sizeof(AHCID2HDirectMemoryAccess_t)))))))

typedef struct{
	struct{
		AHCIFrameInformationStructureType_e   Type;
		uint8_t                             PortMultiplier  : 4;
		uint8_t                                             : 2;
		uint8_t                             Notification    : 1; // N_B (Notification) bit
		uint8_t                             Interrupt       : 1;
		uint8_t                             StatusLow       : 3; // ATA Status nibble low
		uint8_t                                             : 1;
		uint8_t                             StatusHigh      : 3; // ATA Status nibble high
		uint8_t                                             : 1;
	}DWORD0;
	uint32_t                                ErrorAndActiveBits; // Error / SActive data mask
}__packed AHCISetDeviceBits_t;

// 2. BIST Activate FIS (Type 0x58) - Bidirectional / Diagnostic
typedef struct{
	struct{
		AHCIFrameInformationStructureType_e	Type;
		uint8_t                             PortMultiplier  : 4;
		uint8_t                                             : 4;
		uint16_t							BistFlags;		// BIST pattern/control flags
	}DWORD0;
	uint32_t								DataWord1;		// Diagnostic pattern data
} __packed AHCIBidirectionalBist_t;

//	A host to device register FIS is used by the host to send command or control to a device. 
//	As illustrated in the following data structure, it contains the IDE registers such as command, 
//		LBA, device, feature, count and control. An ATA command is constructed in this structure and issued to the device. 
//	All reserved fields in an FIS should be cleared to zero. 
typedef struct{
	struct{
		AHCIFrameInformationStructureType_e	Type;
		uint8_t								PortMultiplier	: 4;
		uint8_t												: 3;
		//	1: Command, 0: Control
		uint8_t								CommandOrControl: 1;
		UsableDiskCommand_e					Command;
		uint8_t								FeatureLow;
	}DWORD0;
	struct{
		uint8_t  							LBA0;
		uint8_t								LBA1;
		uint8_t								LBA2;
		uint8_t								Device;
	}DWORD1;
	struct{
		uint8_t								LBA3;
		uint8_t								LBA4;
		uint8_t								LBA5;
		uint8_t								FeatureHigh;
	}DWORD2;
	struct{
		uint16_t							Count;
		uint8_t								IsochronousCommandCompletion;
		uint8_t								Control;
	}DWORD3;
	uint32_t								Reserved;
}__packed AHCIH2D_t;

//	A device to host register FIS is used by the device to notify the host that some ATA register has changed. 
//	It contains the updated task files such as status, error and other registers. 
typedef struct{
	struct{
		AHCIFrameInformationStructureType_e	Type;
		uint8_t								PortMultiplier	: 4;
		uint8_t								Reserved1		: 2;
		uint8_t								Interrupt		: 1;
		uint8_t								Reserved2		: 1;
		uint8_t								Status;
		uint8_t								Error;
	}DWORD0;
	struct{
		uint8_t  							LBA0;
		uint8_t								LBA1;
		uint8_t								LBA2;
		uint8_t								Device;
	}DWORD1;
	struct{
		uint8_t								LBA3;
		uint8_t								LBA4;
		uint8_t								LBA5;
		uint8_t								FeatureHigh;
	}DWORD2;
	struct{
		uint8_t								CountLow;
		uint8_t								CountHigh;
		uint8_t								IsochronousCommandCompletion;
		uint16_t							Reserved;
	}DWORD3;
	uint32_t								Reserved;
}__packed AHCID2H_t;

//	This FIS is used by the host or device to send data payload. The data size can be varied. 
typedef struct{
	AHCIFrameInformationStructureType_e		Type;
	uint8_t									PortMultiplier	: 4;
	uint8_t									Reserved1		: 4;
	uint16_t  								Reserved;
	uint32_t 								Payload[];
}__packed AHCIBidirectionalData_t;

//	This FIS is used by the device to tell the host that it’s about to send or ready to receive a PIO data payload. 
typedef struct{
	struct{
		AHCIFrameInformationStructureType_e	Type;
		uint8_t								PortMultiplier	: 4;
		uint8_t								Reserved1		: 1;
		//	Device to Host.
		uint8_t								Direction		: 1;
		uint8_t								Interrupt		: 1;
		uint8_t								Reserved2		: 1;
		uint8_t								Status;
		uint8_t								Error;
	}DWORD0;
	struct{
		uint8_t  							LBA0;
		uint8_t								LBA1;
		uint8_t								LBA2;
		uint8_t								Device;
	}DWORD1;
	struct{
		uint8_t								LBA3;
		uint8_t								LBA4;
		uint8_t								LBA5;
		uint8_t								Reserved;
	}DWORD2;
	struct{
		uint8_t								CountLow;
		uint8_t								CountHigh;
		uint8_t								Reserved;
		uint8_t								Status;
	}DWORD3;
	uint16_t								TransferCount;
	uint16_t								Reserved;
}__packed AHCID2HProgrammableInputOutput_t;

typedef struct{
	struct{
		AHCIFrameInformationStructureType_e	Type;
		uint8_t								PortMultiplier	: 4;
		uint8_t								Reserved1		: 1;
		uint8_t								Direction		: 1;
		uint8_t								Interrupt		: 1;
		//	Auto-activate. Specifies if DMA Activate FIS is needed.
		uint8_t								AutoActivated	: 1;
		uint16_t							Reserved;
	}DWORD0;
	//	DMA Buffer Identifier. Used to Identify DMA buffer in host memory.
	//	SATA Spec says host specific and not in Spec. Trying AHCI spec might work.
	uint64_t								DMABufferID;
	uint32_t								Reserved;
	//	Aligned to 4 bytes.
	uint32_t								PayloadOffset;
	//	Aligned to 2 Bytes.
	uint32_t								PayloadSize;
	uint32_t								Reserved1;
}__packed AHCID2HDirectMemoryAccess_t;

typedef struct{
	// Word 0: General configuration flags
	uint16_t general_configuration;
	// Word 1: Number of logical cylinders
	uint16_t logical_cylinders;
	// Word 2: Specific configuration
	uint16_t specific_configuration;
	// Word 3: Number of logical heads
	uint16_t logical_heads;
	// Words 4-5
	uint16_t retired1[2];
	// Word 6: Sectors per track
	uint16_t logical_sectors_per_track;
	// Words 7-9
	uint16_t vendor_unique1[3];
	// Words 10-19: Serial number (20 ASCII chars)
	char     serial_number[20];
	// Words 20-21
	uint16_t retired2[2];
	// Word 22
	uint16_t obsolete1;
	// Words 23-26: Firmware revision (8 ASCII chars)
	char     firmware_revision[8];
	// Words 27-46: Model number (40 ASCII chars)
	char     model_number[40];
	// Word 47: Maximum sectors per interrupt
	uint16_t sectors_per_interrupt;
	// Word 48
	uint16_t double_word_not_supported;
	// Word 49: Capabilities (LBA, DMA support)
	uint16_t capabilities;
	// Word 50
	uint16_t capabilities2;
	// Word 51
	uint16_t pio_data_transfer_cycle;
	// Word 52
	uint16_t dma_data_transfer_cycle;
	// Word 53: Validity of extended data fields
	uint16_t field_validity;
	// Word 54
	uint16_t current_cylinders;
	// Word 55
	uint16_t current_heads;
	// Word 56
	uint16_t current_sectors;
	// Words 57-58: Current capacity in sectors (28-bit)
	uint32_t current_capacity_sectors;
	// Word 59: current multiple-sector setting; not the logical sector size
	uint16_t current_multi_sector_setting;
	// Words 60-61: Total user-addressable sectors (28-bit LBA)
	uint32_t lba_user_sectors_28bit;
	// Word 62
	uint16_t single_word_dma;
	// Word 63
	uint16_t multi_word_dma;
	// Word 64
	uint16_t advanced_pio_modes;
	// Word 65
	uint16_t min_mw_dma_cycle_time;
	// Word 66
	uint16_t rec_mw_dma_cycle_time;
	//	Word 67
	uint16_t min_pio_cycle_time_no_flow;
	// Word 68
	uint16_t min_pio_cycle_time_flow;
	// Words 69-74
	uint16_t reserved1[6];
	// Word 75: Maximum queue depth (NCQ)
	uint16_t queue_depth;
	// Word 76: SATA capabilities (Gen 1/2/3 speeds)
	uint16_t sata_capabilities;
	// Word 77
	uint16_t sata_additional_caps;
	// Word 78
	uint16_t sata_features_supported;
	// Word 79
	uint16_t sata_features_enabled;
	// Word 80: Major ATA version supported
	uint16_t major_version_number;
	// Word 81: Minor version
	uint16_t minor_version_number;
	// Word 82
	uint16_t command_set_supported1;
	// Word 83: Bit 10 indicates 48-bit LBA support
	uint16_t command_set_supported2;
	// Word 84
	uint16_t command_set_supported3;
	// Word 85
	uint16_t command_set_enabled1;
	// Word 86
	uint16_t command_set_enabled2;
	// Word 87
	uint16_t command_set_default;
	// Word 88: Ultra DMA modes supported/enabled
	uint16_t udma_modes;
	// Word 89
	uint16_t time_security_erase;
	// Word 90
	uint16_t time_enhanced_security;
	// Word 91
	uint16_t advanced_power_management;
	// Word 92
	uint16_t master_password_revision;
	// Word 93
	uint16_t hardware_reset_result;
	// Word 94
	uint16_t acoustic_management;
	// Word 95
	uint16_t stream_minimum_request;
	// Word 96
	uint16_t streaming_transfer_time;
	// Word 97
	uint16_t streaming_access_latency;
	// Words 98-99
	uint32_t streaming_performance;
	// Words 100-103: Total user sectors for 48-bit LBA
	uint64_t lba_user_sectors_48bit;
	// Words 104-105: Obsolete
	uint16_t obsolete2[2];
	// Word 106: Physical/logical sector size information
	uint16_t physical_logical_sector_size;
	// Word 107: Obsolete
	uint16_t obsolete3;
	// Words 108-111: World Wide Name
	uint64_t world_wide_name;
	// Words 112-115: Reserved
	uint16_t reserved2[4];
	// Word 116: Obsolete
	uint16_t obsolete4;
	// Words 117-118: Logical sector size in 16-bit words when word 106 says valid
	uint32_t logical_sector_size_words;
	// Words 119-120: Command set/feature support extensions
	uint32_t command_set_support_extensions;
	// Words 121-126: Reserved
	uint16_t reserved3[6];
	// Word 127: Removable media status notification
	uint16_t removable_media_status_notification;
	// Word 128: Drive security lock status
	uint16_t security_status;
	// Words 129-159
	uint16_t vendor_specific[31];
	// Word 160
	uint16_t cfa_power_mode;
	// Words 161-175: Reserved
	uint16_t reserved4[15];
	// Words 176-205: Current media serial number
	uint16_t current_media_serial_number[30];
	// Word 206: SCT command transport
	uint16_t sct_command_transport;
	// Words 207-208: Reserved
	uint16_t reserved5[2];
	// Word 209: Alignment of logical sectors within a physical sector
	uint16_t logical_sector_alignment;
	// Words 210-211: Write/Read/Verify sector count mode 3
	uint32_t write_read_verify_sector_count_mode3;
	// Words 212-213: Write/Read/Verify sector count mode 2
	uint32_t write_read_verify_sector_count_mode2;
	// Word 214: Non-volatile cache capabilities
	uint16_t nv_cache_capabilities;
	// Words 215-216: Non-volatile cache size
	uint32_t nv_cache_size;
	// Word 217: Nominal media rotation rate
	uint16_t nominal_media_rotation_rate;
	// Word 218: Reserved
	uint16_t reserved6;
	// Word 219: Non-volatile cache options
	uint16_t nv_cache_options;
	// Word 220: Write/Read/Verify feature set mode
	uint16_t write_read_verify_mode;
	// Word 221: Reserved
	uint16_t reserved7;
	// Words 222-223: Transport major/minor version
	uint16_t transport_major_version;
	uint16_t transport_minor_version;
	// Words 224-229: Reserved
	uint16_t reserved8[6];
	// Words 230-233: Extended number of user-addressable sectors
	uint64_t extended_user_addressable_sectors;
	// Words 234-254: Reserved/command-specific data
	uint16_t reserved9[21];
	// Word 255: Integrity word (signature and checksum)
	uint16_t integrity_word;
}__packed ATAIdentifyData_t;
typedef struct{
	// Word 0: Packet device flags / command packet size
	uint16_t general_config;
	// Words 1-9
	uint16_t reserved_1[9];
	// Words 10-19 (ASCII, byte-swapped per word)
	char     serial_number[20];
	// Words 20-22
	uint16_t reserved_20[3];
	// Words 23-26 (ASCII, byte-swapped per word)
	char     firmware_rev[8];
	// Words 27-46 (ASCII, byte-swapped per word)
	char     model_number[40];
	// Words 47-48
	uint16_t reserved_47[2];
	// Word 49: DMA, LBA, IORDY support
	uint16_t capabilities_49;
	// Word 50
	uint16_t capabilities_50;
	// Words 51-52
	uint16_t reserved_51[2];
	// Word 53: Validity of words 54-58 / 64-70 / 88
	uint16_t field_validity;
	// Words 54-62
	uint16_t reserved_54[9];
	// Word 63: Multiword DMA modes supported/selected
	uint16_t multiword_dma;
	// Word 64: PIO modes supported
	uint16_t pio_modes;
	// Word 65
	uint16_t min_mw_dma_cycle;
	// Word 66
	uint16_t rec_mw_dma_cycle;
	// Word 67
	uint16_t min_pio_no_flow;
	// Word 68
	uint16_t min_pio_iordy;
	// Words 69-79
	uint16_t reserved_69[11];
	// Word 80: Major ATA/ATAPI version
	uint16_t major_version;
	// Word 81: Minor version
	uint16_t minor_version;
	// Word 82
	uint16_t cmd_set_supported_82;
	// Word 83
	uint16_t cmd_set_supported_83;
	// Word 84
	uint16_t cmd_set_supported_84;
	// Word 85
	uint16_t cmd_set_enabled_85;
	// Word 86
	uint16_t cmd_set_enabled_86;
	// Word 87
	uint16_t cmd_set_enabled_87;
	// Word 88: Ultra DMA modes supported/selected
	uint16_t ultra_dma;
	// Words 89-254
	uint16_t reserved_89[166];
	// Word 255: Checksum (bits 0-7) and signature (bits 8-15)
	uint16_t integrity_word;
}__packed ATAPIIdentify_t;

typedef struct{
    CommonMutex_t *Mtx;
    HBADevicePort_t *Port;
    uint64_t Blocks;
} AHCIInterrupt_t;
typedef struct{
	//	Write to the BitMap based on the Relative Blocks being Transferred.
	//	Take the Entries as a Product/Dividend of the CurrentBlockAverage. 
	//	Set the Bit referecing them, 
	//		if the Bit is already set then hold until the InterruptOccurMutex is Unlocked.
	HBAMemorySpace_t *MS;
	uint64_t ActiveTransferBitmap, CurrentBlockAverage;
	CommonMutex_t AHCIInterruptOccurMutex;
	AHCIInterrupt_t DataMap[64];
}AHCIInterruptStackHeader_t;

_Static_assert(sizeof(ATAIdentifyData_t) == 512, "ATA IDENTIFY data must be 256 words");
_Static_assert(__offsetof(ATAIdentifyData_t, physical_logical_sector_size) == 212, "ATA IDENTIFY word 106 offset mismatch");
_Static_assert(__offsetof(ATAIdentifyData_t, logical_sector_size_words) == 234, "ATA IDENTIFY words 117-118 offset mismatch");

typedef struct{
	HBAMemorySpace_t*Space;
	HBADevicePort_t	*Port;
}AHCIHandle_t;

LibAPI ISRCallbackDefinition(AHCIHandler);
LibAPI bool HBAStartCmd(HBADevicePort_t *port);
LibAPI bool HBAStopCmd(HBADevicePort_t *port);
LibAPI bool HBAStopAll(HBADevicePort_t *port);
LibAPI bool AHCIReleaseCommandHeader(HBACommandHeader_t *In);
LibAPI AHCIHandle_t ConfigureAHCIController(PCIDeviceID_t *DS, uint32_t DevEnableBitmask, uint32_t N, uint32_t *PortTypePreference, uint64_t PTPLength);
LibAPI void AHCIInitSpinnableMutex(uint64_t BlockCount, CommonMutex_t *Mtx, HBADevicePort_t *Port);
LibAPI bool __noinline AHCITriggerCommand(HBAMemorySpace_t *MS, HBADevicePort_t *Port, const HBACommandHeader_t *Cmd);
LibAPI HBACommandHeader_t *__noinline AHCIPostBIST(HBAMemorySpace_t *MS, HBADevicePort_t *Port);
LibAPI void __noinline AHCIPostReset(HBAMemorySpace_t *MS, HBADevicePort_t *Port);
LibAPI HBACommandHeader_t *AHCIPostIdentify(HBAMemorySpace_t *MS, HBADevicePort_t *Port, ATAIdentifyData_t *Out);
LibAPI uint64_t AHCIPortLBS(HBAMemorySpace_t *MS, HBADevicePort_t *Port);
LibAPI HBACommandHeader_t **AHCIPostRead(HBAMemorySpace_t *MS, HBADevicePort_t *Port, uint64_t Address, uint64_t Virtual, uint64_t DWords, uint32_t *TabCnt);
LibAPI HBACommandHeader_t **AHCIPostWrite(HBAMemorySpace_t *MS, HBADevicePort_t *Port, uint64_t Address, uint64_t Virtual, uint64_t DWords, uint32_t *TabCnt);
LibAPI void AHCISpinPort(HBAMemorySpace_t *MS, HBADevicePort_t *Port, HBACommandHeader_t *Cmd, bool Stop, CommonMutex_t *SpinnableMtx);
LibAPI uint64_t AHCIPortLBS(HBAMemorySpace_t *MS, HBADevicePort_t *Port);