#pragma once

#include "XSDT.h"

#define XSDT_FACPCode    "FACP"

typedef struct{
	uint32_t	WBINVDSupport						: 1;
	uint32_t	WBINVDFlushAllDefault				: 1;
	uint32_t	C1PowerStateSupport					: 1;
	uint32_t	C2PowerStateMultiProcessorSupport	: 1;
	uint32_t	PwrButtonFixedFeature				: 1;
	uint32_t	SleepButtonFixedFeature				: 1;
	uint32_t	RTCWakeStatusNotFixedRegisterSpace	: 1;
	uint32_t	RTCAlarmCanWakeS4SleepState			: 1;
	uint32_t	TMRNot24Bit							: 1;
	uint32_t	DockingSupport						: 1;
	uint32_t	FADT_ResetRegisterSupport			: 1;
	uint32_t	InternalExpansionCapabiltiesSupport	: 1;
	uint32_t	UndetectedUserIODevices				: 1;
	uint32_t	SLP_TYPxWriteCPUMustExecuteAfter	: 1;
	uint32_t	PM1_PCIEXPWAKE_STS_EN_Support		: 1;
	uint32_t	UsePlatformClock					: 1;
	uint32_t	PostS4WakeRTCStatusValid			: 1;
	uint32_t	RemotePowerOnCapable				: 1;
	uint32_t	ForceLAPICLogicalModeOnClusterModel	: 1;
	uint32_t	ForceLAPICPhysicalDestinationMode	: 1;
	uint32_t	HardwareReducedACPI					: 1;
	uint32_t	SleepState0Capable					: 1;
}__packed XSDT_FACP_t;