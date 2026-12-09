#pragma once

//*	Adapted from (https://wiki.osdev.org/PCI#Command_Register)

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "PCI.h"

#define CmpDID(DS0, DS1)		((DS0).ClassCode == (DS1).ClassCode && (DS0).ProgIF == (DS1).ProgIF && (DS0).SubClass == (DS1).SubClass && (DS0).RevisionID >= (DS1).RevisionID)

//	Configuration Space Layout
//		0x000 - 0x0FF:	PCI Configuration Space, reachable through BOTH 0xCF8/0xCFC and ECAM.
//						Header (0x00 - 0x3F), then the Standard Capabilities List, which is entered through the pointer at 0x34 (PCICapabilitiesOffset).
//		0x100 - 0xFFF:	PCIe Extended Configuration Space, reachable through ECAM (MCFG) only.
//						The Extended Capabilities List always begins at 0x100.
#define PCIConfigSpaceSize						(0x100)
#define PCIeConfigSpaceSize						(0x1000)
#define PCIStandardCapabilitiesMinOffset		(0x40)
#define PCIeExtendedCapabilitiesOffset			(0x100)
//	Upper bounds on a well formed list, used to stop on cyclic (corrupt) lists.
#define PCIStandardCapabilitiesMaxCount			((PCIConfigSpaceSize - PCIStandardCapabilitiesMinOffset) / 4)
#define PCIeExtendedCapabilitiesMaxCount		((PCIeConfigSpaceSize - PCIeExtendedCapabilitiesOffset) / 8)

//	PCIe Extended Capability IDs. 16-bit IDs, found by walking the Extended Capabilities List, which starts at 0x100.
//	These are NOT Standard Capability IDs (PCICapabilityID_e in PCI.h): the two ID spaces overlap, e.g 0x10 is SR-IOV here, but the PCI Express Capability in the Standard List.
enumdef(uint16_t, PCIeCapabilityID_e){
	PCIeNullCapability								= 0x0000, 
	//	Called PCIAdvancedErrorReporting for compatibility
	PCIAdvancedErrorReporting						= 0x0001, 
	PCIeVirtualChannel								= 0x0002, 
	PCIeDeviceSerialNumber							= 0x0003, 
	PCIePowerBudgeting								= 0x0004, 
	PCIeRootComplexLinkDeclaration					= 0x0005, 
	PCIeRootComplexInternalLinkControl				= 0x0006, 
	PCIeRootComplexEventCollectorAssociation		= 0x0007, 
	PCIeMultiFunctionVirtualChannel					= 0x0008, 
	PCIeVirtualChannelWithMFVC						= 0x0009, 
	PCIeRCRBHeader									= 0x000A, 
	PCIeVendorSpecificExtended						= 0x000B, 
	PCIeConfigurationAccessCorrelation				= 0x000C, 
	PCIeAccessControlServices						= 0x000D, 
	PCIeAlternativeRoutingIDInterpretation			= 0x000E, 
	PCIeAddressTranslationServices					= 0x000F, 
	PCISRIOVExtendedCapabilities					= 0x0010, 
	PCIeMultiRootIOV								= 0x0011, 
	PCIeMulticast									= 0x0012, 
	PCIePageRequestInterface						= 0x0013, 
	PCIeResizableBAR								= 0x0015, 
	PCIeDynamicPowerAllocation						= 0x0016, 
	PCIeTPHRequester								= 0x0017, 
	PCIeLatencyToleranceReporting					= 0x0018, 
	PCIeSecondaryCapabilities						= 0x0019, 
	PCIePMUX										= 0x001A, 
	PCIePASID										= 0x001B, 
	PCIeLNRequester									= 0x001C, 
	PCIeDownstreamPortContainment					= 0x001D, 
	PCIeL1PMSubstates								= 0x001E, 
	PCIePrecisionTimeMeasurement					= 0x001F, 
	PCIeMPCIe										= 0x0020, 
	PCIeFRSQueueing									= 0x0021, 
	PCIeReadinessTimeReporting						= 0x0022, 
	PCIeDesignatedVendorSpecific					= 0x0023, 
	PCIeVFResizableBAR								= 0x0024, 
	PCIeDataLinkFeature								= 0x0025, 
	PCIePhysicalLayer16GT							= 0x0026, 
	PCIeLaneMarginingAtReceiver						= 0x0027, 
	PCIeHierarchyID									= 0x0028, 
	PCIeNativePCIeEnclosureManagement				= 0x0029, 
	PCIePhysicalLayer32GT							= 0x002A, 
	PCIeAlternateProtocol							= 0x002B, 
	PCIeSystemFirmwareIntermediary					= 0x002C, 
};

