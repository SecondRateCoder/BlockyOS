#include "IDT.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

bool __sysvabi LoadIDTR(IDTR64 *Register){
	// void *PagedPTR = AllocatePages(InvalidPointer, Register->Limit, 
	// 	(ReadWritable | SupervisorMode | PageLevelCacheEnable | GlobalEnable), 0x0, TypeMask1, sizeof(TypeMask1));
	// memcpy(PagedPTR, (void *)Register->Base, Register->Limit);
	// Register->Base = (uint64_t)MapPhysical(PagedPTR);
	return _LoadIDTR(Register);
}
bool __sysvabi ReadIDTR(IDTR64 *Register){
	if(_ReadIDTR(Register)){
		// _DebugPrintf("\nIDTR:{0x%0z\t%z}", Register->Base, Register->Limit);
		// Register->Base = (uint64_t)MapVirtual((void *)Register->Base);
		return true;
	}
	return false;
}

void __noinline SetIDTe(IDTEntry64 *Table, uint32_t N, uint64_t hndlr, 
	uint16_t Segment, uint8_t Priv, uint8_t ist, uint8_t gatetype, bool enable
){
	GatedExecution(Mtx, {
		Table[N].DescriptorPrivilegeLevel = Priv;
		Table[N].SegmentSelector = Segment;
		Table[N].InterruptStackTableOffset = ist;
		Table[N].PresentEntry = enable;
		Table[N].GateType = gatetype;
		if(hndlr){Table[N].OffsetHigh = (hndlr >> 32) & UINT32_MAX;	Table[N].OffsetMid = (hndlr >> 16) & UINT16_MAX;	Table[N].OffsetLow = hndlr & UINT16_MAX;}
	});
	// _DebugPrintf("\nIDTe[%z]\t{%z}", N, (uint64_t)Table[N].SegmentSelector);
}