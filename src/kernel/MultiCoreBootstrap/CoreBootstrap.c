#include "CoreBootstrap.h"

BootstrapState_t __linkersection(.bss) CPUBootstrap;

//	Span full possible region.
GDTDescriptor BootstrapDummyGDT[GDTTableDefaultLength] = {
	{0}, {
		.ABPresent = true, .ABPriviledgeLevel = 0x00, .ABSystemSegmentBit = true,
        .ABExecutableBit = true, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false,
        .FLongModeBit = false, .F32BitModeBit = true, .FGranularity = true,
		
		.BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 0x0F,
	}, {
		.ABPresent = true, .ABPriviledgeLevel = 0x00, .ABSystemSegmentBit = true,
        .ABExecutableBit = true, .ABDirectionBit = false, .ABReadWritableBit = true, .ABAccessedBit = false,
        .FLongModeBit = false, .F32BitModeBit = true, .FGranularity = true,
		
		.BaseLow = 0, .BaseHigh = 0, .LimitLow = UINT16_MAX, .LimitHigh = 0x0F,
	}, {0}
};