typedef volatile struct{
	uint32_t	CAPID		: 16;
	uint32_t	Version		: 4;
	uint32_t	Next		: 12;
}__packed PCIeExtendedCapabilitiesHeader_t;

//	Capability Header Access
//	The Standard and Extended Capability Headers are different formats, and the only reliable way to tell them apart is WHERE the header was read from,
//		NOT whether the machine has MCFG (IsPCIe()), a PCIe machine still has a Standard List in the first 256 Bytes.
//		A Standard Capability always lives below 0x100, an Extended Capability always at or above 0x100.
//
//		Standard Header (read at offset < 0x100)	Extended Header (read at offset >= 0x100)
//		[7:0]	CAPID								[15:0]	CAPID
//		[15:8]	Next (bits [1:0] reserved)			[19:16]	Version
//		[31:16]	Capability Specific					[31:20]	Next (bits [1:0] reserved)
//
//	The header is ALWAYS the low bytes of the first Dword. Do not shift it: (hdr << 16) discards it, (hdr >> 16) selects the Capability Specific Register that follows it.
static inline bool PCIeCapOffsetIsExtended(uint16_t offset){return offset >= PCIeExtendedCapabilitiesOffset;}
//	An absent Extended List reads back as all 0s or all 1s at 0x100.
static inline bool PCICapHeaderEmpty(uint32_t hdr){return hdr == 0 || hdr == UINT32_MAX;}
static inline uint16_t _PCIeCapProp_CAPID(uint32_t hdr, uint16_t offset){return PCIeCapOffsetIsExtended(offset)? (uint16_t)(hdr & 0xFFFF): (uint16_t)(hdr & 0xFF);}
static inline uint16_t _PCIeCapProp_Next(uint32_t hdr, uint16_t offset){return PCIeCapOffsetIsExtended(offset)? (uint16_t)((hdr >> 20) & 0xFFC): (uint16_t)((hdr >> 8) & 0xFC);}
//	Only Extended Headers have a Version, Standard Headers return 0
static inline uint8_t _PCIeCapProp_Version(uint32_t hdr, uint16_t offset){return PCIeCapOffsetIsExtended(offset)? (uint8_t)((hdr >> 16) & 0xF): 0;}
//	CAP:	The raw Dword read at OFFSET (a uint32_t, not a struct).
//	OFFSET:	The Configuration Space offset CAP was read from.
//	PROP:	CAPID, Next or Version
#define PCIeCapProp(CAP, OFFSET, PROP)	_PCIeCapProp_##PROP((uint32_t)(CAP), (uint16_t)(OFFSET))
//	Offset of the Capability following the one at OFFSET, one walk across BOTH lists. 0 ends the walk.
//		Standard List ends (Next == 0)	-> 0x100 if ECAM can reach it, else 0. The Header at 0x100 must then be checked with PCICapHeaderEmpty().
//		Extended List ends (Next == 0)	-> 0
//		A Next that points outside its own list is treated as the end of that list.
static inline uint16_t PCIeCapNextOffset(uint32_t hdr, uint16_t offset, bool ecam){
	const uint16_t next = _PCIeCapProp_Next(hdr, offset);
	if(PCIeCapOffsetIsExtended(offset)){return next >= PCIeExtendedCapabilitiesOffset? next: 0;}
	if(next >= PCIStandardCapabilitiesMinOffset){return next;}
	return ecam? PCIeExtendedCapabilitiesOffset: 0;
}
#define PCIeCapNext(CAP, OFFSET, ECAM)	PCIeCapNextOffset((uint32_t)(CAP), (uint16_t)(OFFSET), (ECAM))

