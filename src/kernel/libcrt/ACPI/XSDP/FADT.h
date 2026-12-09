#pragma once

#include "XSDT.h"

#define XSDT_FADTCode    "FADT"

enumdef(uint8_t, XSDT_PowerManagementProfiles_e){
	XSDT_UnspecifiedPowerManagementProfile = 0, 
	XSDT_DesktopPowerManagementProfile = 1, 
	XSDT_MobilePowerManagementProfile = 2, 
	XSDT_WorkstationPowerManagementProfile = 3, 
	XSDT_EnterpriseServerPowerManagementProfile = 4, 
	XSDT_SOHOServerPowerManagementProfile = 5, 
	XSDT_AppliancePCPowerManagementProfile = 6, 
	XSDT_PerformanceServerPowerManagementProfile = 7, 
	XSDT_TabletPowerManagementProfile = 8
};

#define FADT_RegisterBlockDecodeLength	(4)
#define FADT_RegisterBlockDecodeValid(PTR, R)	((PTR)->R##RegisterBlockByteDecodeLength >= FADT_RegisterBlockDecodeLength)

enumdef(uint8_t, XSDT_GenericAddressSpaceID_e){
	XSDT_SystemMemorySpace = 0x0, 
	XSDT_SystemIOSpace = 0x1, 
	XSDT_PCIConfigurationSpace = 0x2, 
	XSDT_EmbeddedController = 0x3, 
	XSDT_SMBus = 0x4, XSDT_SystemCMOS = 0x5, 
	XSDT_PCIBarTarget = 0x6, XSDT_IPMI = 0x7, 
	XSDT_GeneralPurposeIO = 0x08, XSDT_GenericSerialBus = 0x09, 
	XSDT_PlatformCommunicationsChannel = 0x0A, XSDT_FunctionalFixedHardware = 0x7F
};
enumdef(uint8_t, XSDT_GenericAddressRegAccessSize_e){
	XSDT_ByteAccess = 1, XSDT_WordAccess = 2, 
	XSDT_DWordAccess = 3, XSDT_QWordAccess = 4
};
typedef struct{
	XSDT_GenericAddressSpaceID_e		AddressSpaceID;
	uint8_t								RegisterBitWidth;
	uint8_t								RegisterBitOffset;
	XSDT_GenericAddressRegAccessSize_e	RegisterAccessSize;
	uint64_t							BaseAddress;
}__packed XSDT_FADT_GenericAddress_t;

typedef struct{
	ACPIStdHeader_t					Hdr;
	//	Physical memory address of the FACS, where OSPM and Firmware exchange control information. 
	uint32_t						FACS;
	uint32_t						DSDT;
	uint8_t							Rsv0;
	XSDT_PowerManagementProfiles_e	PreferredPowerManagementProfile;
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
	XSDT_FADT_GenericAddress_t		ResetRegister;
	uint8_t							ResetValue;
	uint16_t						ARMBootArchitectureFlags;
	uint8_t							FADT_MinorVersion;

	uint64_t						X_FACS;
	uint64_t						X_DSDT;
	XSDT_FADT_GenericAddress_t		X_PM1aEventRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_PM1bEventRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_PM1aControlRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_PM1bControlRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_PM2ControlRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_PMTimerControlRegisterBlock;
	XSDT_FADT_GenericAddress_t		X_GeneralPurposeEvent0RegisterBlock;
	XSDT_FADT_GenericAddress_t		X_GeneralPurposeEvent1RegisterBlock;
	XSDT_FADT_GenericAddress_t		X_SleepControlRegister;
	XSDT_FADT_GenericAddress_t		X_SleepStatusRegister;
	uint64_t						HypervisorVendorID;
}__packed XSDT_FADT_t;