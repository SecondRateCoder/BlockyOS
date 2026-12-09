#pragma once

#include "RSDT.h"

#define RSDT_FADTCode    "FADT"

enumdef(uint8_t, RSDT_PowerManagementProfiles_e){
	RSDT_UnspecifiedPowerManagementProfile = 0, 
	RSDT_DesktopPowerManagementProfile = 1, 
	RSDT_MobilePowerManagementProfile = 2, 
	RSDT_WorkstationPowerManagementProfile = 3, 
	RSDT_EnterpriseServerPowerManagementProfile = 4, 
	RSDT_SOHOServerPowerManagementProfile = 5, 
	RSDT_AppliancePCPowerManagementProfile = 6, 
	RSDT_PerformanceServerPowerManagementProfile = 7, 
	RSDT_TabletPowerManagementProfile = 8
};

#define FADT_RegisterBlockDecodeLength	(4)
#define FADT_RegisterBlockDecodeValid(PTR, R)	((PTR)->R##RegisterBlockByteDecodeLength >= FADT_RegisterBlockDecodeLength)

enumdef(uint8_t, RSDT_GenericAddressSpaceID_e){
	RSDT_SystemMemorySpace = 0x0, 
	RSDT_SystemIOSpace = 0x1, 
	RSDT_PCIConfigurationSpace = 0x2, 
	RSDT_EmbeddedController = 0x3, 
	RSDT_SMBus = 0x4, RSDT_SystemCMOS = 0x5, 
	RSDT_PCIBarTarget = 0x6, RSDT_IPMI = 0x7, 
	RSDT_GeneralPurposeIO = 0x08, RSDT_GenericSerialBus = 0x09, 
	RSDT_PlatformCommunicationsChannel = 0x0A, RSDT_FunctionalFixedHardware = 0x7F
};
enumdef(uint8_t, RSDT_GenericAddressRegAccessSize_e){
	RSDT_ByteAccess = 1, RSDT_WordAccess = 2, 
	RSDT_DWordAccess = 3, RSDT_QWordAccess = 4
};
typedef struct{
	RSDT_GenericAddressSpaceID_e		AddressSpaceID;
	uint8_t								RegisterBitWidth;
	uint8_t								RegisterBitOffset;
	RSDT_GenericAddressRegAccessSize_e	RegisterAccessSize;
	uint64_t							BaseAddress;
}__packed RSDT_FADT_GenericAddress_t;

typedef struct{
	ACPIStdHeader_t					Hdr;
	//	Physical memory address of the FACS, where OSPM and Firmware exchange control information. 
	uint32_t						FACS;
	uint32_t						DSDT;
	uint8_t							Rsv0;
	RSDT_PowerManagementProfiles_e	PreferredPowerManagementProfile;
	uint16_t						SCI_Interrupt;
	uint32_t						SMI_CommandPort;
	uint8_t							SMI_ACPI_DisableValue;
	uint8_t							SMI_ACPI_EnableValue;
	uint8_t							SMI_S4BIOS_EnterValue;
	uint8_t							SMI_ProcessorPerformanceStateResponsibilityValue;
	uint32_t						PM1aEventRegisterBlockSystemPortAddress;
	uint32_t						PM1bEventRegisterBlockSystemPortAddress;
	uint32_t						PM1aControlRegisterBlockSystemPortAddress;
	uint32_t						PM1bControlRegisterBlockSystemPortAddress;
	uint32_t						PM2ControlRegisterBlockSystemPortAddress;
	uint32_t						PMTimerControlRegisterBlockSystemPortAddress;
	uint32_t						GeneralPurposeEvent0RegisterBlockSystemPortAddress;
	uint32_t						GeneralPurposeEvent1RegisterBlockSystemPortAddress;
	uint8_t							PM1EventRegisterBlockByteDecodeLength;
	uint8_t							PM1ControlRegisterBlockByteDecodeLength;
	uint8_t							PM2ControlRegisterBlockByteDecodeLength;
	uint8_t							PMTimerRegisterBlockByteDecodeLength;
	uint8_t							GeneralPurposeEvent0RegisterBlockByteDecodeLength;
	uint8_t							GeneralPurposeEvent1RegisterBlockByteDecodeLength;
	uint8_t							GeneralPurposeEvent0Base;
	uint8_t							SMI_CSTChangeNotification;
	uint16_t						C2StateWorstCaseHardwareLatency;
	uint16_t						C3StateWorstCaseHardwareLatency;
	uint16_t						NumberOfProcessorCacheLines;
	uint16_t						ProcessorCacheLineSize;
	//	zero-based index of where the processor’s duty cycle setting is within the processor’s P_CNT registe
	uint8_t							ProcessorDutyCycleOffset;
	// The bit width of the processor’s duty cycle setting value in the P_CNT register.
	uint8_t							ProcessorDutyCycleBitWidth;
	uint8_t							RTC_CMOS_DayOfMonthOffset;
	uint8_t							RTC_CMOS_DayOfYearOffset;
	uint8_t							RTC_CMOS_CenturyOffset;
	uint16_t						IAPCBootArchitectureFlags;
	uint8_t							Rsv1;
	uint32_t						FixedFeatureFlags;
	RSDT_FADT_GenericAddress_t		ResetRegister;
	uint8_t							ResetValue;
	uint16_t						ARMBootArchitectureFlags;
	uint8_t							FADT_MinorVersion;

	uint64_t						X_FACS;
	uint64_t						X_DSDT;
	RSDT_FADT_GenericAddress_t		X_PM1aEventRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_PM1bEventRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_PM1aControlRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_PM1bControlRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_PM2ControlRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_PMTimerControlRegisterBlock;
	RSDT_FADT_GenericAddress_t		X_GeneralPurposeEvent0RegisterBlock;
	RSDT_FADT_GenericAddress_t		X_GeneralPurposeEvent1RegisterBlock;
	RSDT_FADT_GenericAddress_t		X_SleepControlRegister;
	RSDT_FADT_GenericAddress_t		X_SleepStatusRegister;
	uint64_t						HypervisorVendorID;
}__packed RSDT_FADT_t;