//*	Errors

//	Uncorrectable Error Status, Mask and Severity share this layout. Status bits are RW1CS (write 1 to clear).
//	In Severity, a set bit means the error is Fatal, otherwise it is Non-Fatal.
typedef volatile union{
	uint32_t	Raw;
	struct{
		uint32_t	Undefined						: 1;
		uint32_t	Reserved1						: 3;
		uint32_t	DataLinkProtocolError			: 1;
		uint32_t	SurpriseDownError				: 1;
		uint32_t	Reserved2						: 6;
		uint32_t	PoisonedTLP						: 1;
		uint32_t	FlowControlProtocolError		: 1;
		uint32_t	CompletionTimeout				: 1;
		uint32_t	CompleterAbort					: 1;
		uint32_t	UnexpectedCompletion			: 1;
		uint32_t	ReceiverOverflow				: 1;
		uint32_t	MalformedTLP					: 1;
		uint32_t	ECRCError						: 1;
		uint32_t	UnsupportedRequest				: 1;
		uint32_t	ACSViolation					: 1;
		uint32_t	UncorrectableInternalError		: 1;
		uint32_t	MCBlockedTLP					: 1;
		uint32_t	AtomicOpEgressBlocked			: 1;
		uint32_t	TLPPrefixBlocked				: 1;
		uint32_t	PoisonedTLPEgressBlocked		: 1;
		//	Newer revisions of the specification define DMWr Egress Blocked, IDE Check Failed, Misrouted IDE TLP, PCRC Check Failed and TLP Translation Egress Blocked here.
		uint32_t	Reserved3						: 5;
	}__packed;
}__packed PCIAERUncorrectableError_r;
//	Correctable Error Status and Mask share this layout. Status bits are RW1CS.
typedef volatile union{
	uint32_t	Raw;
	struct{
		uint32_t	ReceiverError					: 1;
		uint32_t	Reserved1						: 5;
		uint32_t	BadTLP							: 1;
		uint32_t	BadDLLP							: 1;
		uint32_t	ReplayNumRollover				: 1;
		uint32_t	Reserved2						: 3;
		uint32_t	ReplayTimerTimeout				: 1;
		uint32_t	AdvisoryNonFatalError			: 1;
		uint32_t	CorrectedInternalError			: 1;
		uint32_t	HeaderLogOverflow				: 1;
		uint32_t	Reserved3						: 16;
	}__packed;
}__packed PCIAERCorrectableError_r;
typedef volatile union{
	uint32_t	Raw;
	struct{
		//	Bit position of the first Uncorrectable Error detected, indexes Uncorrectable Error Status.
		uint32_t	FirstErrorPointer					: 5;
		uint32_t	ECRCGenerationCapable				: 1;
		uint32_t	ECRCGenerationEnable				: 1;
		uint32_t	ECRCCheckCapable					: 1;
		uint32_t	ECRCCheckEnable						: 1;
		uint32_t	MultipleHeaderRecordingCapable		: 1;
		uint32_t	MultipleHeaderRecordingEnable		: 1;
		uint32_t	TLPPrefixLogPresent					: 1;
		uint32_t	CompletionTimeoutPrefixHeaderLogCapable	: 1;
		uint32_t	Reserved1							: 19;
	}__packed;
}__packed PCIAERCapabilitiesControl_r;
//	Root Ports and Root Complex Event Collectors only
typedef volatile union{
	uint32_t	Raw;
	struct{
		uint32_t	CorrectableErrorReportingEnable	: 1;
		uint32_t	NonFatalErrorReportingEnable	: 1;
		uint32_t	FatalErrorReportingEnable		: 1;
		uint32_t	Reserved1						: 29;
	}__packed;
}__packed PCIAERRootErrorCommand_r;
//	Root Ports and Root Complex Event Collectors only. The first 7 bits are RW1CS.
typedef volatile union{
	uint32_t	Raw;
	struct{
		uint32_t	ERRCORReceived						: 1;
		uint32_t	MultipleERRCORReceived				: 1;
		uint32_t	ERRFatalNonFatalReceived			: 1;
		uint32_t	MultipleERRFatalNonFatalReceived	: 1;
		uint32_t	FirstUncorrectableFatal				: 1;
		uint32_t	NonFatalErrorMessagesReceived		: 1;
		uint32_t	FatalErrorMessagesReceived			: 1;
		uint32_t	Reserved1							: 20;
		//	MSI/MSI-x Vector this Root Port uses for Error Interrupts.
		uint32_t	AdvancedErrorInterruptMessageNumber	: 5;
	}__packed;
}__packed PCIAERRootErrorStatus_r;
//	Advanced Error Reporting (0x0001)
//	Endpoints (e.g Storage Controllers) implement everything up to and including HeaderLog (0x2C bytes), 
//		the Root* Registers are only valid for Root Ports and Root Complex Event Collectors, 
//		and TLPPrefixLog only when CapabilitiesControl.TLPPrefixLogPresent is set.
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	PCIAERUncorrectableError_r			UncorrectableErrorStatus, 
										UncorrectableErrorMask, 
										UncorrectableErrorSeverity;
	PCIAERCorrectableError_r			CorrectableErrorStatus, 
										CorrectableErrorMask;
	PCIAERCapabilitiesControl_r			AdvancedErrorCapabilitiesAndControl;
	//	Logs the TLP header that caused the error
	uint32_t							HeaderLog[4];
	PCIAERRootErrorCommand_r			RootErrorCommand;
	PCIAERRootErrorStatus_r				RootErrorStatus;
	struct{
		uint16_t	ERRCORSourceID;
		uint16_t	ERRSourceID;
	}__packed							ErrorSourceID;
	uint32_t							TLPPrefixLog[4];
}__packed PCIAERCapability_t;

