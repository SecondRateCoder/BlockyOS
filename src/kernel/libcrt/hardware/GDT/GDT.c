#include "GDT.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

//	We assume a Virtual Base was used, we replace with a Physical Base.
//	We dont trust the Input Pointer and 
bool LoadGDTR(GDTR64 *Register, const uint16_t LTR, const uint16_t CS, const uint16_t DS){
	// void *PagedPTR = AllocatePages(InvalidPointer, Register->Limit, 
	// 	(ReadWritable | SupervisorMode | PageLevelCacheEnable | GlobalEnable), 0x0, TypeMask1, sizeof(TypeMask1));
	// memcpy(PagedPTR, (void *)Register->Base, Register->Limit);
	// Register->Base = (uint64_t)MapPhysical(PagedPTR);
	return _LoadGDTR(Register, LTR, CS, DS);
}

//	We assume a Virtual Base was used, we replace with a Physical Base.
//	We dont trust the Input Pointer and 
bool ReadGDTR(GDTR64 *Register){
	if(_ReadGDTR(Register)){
		// _DebugPrintf("\nGDTR:{0x%0z\t%z}", Register->Base, Register->Limit);
		// //	Patch the Physical Address with a Virtual one
		// Register->Base = (uint64_t)MapVirtual((void *)Register->Base);
		return true;
	}
	return false;
}

//	We assume a Virtual Base was used, we replace with a Physical Base.
//	We dont trust the Input Pointer and 
bool LoadLDTR(LDTR64 *Register){
	// void *PagedPTR = AllocatePages(InvalidPointer, Register->Limit, 
	// 	(ReadWritable | SupervisorMode | PageLevelCacheEnable | GlobalEnable), 0x0, TypeMask1, sizeof(TypeMask1));
	// memcpy(PagedPTR, (void *)Register->Base, Register->Limit);
	// Register->Base = (uint64_t)MapPhysical(PagedPTR);
	return _LoadLDTR(Register);
}

//	We assume a Virtual Base was used, we replace with a Physical Base.
//	We dont trust the Input Pointer and 
bool ReadLDTR(LDTR64 *Register){
	if(_ReadLDTR(Register)){
		// //	Patch the Physical Address with a Virtual one
		// Register->Base = (uint64_t)MapVirtual((void *)Register->Base);
		return true;
	}
	return false;
}

bool AllocateSystemDescriptor(void *PhysicalBase, uint32_t Limit, uint8_t Priviledge, GDSSType64_e Type, GDSSFlags_e flags){
	GatedExecution(Mtx, {
		GDTR64 R;
		if(ReadGDTR(&R)){
			GDTSystemSegmentDescriptor64 *Table = (GDTSystemSegmentDescriptor64 *)R.Base;
			for(uint32_t cc = 0; cc < (R.Limit / sizeof(GDTDescriptor)); ++cc){
				if(!((GDTDescriptor *)Table)[cc].ABSystemSegmentBit){
					if(!((GDTSystemSegmentDescriptor64 *)((void *)Table + (cc * sizeof(GDTDescriptor))))->ABPresent){
						*(GDTSystemSegmentDescriptor64 *)((void *)Table + (cc * sizeof(GDTDescriptor))) = (GDTSystemSegmentDescriptor64){
							.ABPresent = true, .ABPriviledgeLevel = Priviledge, 
							.ABSystemSegmentBit = true, .ABType = Type, 
							// .F32BitModeBit = __check(flags, _32BitSystemSegment), 
							.FGranularity = __check(flags, Granularity4KB) && !__check(flags, Granularity1Byte), 
							// .FLongModeBit = __check(flags, _LongModeSystemSegment), 
							.LimitHigh = (Limit >> 16) & 0xF, .LimitLow = Limit & UINT16_MAX, 
							.BaseHigh = ((uint64_t)PhysicalBase >> 32) & UINT32_MAX, 
							.BaseMiddle = ((uint64_t)PhysicalBase >> 24) & UINT8_MAX, 
							.BaseLow = (uint64_t)PhysicalBase & UINT16_MAX
						};
						return true;
					}
				}else{cc++;}
			}
			if(UINT16_MAX >= ((R.Limit + 1) * sizeof(GDTSystemSegmentDescriptor64))){
				Table[R.Limit / sizeof(GDTSystemSegmentDescriptor64)] = (GDTSystemSegmentDescriptor64){
					.ABPresent = true, .ABPriviledgeLevel = Priviledge, 
					.ABSystemSegmentBit = true, .ABType = Type, 
					// .F32BitModeBit = __check(flags, _32BitSystemSegment), 
					.FGranularity = __check(flags, Granularity4KB) && !__check(flags, Granularity1Byte), 
					// .FLongModeBit = __check(flags, _LongModeSystemSegment), 
					.LimitHigh = (Limit >> 16) & 0xF, .LimitLow = Limit & UINT16_MAX, 
					.BaseHigh = ((uint64_t)PhysicalBase >> 32) & UINT32_MAX, 
					.BaseMiddle = ((uint64_t)PhysicalBase >> 24) & UINT8_MAX, 
					.BaseLow = (uint64_t)PhysicalBase & UINT16_MAX
				};
				R.Limit += sizeof(GDTSystemSegmentDescriptor64);
				LoadGDTR(&R, 0, GDTCodeSegment, GDTDataSegment);
				return true;
			}
		}
	});
	return false;
}