//*	General Control, Power and Identification

//	Alternative Routing-ID Interpretation (0x000E), Functions beyond 7 on the same device (NVMe controllers with many Functions, SR-IOV)
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint16_t	MFVCFunctionGroupsCapability	: 1;
		uint16_t	ACSFunctionGroupsCapability		: 1;
		uint16_t	Reserved1						: 6;
		uint16_t	NextFunctionNumber				: 8;
	}__packed Capability;
	struct{
		uint16_t	MFVCFunctionGroupsEnable		: 1;
		uint16_t	ACSFunctionGroupsEnable			: 1;
		uint16_t	Reserved1						: 2;
		uint16_t	FunctionGroup					: 3;
		uint16_t	Reserved2						: 9;
	}__packed Control;
}__packed PCIeARICapability_t;
//	Device Serial Number (0x0003)
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	uint32_t							SerialNumberLow, 
										SerialNumberHigh;
}__packed PCIeDeviceSerialNumberCapability_t;
//	Vendor-Specific Extended Capability (0x000B). Length is in Bytes and includes the Headers.
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint32_t	VSECID		: 16;
		uint32_t	Revision	: 4;
		uint32_t	Length		: 12;
	}__packed							VSECHeader;
}__packed PCIeVSECCapability_t;
//	Designated Vendor-Specific Extended Capability (0x0023). Length is in Bytes and includes the Headers.
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint32_t	VendorID	: 16;
		uint32_t	Revision	: 4;
		uint32_t	Length		: 12;
	}__packed							DVSECHeader1;
	uint16_t							DVSECID;
}__packed PCIeDVSECCapability_t;
//	Latency Tolerance Reporting (0x0018). NVMe SSDs report their tolerable latency to the Platform for Power Management
typedef volatile struct{
	//	Latency = LatencyValue * 32^LatencyScale nanoseconds
	uint16_t	LatencyValue	: 10;
	uint16_t	LatencyScale	: 3;
	uint16_t	Reserved1		: 3;
}__packed PCIeLTRLatency_r;
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	PCIeLTRLatency_r					MaxSnoopLatency, 
										MaxNoSnoopLatency;
}__packed PCIeLTRCapability_t;
//	L1 PM Substates (0x001E). L1.1 and L1.2 are required for low idle power of NVMe SSDs
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint32_t	PCIPML1_2Supported					: 1;
		uint32_t	PCIPML1_1Supported					: 1;
		uint32_t	ASPML1_2Supported					: 1;
		uint32_t	ASPML1_1Supported					: 1;
		uint32_t	L1PMSubstatesSupported				: 1;
		uint32_t	Reserved1							: 3;
		uint32_t	PortCommonModeRestoreTime			: 8;
		uint32_t	PortTPowerOnScale					: 2;
		uint32_t	Reserved2							: 1;
		uint32_t	PortTPowerOnValue					: 5;
		uint32_t	Reserved3							: 8;
	}__packed Capabilities;
	struct{
		uint32_t	PCIPML1_2Enable						: 1;
		uint32_t	PCIPML1_1Enable						: 1;
		uint32_t	ASPML1_2Enable						: 1;
		uint32_t	ASPML1_1Enable						: 1;
		uint32_t	Reserved1							: 4;
		uint32_t	CommonModeRestoreTime				: 8;
		uint32_t	LTRL1_2ThresholdValue				: 10;
		uint32_t	Reserved2							: 3;
		uint32_t	LTRL1_2ThresholdScale				: 3;
	}__packed Control1;
	struct{
		uint32_t	TPowerOnScale						: 2;
		uint32_t	Reserved1							: 1;
		uint32_t	TPowerOnValue						: 5;
		uint32_t	Reserved2							: 24;
	}__packed Control2;
}__packed PCIeL1PMSubstatesCapability_t;

//*	Address Translation, IOMMU / Virtualisation

//	Address Translation Services (0x000F)
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint16_t	InvalidateQueueDepth		: 5;
		uint16_t	PageAlignedRequest			: 1;
		uint16_t	GlobalInvalidateSupported	: 1;
		uint16_t	RelaxedOrderingSupported	: 1;
		uint16_t	Reserved1					: 8;
	}__packed Capability;
	struct{
		//	Smallest Translation Unit = 2^(STU) * 4KiB
		uint16_t	SmallestTranslationUnit		: 5;
		uint16_t	Reserved1					: 10;
		uint16_t	Enable						: 1;
	}__packed Control;
}__packed PCIeATSCapability_t;
//	Page Request Interface (0x0013)
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint16_t	Enable						: 1;
		uint16_t	Reset						: 1;
		uint16_t	Reserved1					: 14;
	}__packed Control;
	struct{
		//	The Status bits below are RW1C
		uint16_t	ResponseFailure						: 1;
		uint16_t	UnexpectedPageRequestGroupIndex		: 1;
		uint16_t	Reserved1							: 6;
		uint16_t	Stopped								: 1;
		uint16_t	Reserved2							: 6;
		uint16_t	PRGResponsePASIDRequired			: 1;
	}__packed Status;
	uint32_t							OutstandingPageRequestCapacity, 
										OutstandingPageRequestAllocation;
}__packed PCIePRICapability_t;
//	Process Address Space ID (0x001B)
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint16_t	Reserved1					: 1;
		uint16_t	ExecutePermissionSupported	: 1;
		uint16_t	PrivilegedModeSupported		: 1;
		uint16_t	Reserved2					: 5;
		uint16_t	MaxPASIDWidth				: 5;
		uint16_t	Reserved3					: 3;
	}__packed Capability;
	struct{
		uint16_t	PASIDEnable					: 1;
		uint16_t	ExecutePermissionEnable		: 1;
		uint16_t	PrivilegedModeEnable		: 1;
		uint16_t	Reserved1					: 13;
	}__packed Control;
}__packed PCIePASIDCapability_t;
//	Access Control Services (0x000D). An optional Egress Control Vector follows, sized by Capability.EgressControlVectorSize
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	struct{
		uint16_t	SourceValidation			: 1;
		uint16_t	TranslationBlocking			: 1;
		uint16_t	P2PRequestRedirect			: 1;
		uint16_t	P2PCompletionRedirect		: 1;
		uint16_t	UpstreamForwarding			: 1;
		uint16_t	P2PEgressControl			: 1;
		uint16_t	DirectTranslatedP2P			: 1;
		uint16_t	Reserved1					: 1;
		uint16_t	EgressControlVectorSize		: 8;
	}__packed Capability;
	struct{
		uint16_t	SourceValidationEnable			: 1;
		uint16_t	TranslationBlockingEnable		: 1;
		uint16_t	P2PRequestRedirectEnable		: 1;
		uint16_t	P2PCompletionRedirectEnable		: 1;
		uint16_t	UpstreamForwardingEnable		: 1;
		uint16_t	P2PEgressControlEnable			: 1;
		uint16_t	DirectTranslatedP2PEnable		: 1;
		uint16_t	Reserved1						: 9;
	}__packed Control;
}__packed PCIeACSCapability_t;

//*	Link (Secondary PCI Express, 0x0019)
typedef volatile struct{
	//	Peform link equalization. Applies during link retraining at 8 GT/s+.
	uint32_t	LinkEqualisation				: 1;
	uint32_t	LinkEqualisationInterruptEnable	: 1;
	uint32_t	Reserved1						: 7;
	//	Bits [15:9], a 7-bit vector, not a single Bit
	uint32_t	LowerSKPOSGenerationVectorEnable: 7;
	uint32_t	Reserved2						: 16;
}PCIeExtendedCapabilitiesLinkControl3;
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t		Header;
	PCIeExtendedCapabilitiesLinkControl3	LinkControl3;
	uint32_t								LaneErrorStatus;
	uint16_t								LEQ[32];
}__packed PCIeSecondaryExtendedCapabilities_t;

//*	SR-IOV (0x0010). NVMe Controllers use this to expose Virtual Functions
typedef volatile struct{
	struct{
		uint32_t VFMigrationCapable				: 1;
		uint32_t ARICapableHierarchyPreserved	: 1;
		uint32_t VF10BitTagRequesterSupported	: 1;
		uint32_t Reserved1						: 18;
		uint32_t VFMigrationInterruptMessageNum	: 11;
	}__packed Capabilities;
	struct{
		uint16_t VFEnable					: 1;
		uint16_t VFMigrationEnable			: 1;
		uint16_t VFMigrationInterruptEnable	: 1;
		uint16_t VFMSE						: 1; // Virtual Function Memory Space Enable
		uint16_t ARICapableHierarchy		: 1;
		uint16_t VF10BitTagRequesterEnable	: 1;
		uint16_t Reserved					: 10;
	}__packed Control;
	struct{
		uint16_t VFMigrationStatus	: 1;
		uint16_t Reserved1			: 15;
	}__packed Status;
}__packed PCIeSRIOVRegisterSet;
//	(Single Root I/O Virtualization
typedef volatile struct{
	PCIeExtendedCapabilitiesHeader_t	Header;
	PCIeSRIOVRegisterSet				SRIOV;
	uint16_t							InitialVirtualFunctions, 
										TotalVirtualFunctions, 
										NumVirtualFunctions;
	uint8_t								FunctionDependencyLink;
	uint8_t								Reserved1;
	uint16_t							FirstVirtualFunctionOffset, 
										VirtualFunctionStride;
	uint16_t							Reserved2;
	uint16_t							VirtualFunctionDeviceID;
	uint32_t							SupportedPageSize, 
										SystemPageSize;
	uint32_t							VirtualFunction_BAR[6];
	uint32_t							VirtualFunctionMigrationStateArrayOffset;
}__packed PCIeSRIOVExtendedCapabilities_t;

//	One entry of a Capabilities List read by ReadPCICapabilitiesList()
typedef struct{
	//	8-bit ID for a Standard Capability, 16-bit ID for an Extended Capability.
	uint16_t	CAPID;
	//	Extended Header Version, 0 for Standard Capabilities.
	uint8_t		Version;
	//	Which ID space CAPID belongs to: PCICapabilityID_e (false) or PCIeCapabilityID_e (true).
	bool		Extended;
	//	Offset into Configuration Space the Capability was read from.
	uint16_t	Offset;
	//	Size of Data in Bytes
	uint16_t	Size;
	uint8_t		*Data;
}UndefinedPCICapability_t;


LibAPI void MapPCIeTable(void *acpibase);
LibAPI bool __noinline IsPCIe(void);

/*	If DS is known, pass Offsets into configuration space for bus, slot, func and offset*/
LibAPI bool PCIReadVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint32_t bus, uint32_t slot, uint32_t func, uint32_t offs, void *out, uint32_t dwords);
/*	If DS is known, pass Offsets into configuration space for bus, slot, func and offset*/
LibAPI bool _PCIReadVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint64_t adr, void *out, uint32_t dwords);
/*	If DS is known, pass Offsets into configuration space for bus, slot, func and offset*/
LibAPI bool PCIWriteVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint32_t bus, uint32_t slot, uint32_t func, uint32_t offs, void *in, uint32_t dwords);
/*	If DS is known, pass Offsets into configuration space for bus, slot, func and offset*/
LibAPI bool _PCIWriteVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint64_t adr, void *in, uint32_t dwords);

LibAPI uint64_t _PCIReadBAR(const PCIDeviceID_t *DS, bool *Prefetchable, bool *MS, uint32_t n, uint64_t adr);
LibAPI uint64_t PCIReadBAR(const PCIDeviceID_t *DS, bool *Prefetchable, bool *MS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset);
LibAPI void _PCIWriteBAR(const PCIDeviceID_t *DS, uint64_t Value, uint32_t n, uint32_t adr);
LibAPI void PCIWriteBAR(const PCIDeviceID_t *DS, uint64_t Value, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset);

//*	A return Value of NULL represents, use 0xCFC, 0xCF8 Access Mechanism
LibAPI bool PCIePCIGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func, void **base);
LibAPI void *PCIeGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func);
LibAPI bool PCIGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func);

LibAPI void *SearchPCICapabilityN(const PCIDeviceID_t *DS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t *offset, PCICapabilityID_e type, uint8_t ver, uint32_t enc);
LibAPI UndefinedPCICapability_t *ReadPCICapabilitiesList(const PCIDeviceID_t *DS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t *offset, uint32_t *TableCnt);

//	Compile-time layout checks. Define PCI_NO_LAYOUT_ASSERTS to disable them, e.g if the compiler lays out Bit-Fields differently.
#ifndef PCI_NO_LAYOUT_ASSERTS
#define PCIeLayoutAssert(T, Size)	_Static_assert(sizeof(T) == (Size), #T " has an incorrect size")
PCIeLayoutAssert(PCIeExtendedCapabilitiesHeader_t, 4);
PCIeLayoutAssert(PCIAERUncorrectableError_r, 4);
PCIeLayoutAssert(PCIAERCorrectableError_r, 4);
PCIeLayoutAssert(PCIAERCapabilitiesControl_r, 4);
PCIeLayoutAssert(PCIAERRootErrorCommand_r, 4);
PCIeLayoutAssert(PCIAERRootErrorStatus_r, 4);
PCIeLayoutAssert(PCIAERCapability_t, 0x48);
PCIeLayoutAssert(PCIeARICapability_t, 8);
PCIeLayoutAssert(PCIeDeviceSerialNumberCapability_t, 12);
PCIeLayoutAssert(PCIeVSECCapability_t, 8);
PCIeLayoutAssert(PCIeDVSECCapability_t, 10);
PCIeLayoutAssert(PCIeLTRCapability_t, 8);
PCIeLayoutAssert(PCIeL1PMSubstatesCapability_t, 0x10);
PCIeLayoutAssert(PCIeATSCapability_t, 8);
PCIeLayoutAssert(PCIePRICapability_t, 0x10);
PCIeLayoutAssert(PCIePASIDCapability_t, 8);
PCIeLayoutAssert(PCIeACSCapability_t, 8);
PCIeLayoutAssert(PCIeSecondaryExtendedCapabilities_t, 12 + 64);
PCIeLayoutAssert(PCIeSRIOVExtendedCapabilities_t, 0x40);
#endif