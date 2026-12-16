#include "paging.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

const PageAllocationType_e	AllocationMask = (PATUnfreeableRegion | PATUntouchableRegion | PATUsedRegion | PATSubDescriptorMapping | PATNonPhysicalDescriptor);
static __linkersection(.bss) PageCoordinate_t gPagePtr = {0};

#define QueryFreeMemoryMaxRanges	(PAGE_SIZE)
#define SubDescriptorRoundup		(PagingTableLength)
#pragma region Structs, Macros and Helpers
typedef volatile struct{
	//	This describes the Physical(in Pages)->Descriptor Index.
	uint16_t				*PhysicalDescriptorIndexes;
	//	This describes the Various Memory Ranges that apply to various Memory Types. 
	MemoryRangeDescriptor	*Descriptors;
	//	A uniform Buffer that describes all the Sub
	MemoryRangeSubDescriptor**SubDescriptors;
	uint64_t				TotalDescriptors, 
							TotalSubDescriptorPools, 
	//	All Pools will have roughly the same number of bytes made available to it.
							TotalSubDescriptors, 
							CurrentSubDescriptorPool, 
							MemoryMaxPages;
	uint32_t				LastAllocation;
	bool					Ready;
	//	Describes the Upper Echelons of Page Allocations: the first virtual address above the duplicate region.
	PageCoordinate_t			IdentityPageTableMax;
}InternalAllocationState;
SimpleMemoryRangeDescriptor_t *QueryFreeMemory(void *Physical, uint64_t Pages, uint64_t *Count, const EFI_MEMORY_TYPE *TypeMask, uint64_t TypeMaskLength);
uint64_t UpdateAllocationTableByPhysical(uint64_t Physical, UATBitMask_e _BitMask, ...);
MemoryRangeSubDescriptor *AppendSingleAllocationTableEntry(uint64_t Physical, UATBitMask_e _BitMask, ...);

static volatile __noinline InternalAllocationState *GetIState(){static __linkersection(.bss) InternalAllocationState __internal = {0};	return &__internal;}

#define GetEfiMemoryDescriptor(Desc, Ptr, N, StructSize)	EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((void *)(Ptr) + ((N) * (StructSize)))
#define QueryPhysicalAddress(Adr, IState)			\
	if((IState) && (IState)->Ready && (IState)->MemoryMaxPages && ((IState)->MemoryMaxPages > ((uint64_t)(Adr) / PAGE_SIZE)))
#define GetDescriptor(Descriptor, Adr, IState)	MemoryRangeDescriptor *Descriptor = NULL;	QueryPhysicalAddress(Adr, IState){	\
	Descriptor = (IState)->Descriptors + (IState)->PhysicalDescriptorIndexes[(uint64_t)(Adr) / PAGE_SIZE];}	\
	if(Descriptor)

#define _GetPageCoordinateElapsedPages(PC)	(_GetPageCoordinateElapsedBytes(PC) / PAGE_SIZE)
static uint64_t _GetPageCoordinateElapsedBytes(PageCoordinate_t PC){
	QuickPageWalk(PC, Page){
		switch(PageLvl){
			case 3:		{if(((PDPTEntryDirectory *)Page)->PageSize){return PAGE_SIZE3;}else{return InvalidPointer64;}}
			case 2:		{if(((PageDirectoryEntry *)Page)->PageSize){return PAGE_SIZE2;}else{return InvalidPointer64;}}
			case 1:		{return PAGE_SIZE;}
		}
	}
	return 0;
}
static uint64_t _GetPageCoordinatePhysicalAddress(PageCoordinate_t PC){
	QuickPageWalk(PC, Page){
		switch(PageLvl){
			case 3:		{return ((PDPTEntryDirectory *)Page)->PageSize? ((uint64_t)((PDPTEntry1GB *)Page)->PhysicalAddress << PAGE_SHIFT3): ((uint64_t)((PDPTEntryDirectory *)Page)->PhysicalAddress << PAGE_SHIFT);}
			case 2:		{return ((PageDirectoryEntry *)Page)->PageSize? ((uint64_t)((PageDirectoryEntry2MB *)Page)->PhysicalAddress << PAGE_SHIFT2): ((uint64_t)((PageDirectoryEntry *)Page)->PhysicalAddress << PAGE_SHIFT);}
			case 1:		{return (((PageTableEntry4KB *)Page)->PhysicalAddress << PAGE_SHIFT);}
		}
	}
	return InvalidPointer64;
}

//	Faster for Both Details
static void _GetPageCoordinateDetails(PageCoordinate_t PC, uint64_t *Bytes, uint64_t *Physical){
	(*Physical) = InvalidPointer64;
	(*Bytes) = 0;
	QuickPageWalk(PC, Page){
		switch(PageLvl){
			case 3:		{
				(*Physical) = ((PDPTEntryDirectory *)Page)->PageSize? ((uint64_t)((PDPTEntry1GB *)Page)->PhysicalAddress << PAGE_SHIFT3): ((uint64_t)((PDPTEntryDirectory *)Page)->PhysicalAddress << PAGE_SHIFT);
				(*Bytes) = ((PDPTEntryDirectory *)Page)->PageSize? PAGE_SIZE3: InvalidPointer64;		return;}
			case 2:		{
				(*Physical) = ((PageDirectoryEntry *)Page)->PageSize? (uint64_t)((PageDirectoryEntry2MB *)Page)->PhysicalAddress << PAGE_SHIFT2: (uint64_t)((PageDirectoryEntry *)Page)->PhysicalAddress << PAGE_SHIFT;
				(*Bytes) = ((PageDirectoryEntry *)Page)->PageSize? PAGE_SIZE2: InvalidPointer64;		return;}
			case 1:		{(*Physical) = ((uint64_t)((PageTableEntry4KB *)Page)->PhysicalAddress << PAGE_SHIFT);	(*Bytes) = ((PageTableEntry4KB *)Page)->Present? PAGE_SIZE: 0;	return;}
			default:	{_DebugPrintf("\n[_GetPageCoordinateDetails]Invalid Page\t%z:0b%2z", PageLvl, PC);	break;}
		}
	}else{_DebugPrintf("\nInvalid Address 0b%2z", PC);}
	return;
}

static MemoryRangeSubDescriptor *_GetSubDescriptorByPhysical(void *Phys, volatile InternalAllocationState *IState, uint64_t *Offset){
	Phys = (void *)((uint64_t)Phys & ~BitMask(12));
	GetDescriptor(D, Phys, IState){
		MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
		if(Offset){(*Offset) = 0;}
		while(true){
			if(SD->Valid){
				uint64_t CurrPhys = 0x00, Elapsed = 0x00;
				_GetPageCoordinateDetails(SD->PC, &Elapsed, &CurrPhys);
				if(Elapsed && (Elapsed != InvalidPointer64) && (CurrPhys != InvalidPointer64)){
					if(((uint64_t)Phys >= CurrPhys) && ((uint64_t)Phys < (CurrPhys + Elapsed))){return SD;}
					if(Offset){(*Offset) += Elapsed;}
				}//else{PrintPage(U64ToPageCoordinate((uint64_t)Phys));
					//_DebugPrintf("\n[_GetSubDescriptorByPhysical]Invalid Page\t0b%2z\t0x%0z\t0x%0z", SD->PC, Elapsed, CurrPhys);}
			}
			if(SD->EndOfList){break;}
			SD++;
		}
	}else{_DebugPrintf("\nNo Valid Descriptor");}
	return NULL;
}
static MemoryRangeSubDescriptor *_GetSubDescriptorByVirtual(void *Virt, volatile InternalAllocationState *IState, uint64_t *Offset){
	PageCoordinate_t PC = U64ToPageCoordinate((uint64_t)Virt);
	uint64_t Phys = _GetPageCoordinatePhysicalAddress(PC);
	if(Phys != InvalidPointer64){return _GetSubDescriptorByPhysical((void *)Phys, IState, Offset);}
	_DebugPrintf("\nNo Physical");
	return NULL;
}
static uint64_t _GetSubDescriptorCount(MemoryRangeDescriptor *D){
	InternalAllocationState *IState = GetIState();
	if(D->SubDescriptorIndex > (IState->TotalSubDescriptors / IState->TotalSubDescriptorPools)){return 0;}
	MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
	uint64_t Cnt = 0;
	while(!SD[Cnt].EndOfList){Cnt++;}
	return (Cnt + 1);
}

void AddPageCoordinate(PageCoordinate_t *pc, uint64_t bytes){
    // Convert bytes to 4KB pages (since L1 tracks 4KB units)
    // Ensure bytes are page-aligned or handle remainder if needed
    if(!bytes){return;}
    // Accumulate into L1 with standard carry propagation
    uint64_t total = pc->L1 + (bytes / PAGE_SIZE);
    pc->L1 = total % PagingTableLength;
    uint64_t carry = total / PagingTableLength;
    // Propagate carry up the hierarchy
    if(carry){
        total = pc->L2 + carry;
        pc->L2 = total % PagingTableLength;
        carry = total / PagingTableLength;
    }else if (carry){pc->L2 += carry;}
    if(carry){
        total = pc->L3 + carry;
        pc->L3 = total % PagingTableLength;
        carry = total / PagingTableLength;
    }
	if(carry){
        total = pc->L4 + carry;
        pc->L4 = total % PagingTableLength;
        carry = total / PagingTableLength;
    }
    if(carry){
        total = pc->L5 + carry;
        pc->L5 = total % PagingTableLength;
        carry = total / PagingTableLength;
    }
}

uint64_t NormaliseAddress(uint64_t Address, bool Low){
	volatile InternalAllocationState *IS = GetIState();
	VirtualAddress VA = InitVirtualAddress(IS->IdentityPageTableMax);
	const uint64_t Base = VirtualAddressToU64(VA);
	//	Was `Address > Base` / `Address < Base`: the boundary address itself was never converted.
	if(Low){return (Address >= Base)? (Address - Base): Address;}
	return (Address < Base)? (Address + Base): Address;
}
#pragma region Page Gobbledeegook
void *MapVirtual(void *Physical){
	InternalAllocationState *IState = GetIState();
	MemoryRangeSubDescriptor *SD = _GetSubDescriptorByPhysical(Physical, IState, NULL);
	if(!SD){return InvalidPointer;}
	//	SD->PC is the virtual coordinate that maps this sub-descriptor; Base is the physical address its entry holds.
	uint64_t Bytes = 0, Base = 0;
	_GetPageCoordinateDetails(SD->PC, &Bytes, &Base);
	if((Bytes == 0) || (Bytes == InvalidPointer64) || (Base == InvalidPointer64)){return InvalidPointer;}
	//	The sub-descriptor search works on a page-aligned address; put the offset back.
	VirtualAddress VA = InitVirtualAddress(SD->PC);
	return (void *)(VirtualAddressToU64(VA) + ((uint64_t)Physical - Base));
}
void *MapPhysical(void *Virtual){
	const uint64_t V = (uint64_t)Virtual;
	PageCoordinate_t PC = U64ToPageCoordinate(V);
	QuickPageWalk(PC, Page){
		switch(PageLvl){
			case 3:	{PDPTEntry1GB *E = Page;			if(!E->Present || !E->PageSize){return InvalidPointer;}	return (void *)(((uint64_t)E->PhysicalAddress << PAGE_SHIFT3) + (V & (PAGE_SIZE3 - 1)));}
			case 2:	{PageDirectoryEntry2MB *E = Page;	if(!E->Present || !E->PageSize){return InvalidPointer;}	return (void *)(((uint64_t)E->PhysicalAddress << PAGE_SHIFT2) + (V & (PAGE_SIZE2 - 1)));}
			case 1:	{PageTableEntry4KB *E = Page;		if(!E->Present){return InvalidPointer;}					return (void *)(((uint64_t)E->PhysicalAddress << PAGE_SHIFT) + (V & (PAGE_SIZE - 1)));}
		}
	}
	return InvalidPointer;
}

//	Returns Entry
void *WalkEmulatedPageTree(PageCoordinate_t PC, void *PT, uint32_t *Lvl){
	const uint32_t Idx[6] = {0, PC.L1, PC.L2, PC.L3, PC.L4, PC.L5};
	const bool En[6] = {false, PC.EnableL1, PC.EnableL2, PC.EnableL3, PC.EnableL4, PC.EnableL5};
	volatile uint64_t *T = (volatile uint64_t *)PT;
	uint32_t L = *Lvl;
	if((L < 1) || (L > 5)){return InvalidPointer;}

	for(; L; --L){
		if(!En[L]){break;}
		//	Page Table Entry
		volatile uint64_t *E = T + Idx[L];
		// if(!(*E)){*Lvl = L;	return NULL;}
		//	Bit 0 clear but entry non-zero: skeleton leaf. Bit 7 is PS at levels 3 and 2 (at level 1 it is PAT).
		const bool Present = ((*E) & 0x1) || (L == 1), PageSizeEnabled = (L==2) || (L==3)? ((*E >> 7) & 0x1): 0x00;
		if(!Present){break;}else if(PageSizeEnabled){*Lvl = L;	return (void *)E;}
		switch(L){
			case 5: {T = (uint64_t *)((uint64_t)((PML5Entry *)E)->PhysicalAddress << PAGE_SHIFT);			break;}
			case 4: {T = (uint64_t *)((uint64_t)((PML4Entry *)E)->PhysicalAddress << PAGE_SHIFT);			break;}
			case 3: {T = (uint64_t *)((uint64_t)((PDPTEntryDirectory *)E)->PhysicalAddress << PAGE_SHIFT);	break;}
			case 2: {T = (uint64_t *)((uint64_t)((PageDirectoryEntry *)E)->PhysicalAddress << PAGE_SHIFT);	break;}
		}
		if(L == 1){break;}
	}
	*Lvl = L;
	return (void *)(T + Idx[L]);
}

#define PageInMemoryFlagUsetBit	(((uint32_t)UINT16_MAX << 16) | ReadWritable)
#define PresentBitUsetBit		(((uint32_t)UINT16_MAX << 16) | SupervisorMode)
bool UpdatePageTable(void *Virtual, uint64_t NBytes, PageAllocationFlags_e Flags, uint8_t ProtectionKey){
	bool L5Enabled = IsLA57Enabled();
	if(__check(Flags, PresentBitUsetBit)){gPagePtr = (GetIState())->IdentityPageTableMax;}
	void *PageTable = GetPageTable(&L5Enabled, _StoredPageTableMode, NULL);
	//	XD is a reserved bit (fault) unless EFER.NXE is set.
	uint32_t EferLow, EferHigh;
	__asm__ volatile("rdmsr" : "=a"(EferLow), "=d"(EferHigh) : "c"(0xC0000080U));
	const bool NX = (EferLow >> 11) & 1;
	//	Cover whole pages: an unaligned start must not shorten the range (only NBytes used to be rounded).
	{const uint64_t Lead = (uint64_t)Virtual & (PAGE_SIZE - 1);	Virtual = (void *)((uint64_t)Virtual - Lead);	NBytes = __roundup(NBytes + Lead, PAGE_SIZE);}
	GatedExecution(Mtx, {
		while(NBytes){
			//	Level in: top level. Level out: the level the walk stopped at (3: 1GB, 2: 2MB, 1: 4KB).
			uint32_t Level = IsLA57Enabled()? 5: 4;
			PageCoordinate_t PC = U64ToPageCoordinate((uint64_t)Virtual);
			void *PT = WalkEmulatedPageTree(PC, PageTable, &Level);
			//	WalkEmulatedPageTree returns the slot where it stopped EVEN WHEN THAT SLOT IS EMPTY, so `!PT` never fires.
			//	Writing flags into an empty slot creates a present mapping of physical 0. Only a non-zero leaf may be updated:
			//	levels 3 and 2 must carry PS (otherwise it is a missing or non-present table pointer), level 1 must be non-zero,
			//	and levels 5 and 4 are never leaves.
			const uint64_t Raw = PT? *(volatile uint64_t *)PT: 0;
			if(!Raw || (Level > 3) || ((Level > 1) && !(Raw & (1ULL << 7)))){_DebugPrintf("\nFailed to get PT");	GatedReturn(Mtx, false);}
			//	Step to the end of THIS leaf (it can be larger than the request, or the request can start inside it).
			const uint64_t Span = 1ULL << (PAGE_SHIFT + (9 * (Level - 1)));
			uint64_t Step = Span - ((uint64_t)Virtual & (Span - 1));
			if(Step > NBytes){Step = NBytes;}
			const bool XD = (!__check(Flags, ExecuteEnable) && NX);
			switch(Level){
				case 3: {
					PDPTEntry1GB *L3 = (PDPTEntry1GB *)PT;
					L3->PageInMemory = !__check(Flags, PageInMemoryFlagUsetBit);
					L3->Present = !__check(Flags, PresentBitUsetBit);
					L3->ExecuteDisable = XD;
					L3->PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable);
					L3->PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable);
					L3->ReadWrite = __check(Flags, ReadWritable);
					L3->UserMode = __check(Flags, UserMode);
					L3->ProtectionKey = ProtectionKey;
					break;
				} case 2: {
					PageDirectoryEntry2MB *L2 = (PageDirectoryEntry2MB *)PT;
					L2->PageInMemory = !__check(Flags, PageInMemoryFlagUsetBit);
					L2->Present = !__check(Flags, PresentBitUsetBit);
					L2->ExecuteDisable = XD;
					L2->PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable);
					L2->PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable);
					L2->ReadWrite = __check(Flags, ReadWritable);
					L2->UserMode = __check(Flags, UserMode);
					L2->ProtectionKey = ProtectionKey;
					break;
				} default: {
					PageTableEntry4KB *L1 = (PageTableEntry4KB *)PT;
					L1->PageInMemory = !__check(Flags, PageInMemoryFlagUsetBit);
					L1->Present = !__check(Flags, PresentBitUsetBit);
					L1->ExecuteDisable = XD;
					L1->PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable);
					L1->PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable);
					L1->ReadWrite = __check(Flags, ReadWritable);
					L1->UserMode = __check(Flags, UserMode);
					L1->ProtectionKey = ProtectionKey;
					break;
				}
			}
			InvalidatePage(Virtual);
			Virtual += Step;
			NBytes -= Step;
		}
	});
	return true;
}

//	Points the VA to PA2
//	Doesnt touch the old PA
//!	Do not use, Is unstable	
void __deprecated RepointVirtualAddress(void *VA, void *NPA, uint64_t Bytes){
	GatedExecution(Mtx, {
		while(Bytes){
			PageCoordinate_t PC = U64ToPageCoordinate((uint64_t)VA);
			uint64_t PgSize = InvalidPointer64;
			QuickPageWalk(PC, Page){
				PrintPage(PC);
				UpdateAllocationTableByPhysical((uint64_t)NPA, UATValidBit | UATPageAllocationType | UATPageCoordinate, true, PATUsedRegion, true, PC);
				switch(PageLvl){
					case 5:		{SetPagePhysicalAddress(*(PML5Entry *)Page, (uint64_t)NPA >> PAGE_SHIFT);			InvalidatePage(VA);	_DebugPrintf("Page is L5");	GatedReturn(Mtx, );}
					case 4:		{SetPagePhysicalAddress(*(PML4Entry *)Page, (uint64_t)NPA >> PAGE_SHIFT);			InvalidatePage(VA);	_DebugPrintf("Page is L4");	GatedReturn(Mtx, );}
					case 3:		{
						SetPagePhysicalAddress(*(PDPTEntryDirectory *)Page, (uint64_t)NPA >> PAGE_SHIFT3);			InvalidatePage(VA);
						if(((PDPTEntryDirectory *)Page)->PageSize){PgSize = PAGE_SIZE3;}else{_DebugPrintf("Page has no PS");	GatedReturn(Mtx, );}
						break;
					} case 2:	{
						SetPagePhysicalAddress(*(PageDirectoryEntry2MB *)Page, (uint64_t)NPA >> PAGE_SHIFT2);		InvalidatePage(VA);
						if(((PageDirectoryEntry *)Page)->PageSize){PgSize = PAGE_SIZE2;}else{_DebugPrintf("Page has no PS");	GatedReturn(Mtx, );}
						break;
					} case 1:	{
						SetPagePhysicalAddress(*(PageTableEntry4KB *)Page, (uint64_t)NPA >> PAGE_SHIFT);			InvalidatePage(VA);	PgSize = PAGE_SIZE;	break;}
					default:	{_DebugPrintf("\n[RepointVirtualAddress:1]:\tInvalid Page %z:0b%2z", PageLvl, PC);	break;}
				}
			}else{_DebugPrintf("\n[RepointVirtualAddress:2]:\tInvalid Page %z:0b%2z", PageLvl, PC);}
			if(PgSize < Bytes){Bytes -= PgSize;}else{break;}
			NPA += PgSize;	VA += PgSize;
		}
	});
	return;
}


#define QuickPageTableAlloc(TotalBytes, PC)	PageCoordinate_t PC = {0};	{\
	uint64_t TotalBytes##Rem = TotalBytes, TotalBytes##_1GB = TotalBytes##Rem / PAGE_SIZE3;	TotalBytes##Rem %= PAGE_SIZE3;	\
	if(TotalBytes##Rem >= PAGE_SIZE3 - 8*PAGE_SIZE2){TotalBytes##_1GB++;	TotalBytes##Rem = 0;}	\
	uint64_t TotalBytes##_2MB = TotalBytes##Rem / PAGE_SIZE2;				TotalBytes##Rem %= PAGE_SIZE2;	\
	if(TotalBytes##Rem >= PAGE_SIZE2 - 8*PAGE_SIZE){TotalBytes##_2MB++;	TotalBytes##Rem = 0;}	\
	uint64_t TotalBytes##_4KB = __roundup(TotalBytes##Rem, PAGE_SIZE) / PAGE_SIZE;	\
	PC = PageTableAlloc(TotalBytes##_1GB, TotalBytes##_2MB, TotalBytes##_4KB);	}
#define BufferPageTableAlloc(Count, Bfr, PC)	\
	PageCoordinate_t PC = {0};	{uint64_t _##Count##_1GB = 0, _##Count##_2MB = 0, _##Count##_4KB = 0;	\
	for(uint64_t cc = 0; cc < Count; ++cc){uint64_t _##Count##Rem = Bfr[cc].PhysicalLimit - (uint64_t)Bfr[cc].PhysicalBase;	\
		_##Count##_1GB += _##Count##Rem / PAGE_SIZE3;	_##Count##Rem %= PAGE_SIZE3;			\
		if(_##Count##Rem >= PAGE_SIZE3 - (8*PAGE_SIZE2)){_##Count##_1GB++;	_##Count##Rem = 0;}	\
		_##Count##_2MB += _##Count##Rem / PAGE_SIZE2;	_##Count##Rem %= PAGE_SIZE2;			\
		if(_##Count##Rem >= PAGE_SIZE2 - (8*PAGE_SIZE)){_##Count##_2MB++;	_##Count##Rem = 0;}	\
		_##Count##_4KB += __roundup(_##Count##Rem, PAGE_SIZE) / PAGE_SIZE;						\
	}	PC = PageTableAlloc(_##Count##_1GB, _##Count##_2MB, _##Count##_4KB);}
void PrintPage(PageCoordinate_t PC);
static void PTAFailure(uint64_t Level, PageCoordinate_t At, uint64_t Left1GB, uint64_t Left2MB, uint64_t Left4KB, uint64_t TablesTaken){
	volatile InternalAllocationState *IS = GetIState();
	_DebugPrintf("\n[L%z]:Failed to discover Free Memory\n\tAt: 0b%2z\tIdentityMax: 0b%2z\tLeft{1GB:%z 2MB:%z 4KB:%z}\tTablesTaken:%z\tReady:%z\tDescriptors:%z", 
		Level, At, IS->IdentityPageTableMax, Left1GB, Left2MB, Left4KB, TablesTaken, (uint64_t)IS->Ready, IS->TotalDescriptors);
	PrintPage(At);
	__chalt(true);
}
//*	This function allocates Addresses on the Page Table.
PageCoordinate_t PageTableAlloc(uint64_t _1GB, uint64_t _2MB, uint64_t _4KB){
	//	Allocate Memory based off of the
	InternalAllocationState *IS = GetIState();
	PageCoordinate_t PC = gPagePtr, _PC = IS->IdentityPageTableMax;
	bool Usable = false;
	// _DebugPrintf("\nPage Allocating %z GBs, %z MBs, %z KBs\t(%z)", _1GB, _2MB, _4KB, (_1GB * PAGE_SIZE3) + (_2MB * PAGE_SIZE2) + (_4KB * PAGE_SIZE));
	_DebugPrintf("\tP[%z:%z:%z]", _1GB, _2MB, _4KB);
	// _4KB /= 4;	_2MB /= 2;
	uint64_t PtrCtr = 0;
	static void *__linkersection(.bss) PtrsToAllocate[512];
	//	1 Extra Non-Present Page to catch overwrites/reads
	uint64_t __1GB = _1GB, __2MB = _2MB, __4KB = _4KB + 1;
	GatedExecution(Mtx, {
		while(true){
			if(!__1GB && !__2MB && !__4KB){break;}
			//	1 Extra Non-Present Page to catch overwrites/reads
			if(Usable){;}else{__1GB = _1GB;	__2MB = _2MB;	__4KB = _4KB + 1;	PC = _PC;	PtrCtr = 0;}
			QuickPageWalk(_PC, Page){
				switch(PageLvl){
					case 5: {
						PML5Entry *E = Page;
						if(E->Present || E->PageInMemory){Usable = false;	AddPageCoordinate(&_PC, PAGE_SIZE3 * PagingTableLength * PagingTableLength);}else{
							uint64_t Count = 0;
							SimpleMemoryRangeDescriptor_t *Bfr = QueryFreeMemory(InvalidPointer, 1, &Count, TypeMask1, sizeof(TypeMask1));
							if(!Bfr || !Count){PTAFailure(5, _PC, __1GB, __2MB, __4KB, PtrCtr);}
							for(uint64_t cc = 0; cc < Count; ++cc){PtrsToAllocate[PtrCtr + cc] = Bfr[cc].PhysicalBase;}	PtrCtr += Count;
							*E = (PML5Entry){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
								.PageLevelWriteThrough = false, .PhysicalAddress = 0, .Present = true, .ReadWrite = true, .UserMode = false};
							{VirtualAddress VA = InitVirtualAddress(_PC);	InvalidatePage((void *)VirtualAddressToU64(VA));}
							SetPagePhysicalAddress(*E, (uint64_t)Bfr[0].PhysicalBase >> PAGE_SHIFT);
							Usable = true;
						}
						break;
					} case 4: {
						PML4Entry *E = Page;
						if(E->Present || E->PageInMemory){Usable = false;	AddPageCoordinate(&_PC, PAGE_SIZE3 * PagingTableLength);}else{
							uint64_t Count = 0;
							SimpleMemoryRangeDescriptor_t *Bfr = QueryFreeMemory(InvalidPointer, 1, &Count, TypeMask1, sizeof(TypeMask1));
							if(!Bfr || !Count){PTAFailure(4, _PC, __1GB, __2MB, __4KB, PtrCtr);}
							for(uint64_t cc = 0; cc < Count; ++cc){PtrsToAllocate[PtrCtr + cc] = Bfr[cc].PhysicalBase;}	PtrCtr += Count;
							*E = (PML4Entry){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
								.PageLevelWriteThrough = false, .PhysicalAddress = 0, .Present = true, .ReadWrite = true, .UserMode = false};
							{VirtualAddress VA = InitVirtualAddress(_PC);	InvalidatePage((void *)VirtualAddressToU64(VA));}
							SetPagePhysicalAddress(*E, (uint64_t)Bfr[0].PhysicalBase >> PAGE_SHIFT);
							Usable = true;
						}
						break;
					} case 3: {
						PDPTEntryDirectory *E = Page;
						if(E->Present || (E->PageInMemory && E->PageSize)){Usable = false;	AddPageCoordinate(&_PC, PAGE_SIZE3);}else{
							if(!__1GB){
								uint64_t Count = 0;
								SimpleMemoryRangeDescriptor_t *Bfr = QueryFreeMemory(InvalidPointer, 1, &Count, TypeMask1, sizeof(TypeMask1));
								if(!Bfr || !Count){PTAFailure(3, _PC, __1GB, __2MB, __4KB, PtrCtr);}
								for(uint64_t cc = 0; cc < Count; ++cc){PtrsToAllocate[PtrCtr + cc] = Bfr[cc].PhysicalBase;}	PtrCtr += Count;
								*E = (PDPTEntryDirectory){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
									.PageLevelWriteThrough = false, .PageSize = false, .PhysicalAddress = 0x00, .Present = true, .ReadWrite = true, .UserMode = false};
								SetPagePhysicalAddress(*E, (uint64_t)Bfr[0].PhysicalBase >> PAGE_SHIFT);
								{VirtualAddress VA = InitVirtualAddress(_PC);	InvalidatePage((void *)VirtualAddressToU64(VA));}
							}else{__1GB--;	*E = (PDPTEntryDirectory){0};	E->PageSize = true;	AddPageCoordinate(&_PC, PAGE_SIZE3);}
							Usable = true;
						}
						break;
					} case 2: {
						PageDirectoryEntry *E = Page;
						if(E->Present || (E->PageInMemory && E->PageSize)){Usable = false;	AddPageCoordinate(&_PC, PAGE_SIZE2);}else{
							if(!__2MB){
								uint64_t Count = 0;
								SimpleMemoryRangeDescriptor_t *Bfr = QueryFreeMemory(InvalidPointer, 1, &Count, TypeMask1, sizeof(TypeMask1));
								if(!Bfr || !Count){PTAFailure(2, _PC, __1GB, __2MB, __4KB, PtrCtr);}
								for(uint64_t cc = 0; cc < Count; ++cc){PtrsToAllocate[PtrCtr + cc] = Bfr[cc].PhysicalBase;}	PtrCtr += Count;
								*E = (PageDirectoryEntry){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
									.PageLevelWriteThrough = false, .PageSize = false, .PhysicalAddress = 0x00, .Present = true, .ReadWrite = true, .UserMode = false};
								SetPagePhysicalAddress(*E, (uint64_t)Bfr[0].PhysicalBase >> PAGE_SHIFT);
								{VirtualAddress VA = InitVirtualAddress(_PC);	InvalidatePage((void *)VirtualAddressToU64(VA));}
							}else{__2MB--;	*E = (PageDirectoryEntry){0};	E->PageSize = true;	AddPageCoordinate(&_PC, PAGE_SIZE2);}
							Usable = true;
						}
						break;
					} case 1: {
						PageTableEntry4KB *E = Page;
						if(E->Present || E->PageInMemory){Usable = false;}else{Usable = true;	if(__4KB){__4KB--;	*E = (PageTableEntry4KB){0};}}
						AddPageCoordinate(&_PC, PAGE_SIZE);
						break;
					} default: {_DebugPrintf("\n[PageTableAlloc]Invalid Page");}
				}
			}else{break;}
		}
	});
	//	This can fail and lead to inf looping between PageTableAlloc and UpdateSubDescriptorTable
	for(uint64_t cc = 0; cc < PtrCtr; ++cc){
		const uint64_t Tmp = (uint64_t)PtrsToAllocate[cc] / PAGE_SIZE2;
		UpdateAllocationTableByPhysical((uint64_t)PtrsToAllocate[cc], UATPageAllocationType | UATPageCoordinate | UATValidBit, false, PATUsedRegion, U64ToPageCoordinate(Tmp), (uint32_t)true, UINT32_MAX);
	}
	gPagePtr = PC;
	return PC;
}

#pragma region Initialisation Memory Management/Discovery
EFI_MEMORY_DESCRIPTOR *QueryCandidatePool(
	const void *D_, const uint32_t StructSize, uint64_t *TotalPages, const uint64_t N, const uint64_t RequiredPages, 
	const EFI_MEMORY_TYPE *TypeRequirements, const uint64_t TypeRequirementBufferSize, const uint64_t AttrMask
){
	int64_t Candidate = -1;
	uint64_t NCandidateEntries = InvalidPointer64, CandidateElapsedPages = InvalidPointer64;
	// _DebugPrintf("\nRequirements:\t%z Pages\tAttributes: %2z\tTypeRequirements: ", (uint64_t)RequiredPages, (uint64_t)AttrMask);
	// 	for(uint32_t cc = 0; cc < (TypeRequirementBufferSize / sizeof(EFI_MEMORY_TYPE)); ++cc){_DebugPrintf("%z, ", (uint64_t)(TypeRequirements[cc]));}
	for(uint64_t cc = 0; cc < N; ++cc){
		GetEfiMemoryDescriptor(D, D_, cc, StructSize);
		bool Usable = memcheckl((uint32_t *)TypeRequirements, D->Type, TypeRequirementBufferSize) && ((AttrMask & D->Attribute) == 0);
		if(Usable){
			uint64_t RemainingPages = (uint64_t)RequiredPages, ElapsedPages = 0, cc_ = cc, Address = D->PhysicalStart;
			//	Check that the Next Entry is contiguous, since D2 starts as D, then cc_ == 0 will always go through
			for(; (cc_ < N) && RemainingPages; ++cc_){
				GetEfiMemoryDescriptor(D2, D_, cc_, StructSize);
				if(D2->PhysicalStart != Address){break;}
				ElapsedPages += D2->NumberOfPages;
				Address = D2->PhysicalStart + (D2->NumberOfPages * PAGE_SIZE);
				Usable = memcheckl((uint32_t *)TypeRequirements, D2->Type, TypeRequirementBufferSize) && ((AttrMask & D2->Attribute) == 0);
				if(Usable){if(D2->NumberOfPages > RemainingPages){RemainingPages = 0;	break;}else{RemainingPages -= D2->NumberOfPages;}}else{break;}
			}
			//	The currently Viewed entry elapses more pages than the candidate.
			if(RemainingPages){continue;}else{
				if((ElapsedPages - RequiredPages) <= (CandidateElapsedPages - RequiredPages)){
					CandidateElapsedPages = ElapsedPages;	NCandidateEntries = cc_ - cc;	Candidate = cc;
				}else{continue;}
			}
		}
	}
	if((Candidate == -1) || (NCandidateEntries == InvalidPointer64) || (CandidateElapsedPages == InvalidPointer64)){_DebugPrintf("\nFailed to find valid Candidate");	*TotalPages = 0;	return NULL;}
	GetEfiMemoryDescriptor(D, D_, Candidate, StructSize);
	memset((void *)(D->PhysicalStart), 0, CandidateElapsedPages * PAGE_SIZE);
	_DebugPrintf("\nCandidate: 0x%0z, TotalPages: %1z", D->PhysicalStart, CandidateElapsedPages);
	*TotalPages = CandidateElapsedPages;
	return D;
}
//*	A fork of QueryCandidatePool, modifies EFI_MEMORY_DESCRIPTOR Type.
EFI_MEMORY_DESCRIPTOR *AllocateCandidatePool(const void *D_, const uint32_t StructSize, uint64_t *TotalPages, const uint64_t N, const uint64_t RequiredPages, 
	const EFI_MEMORY_TYPE *TypeRequirements, const uint64_t TypeRequirementBufferSize, const uint64_t AttrMask
){
	EFI_MEMORY_DESCRIPTOR *Candidate = QueryCandidatePool(D_, StructSize, TotalPages, N, RequiredPages, TypeRequirements, TypeRequirementBufferSize, AttrMask);
	if(Candidate){
		uint64_t Tmp = (*TotalPages);
		for(uint64_t cc = 0; Tmp; ++cc){
			GetEfiMemoryDescriptor(D, Candidate, cc, StructSize);
			D->Type = KernelBinarySpace;
			if(Tmp < D->NumberOfPages){break;}else{Tmp -= D->NumberOfPages;}
		}
		memset((void *)(Candidate->PhysicalStart), 0, (*TotalPages) * PAGE_SIZE);
		return Candidate;
	}
	return NULL;
}
//*	Describes the run of contiguous, same-Type descriptors starting at index *Counter.
//*	On return: *ElapsedEntries / *ElapsedPages describe that run, *Counter indexes the first entry AFTER it,
//*	and the return value is the FIRST entry OF the run (NULL once *Counter >= N).
static EFI_MEMORY_DESCRIPTOR *QueryContiguousDescriptors(const void *D_, const uint32_t StructSize, 
	uint64_t *ElapsedEntries, uint64_t *ElapsedPages, uint64_t *Counter, const uint64_t N
){
	(*ElapsedEntries) = 0;
	(*ElapsedPages) = 0;
	if((*Counter) >= N){return NULL;}
	GetEfiMemoryDescriptor(D, D_, (*Counter), StructSize);
	uint64_t Address = D->PhysicalStart;
	for(; (*Counter) < N; ++(*Counter)){
		GetEfiMemoryDescriptor(D2, D_, (*Counter), StructSize);
		//	A gap, an overlap or a Type change ends the run. The first entry always passes, so Entries >= 1.
		if((D2->PhysicalStart != Address) || (D2->Type != D->Type)){break;}
		Address = D2->PhysicalStart + (D2->NumberOfPages * PAGE_SIZE);
		(*ElapsedEntries)++;	(*ElapsedPages) += D2->NumberOfPages;
	}
	return D;
}
#pragma region Initialisation
static void InitialiseTemporaryPageTable(uint64_t TotalMemorySize){
	static __linkersection(.bss) __align(4096) PML5Table       L5;
	static __linkersection(.bss) __align(4096) PML4Table       L4;
	static __linkersection(.bss) __align(4096) PDPTEntry1GB    L3[PagingTableLength];
    bool _L5 = IsLA57Enabled();
	if(_L5){
		for(uint32_t cc = 0; cc < PagingTableLength; cc++){
			L5[cc] = (PML5Entry){
				.ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
				.Present = true, .UserMode = false, .PageLevelWriteThrough = false, 
				.PhysicalAddress = (uint64_t)&L4 >> PAGE_SHIFT, .ReadWrite = true
			};
			SetPagePhysicalAddress(L5[cc], (uint64_t)&L4 >> PAGE_SHIFT);
		}
	}
	for(uint32_t cc = 0; cc < PagingTableLength; cc++){
		L4[cc] = (PML4Entry){
			.ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
			.Present = true, .UserMode = false, .PageLevelWriteThrough = false, 
			.PhysicalAddress = (uint64_t)&L3 >> PAGE_SHIFT, .ReadWrite = true
		};
		SetPagePhysicalAddress(L4[cc], (uint64_t)&L3 >> PAGE_SHIFT);
	}
	uint64_t GBs = __roundup(TotalMemorySize, PAGE_SIZE3) / PAGE_SIZE3, TotalL3 = __min(GBs, PagingTableLength);
    for(uint64_t cc = 0; cc < TotalL3; cc++){
		L3[cc] = (PDPTEntry1GB){
			.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, 
            .PageLevelCacheDisable = false, .PageLevelWriteThrough = false, 
            .PhysicalAddress = cc, .Present = true, .UserMode = false, .ReadWrite = true, 
            .Global = false, .Dirty = false, .PageSize = true, .PageAttributeTable = false
        };
		SetPagePhysicalAddress(L3[cc], cc);
    }
    LoadPageTree((void *)(_L5? (void *)&L5: (void *)&L4), 0x10, 0x08, (bool64_t)_L5);
	return;
}
//	We now only Initialise an L2 Identity Mapped Page Table.
//	Mainly because we require at least that much Precision to ensure that QueryFreeMemory(At least in the Beginning of Initialisation) can cope with 
VirtualAddress InstantiatePageTable(const void *D_, const uint64_t StructSize, const uint64_t N, const uint64_t TotalMemoryPages){
	if(!_1GPageSupport()){_DebugPrintf("\nThe CPU does not support 1G Pages, cannot Continue Execution");	__chalt(true);}
	bool _L = IsLA57Enabled();
	void *PT = GetPageTable(&_L, _1To1MappingMode, NULL);
	(GetPageTable(&_L, _UpdatePageTableMode, PT));
	InitialiseTemporaryPageTable(TotalMemoryPages * PAGE_SIZE);

	//	We will accomodate the neccessary L3/L2/L1 for mapped Tables, 
	//	
	//	within L5/L4 Tables, the Proceeding L4s from the Identity Mapped Table will correspond to the "Free" Page Table that respects EFI_MEMORY_DESCRIPTOR Flag Requirements.
	const uint64_t L2Entries = __roundupt(TotalMemoryPages * PAGE_SIZE, PAGE_SIZE2) / PAGE_SIZE2, 
			L3Entries = __roundup(L2Entries, PagingTableLength) / PagingTableLength, 
			L4Entries = __roundup(L3Entries, PagingTableLength) / PagingTableLength;
	const uint64_t L2Tables = __roundup(L2Entries, PagingTableLength) / PagingTableLength, 
					L3Tables = __roundup(L3Entries, PagingTableLength) / PagingTableLength, 
					L4Tables = __roundup(L4Entries, PagingTableLength) / PagingTableLength;
	uint64_t RequiredPages = L2Tables + L3Tables + L4Tables, CandidatePages = 0;
	EFI_MEMORY_DESCRIPTOR *Candidate = AllocateCandidatePool(D_, StructSize, &CandidatePages, N, RequiredPages, TypeMask1, sizeof(TypeMask1), AttributeMask);
	if(!Candidate){
		_DebugPrintf("\nThe System does not have enough Installed Random-Access-Memory or the Startup Configuration may be corrupted, Cannot continue Operation\n\t\"Please Restart the Machine\".");	__chalt(true);}
	void *RootTable = (void *)(Candidate->PhysicalStart);
	uint64_t Offset = 0, Pointer = 0;	if(IsLA57Enabled()){
		PML5Entry *L5 = RootTable + Offset;
		memset((void *)L5, 0, PAGE_SIZE);
		Pointer += sizeof(PML5Table);
		Offset += sizeof(PML5Table);
		for(uint64_t cc = 0; cc < L4Tables; ++cc){
			L5[cc] = (PML5Entry){
				.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .UserMode = false, .ReadWrite = true, 
				.PageLevelCacheDisable = false, .PageLevelWriteThrough = false, .PhysicalAddress = 0x00, .Present = true};
			SetPagePhysicalAddress(L5[cc], ((uint64_t)RootTable + Pointer + (cc * sizeof(PML4Table))) >> PAGE_SHIFT);
		}
	}
	Pointer += L4Tables * sizeof(PML4Table);
	for(uint64_t cc = 0; cc < L4Tables; ++cc){
		PML4Entry *L4 = RootTable + Offset;
		Offset += sizeof(PML4Table);
		memset((void *)L4, 0, PAGE_SIZE);
		for(uint64_t cc_ = 0; cc_ < L3Tables; ++cc_){
			L4[cc_] = (PML4Entry){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .UserMode = false, .ReadWrite = true, 
				.PageLevelCacheDisable = false, .PageLevelWriteThrough = false, .PhysicalAddress = 0x00, .Present = true};
			uint64_t Phys = ((uint64_t)RootTable) + Pointer + (cc_ * sizeof(PDPTTable));
			SetPagePhysicalAddress(L4[cc_], Phys >> PAGE_SHIFT);
		}
	}
	Pointer += L3Tables * sizeof(PDPTTable);
	for(uint64_t cc = 0; cc < L3Tables; ++cc){
		PDPTEntryDirectory *L3 = RootTable + Offset;
		memset((void *)L3, 0, PAGE_SIZE);
		Offset += sizeof(PDPTTable);
		for(uint64_t cc_ = 0; cc_ < L2Tables; ++cc_){
			L3[cc_] = (PDPTEntryDirectory){.Accessed = false, .ExecuteDisable = false, .PageInMemory = true, .PageLevelCacheDisable = false, 
				.PageLevelWriteThrough = false, .PageSize = false, .PhysicalAddress = 0x00, .Present = true, .ReadWrite = true, .UserMode = false};
			uint64_t Phys = (uint64_t)RootTable + Pointer + (cc_ * sizeof(PageDirectory));
			SetPagePhysicalAddress(L3[cc_], Phys >> PAGE_SHIFT);
		}
	}
	uint64_t Max = __roundupt(TotalMemoryPages * PAGE_SIZE, PAGE_SIZE2) / PAGE_SIZE2;
	for(uint64_t cc = 0; cc < L2Tables; ++cc){
		PageDirectoryEntry2MB *L2 = RootTable + Offset;
		Offset += sizeof(PageDirectory);
		for(uint64_t cc_ = 0; cc_ < PagingTableLength; ++cc_){
			L2[cc_] = (PageDirectoryEntry2MB){.Accessed = false, .Dirty = false, .ExecuteDisable = false, .Global = false, 
				.PageAttributeTable = false, .PageInMemory = true, .PageLevelCacheDisable = false, .PageLevelWriteThrough = false, 
				.PageSize = true, .PhysicalAddress = 0x00, .Present = true, .ProtectionKey = 0x00, .ReadWrite = true, .UserMode = false};
			SetPagePhysicalAddress(L2[cc_], ((cc * PagingTableLength) + cc_) % Max);
		}
	}
	LoadPageTree(RootTable, 0x10, 0x08, (bool64_t)_L);
	GetPageTable(&_L, _UpdatePageTableMode, RootTable);
	// InvalidatePages(InvalidPointer, TotalMemoryPages * PAGE_SIZE);
	InvalidateTLB();
	PageCoordinate_t Out = {.EnableL1 = false, .EnableL2 = false, .EnableL3 = false, .EnableL4 = true, 
		.EnableL5 = IsLA57Enabled(), .L1 = 0x00, .L2 = 0, .L3 = 0, .L4 = IsLA57Enabled()? 0: L3Tables, .L5 = IsLA57Enabled()? L4Tables: 0};
	gPagePtr = Out;
	return InitVirtualAddress(Out);
}

void PrintPage(PageCoordinate_t PC){
	bool L5 = IsLA57Enabled();
	uint32_t Lvl = L5? 5: 4;
	void *_pt = GetPageTable(&L5, _StoredPageTableMode, NULL);
	void *E = WalkEmulatedPageTree(PC, _pt, &Lvl);
	_DebugPrintf("\n{0b%2z:0x%0z}", PC, E);
	if(E == InvalidPointer){_DebugPrintf("\t{null}");}else{
		switch(Lvl){
			case 5: {
				PML5Entry *L5 = E;
				_DebugPrintf("\tPML5\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  PIM:%z  PADR:0x%0z  ExD:%z}", 
					(uint64_t)L5->Present, (uint64_t)L5->ReadWrite, (uint64_t)L5->UserMode, (uint64_t)L5->PageLevelWriteThrough, (uint64_t)L5->PageLevelCacheDisable, 
					(uint64_t)L5->Accessed, (uint64_t)L5->PageInMemory, (uint64_t)L5->PhysicalAddress, (uint64_t)L5->ExecuteDisable);
				break;
			} case 4: {
				PML4Entry *L4 = E;
				_DebugPrintf("\tPML4\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  PIM:%z  PADR:0x%0z  ExD:%z}", 
					(uint64_t)L4->Present, (uint64_t)L4->ReadWrite, (uint64_t)L4->UserMode, (uint64_t)L4->PageLevelWriteThrough, (uint64_t)L4->PageLevelCacheDisable, 
					(uint64_t)L4->Accessed, (uint64_t)L4->PageInMemory, (uint64_t)L4->PhysicalAddress, (uint64_t)L4->ExecuteDisable);
				break;
			} case 3: {
				PDPTEntry1GB *L3 = E;	if(L3->PageSize){
					_DebugPrintf("\tPDPT(1GB)\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  D:%z  G:%z  PIM:%z  PAT:%z  PADR:0x%0z  PK:%z  ExD:%z}", 
					(uint64_t)L3->Present, (uint64_t)L3->ReadWrite, (uint64_t)L3->UserMode, (uint64_t)L3->PageLevelWriteThrough, (uint64_t)L3->PageLevelCacheDisable, (uint64_t)L3->Accessed, (uint64_t)L3->Dirty, 
					(uint64_t)L3->Global, (uint64_t)L3->PageInMemory, (uint64_t)L3->PageAttributeTable, (uint64_t)L3->PhysicalAddress << PAGE_SHIFT3, (uint64_t)L3->ProtectionKey, (uint64_t)L3->ExecuteDisable);
				}else{_DebugPrintf("\tPDPT\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  PIM:%z  PADR:0x%0z  ExD:%z}", 
					(uint64_t)((PDPTEntryDirectory *)L3)->Present, (uint64_t)((PDPTEntryDirectory *)L3)->ReadWrite, (uint64_t)((PDPTEntryDirectory *)L3)->UserMode, 
					(uint64_t)((PDPTEntryDirectory *)L3)->PageLevelWriteThrough, (uint64_t)((PDPTEntryDirectory *)L3)->PageLevelCacheDisable, (uint64_t)((PDPTEntryDirectory *)L3)->Accessed, 
					(uint64_t)((PDPTEntryDirectory *)L3)->PageInMemory, (uint64_t)((PDPTEntryDirectory *)L3)->PhysicalAddress << PAGE_SHIFT3, (uint64_t)((PDPTEntryDirectory *)L3)->ExecuteDisable);
				}
				break;
			} case 2: {
				PageDirectoryEntry2MB *L2 = E;	if(L2->PageSize){
					_DebugPrintf("\tPD(2MB)\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  D:%z  G:%z  PIM:%z  PAT:%z  PADR:0x%0z  PK:%z  ExD:%z}", 
						(uint64_t)L2->Present, (uint64_t)L2->ReadWrite, (uint64_t)L2->UserMode, (uint64_t)L2->PageLevelWriteThrough, (uint64_t)L2->PageLevelCacheDisable, (uint64_t)L2->Accessed, (uint64_t)L2->Dirty, 
						(uint64_t)L2->Global, (uint64_t)L2->PageInMemory, (uint64_t)L2->PageAttributeTable, (uint64_t)L2->PhysicalAddress << PAGE_SHIFT2, (uint64_t)L2->ProtectionKey, (uint64_t)L2->ExecuteDisable);
				}else{_DebugPrintf("\tPD\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  PIM:%z  PADR:0x%0z  ExD:%z}", 
					(uint64_t)((PageDirectoryEntry2MB *)L2)->Present, (uint64_t)((PageDirectoryEntry2MB *)L2)->ReadWrite, (uint64_t)((PageDirectoryEntry2MB *)L2)->UserMode, 
					(uint64_t)((PageDirectoryEntry2MB *)L2)->PageLevelWriteThrough, (uint64_t)((PageDirectoryEntry2MB *)L2)->PageLevelCacheDisable, (uint64_t)((PageDirectoryEntry2MB *)L2)->Accessed, 
					(uint64_t)((PageDirectoryEntry2MB *)L2)->PageInMemory, (uint64_t)((PageDirectoryEntry2MB *)L2)->PhysicalAddress << PAGE_SHIFT2, (uint64_t)((PageDirectoryEntry2MB *)L2)->ExecuteDisable);
				}
				break;
			} case 1: {
				PageTableEntry4KB *L1 = E;		_DebugPrintf("\tPE\t{P:%z  RW:%z  UM:%z  PLWT:%z  PLCD:%z  A:%z  D:%z  G:%z  PIM:%z  PAT:%z  PADR:0x%0z  PK:%z  ExD:%z}", 
					(uint64_t)L1->Present, (uint64_t)L1->ReadWrite, (uint64_t)L1->UserMode, (uint64_t)L1->PageLevelWriteThrough, (uint64_t)L1->PageLevelCacheDisable, (uint64_t)L1->Accessed, (uint64_t)L1->Dirty, 
					(uint64_t)L1->Global, (uint64_t)L1->PageInMemory, (uint64_t)L1->PageAttributeTable, (uint64_t)L1->PhysicalAddress << PAGE_SHIFT, (uint64_t)L1->ProtectionKey, (uint64_t)L1->ExecuteDisable);
				break;
			} default: {_DebugPrintf("\t{null}");	break;}
		}
	}
}

//	Heavily relies of UEFI's 1:1 Mapping Mode
bool InitialiseAllocationState(void *D_, const uint64_t StructSize, const uint64_t N, const uint64_t TotalMemory){
	if((GetIState())->PhysicalDescriptorIndexes){return true;}	//	Memory already Initialised
	uint64_t		DescriptorAllocation = 0, 
	//	Allocation for SubDescriptors, Temporary. We can expand later.
	//		An entry per 2 Mb
	//		For the 4Gb Default, it's around 2048 Entries in total
					SubDescriptorAllocation = 0, 
	//	Allocation for Physical to Index Wrappers.
					PhysToIndexAllocation = (TotalMemory / PAGE_SIZE) * sizeof(uint16_t);
	//	End address of the last piece seen for each class (TypeMask0..3); -1 = none yet.
	int64_t				TypeEnd[4] = {-1, -1, -1, -1};

	for(uint64_t cc = 0; cc < N; ++cc){
		GetEfiMemoryDescriptor(D, D_, cc, StructSize);
		int Class = memcheckl((uint32_t *)TypeMask0, D->Type, sizeof(TypeMask0))? 0: (memcheckl((uint32_t *)TypeMask1, D->Type, sizeof(TypeMask1))? 1: 
			(memcheckl((uint32_t *)TypeMask2, D->Type, sizeof(TypeMask2))? 2: (memcheckl((uint32_t *)TypeMask3, D->Type, sizeof(TypeMask3))? 3: -1)));
		if(Class < 0){continue;}
		//	A new Descriptor starts whenever this piece is not contiguous with the previous piece of its class.
		if(TypeEnd[Class] != (int64_t)D->PhysicalStart){DescriptorAllocation += sizeof(MemoryRangeDescriptor);}	{
			// GetEfiMemoryDescriptor(_D, D_, cc + 1, StructSize);
			// if((cc + 1) < N){if((D->PhysicalStart + (D->NumberOfPages * PAGE_SIZE)) != _D->PhysicalStart){DescriptorAllocation += sizeof(MemoryRangeDescriptor);}}
		}
		TypeEnd[Class] = D->PhysicalStart + (D->NumberOfPages * PAGE_SIZE);
		//	Allocate Extra for Additional Allocations.
		SubDescriptorAllocation += __roundupt(D->NumberOfPages > (nMB(2ULL) / PAGE_SIZE)? __roundupt(D->NumberOfPages * PAGE_SIZE, nMB(2ULL)) / nMB(2ULL): D->NumberOfPages, SubDescriptorRoundup);
	}
	uint64_t TotalRequiredPages = ((SubDescriptorAllocation * sizeof(MemoryRangeSubDescriptor)) + PhysToIndexAllocation + DescriptorAllocation + sizeof(uint64_t));
			TotalRequiredPages = __roundupt(TotalRequiredPages, PAGE_SIZE) / PAGE_SIZE;

	VirtualAddress VA = {0};
	volatile InternalAllocationState *IState = GetIState();
	VA = InstantiatePageTable(D_, StructSize, N, TotalMemory / PAGE_SIZE);

	uint64_t ElapsedPages = 0;
	EFI_MEMORY_DESCRIPTOR *Candidate = AllocateCandidatePool(D_, StructSize, &ElapsedPages, N, TotalRequiredPages, TypeMask1, sizeof(TypeMask1), AttributeMask);
	if(!Candidate){_DebugPrintf("\nNot enough Memory installed on System; or System Configuration is corrupted. Please Restart.");	__chalt(true);}
	_DebugPrintf("\nInitialising Internal Allocation State");

	*IState = (volatile InternalAllocationState){
		.Descriptors = (MemoryRangeDescriptor *)__roundupt(Candidate->PhysicalStart, PAGE_SIZE), 
		.PhysicalDescriptorIndexes = (uint16_t *)__roundupt(Candidate->PhysicalStart + DescriptorAllocation, PAGE_SIZE), 
		.SubDescriptors = (MemoryRangeSubDescriptor **)__roundupt(Candidate->PhysicalStart + DescriptorAllocation + PhysToIndexAllocation, PAGE_SIZE), 
		.TotalDescriptors = DescriptorAllocation / sizeof(MemoryRangeDescriptor), .TotalSubDescriptors = (SubDescriptorAllocation), .LastAllocation = 0, 
		.CurrentSubDescriptorPool = 0, .TotalSubDescriptorPools = 1, .IdentityPageTableMax = InitPageCoordinate(VA), .Ready = false, .MemoryMaxPages = TotalMemory / PAGE_SIZE, 
	};	*(IState->SubDescriptors) = (MemoryRangeSubDescriptor *)__roundupt(Candidate->PhysicalStart + DescriptorAllocation + PhysToIndexAllocation, PAGE_SIZE) + sizeof(uint64_t);
	_DebugPrintf("\nD:0x%0z, I:0x%0z, SD:0x%0z, TD:%z, TSD:%z, CSDP:%z, TSDP:%z, DP:0b%2z, Max:%z", IState->Descriptors, IState->PhysicalDescriptorIndexes, IState->SubDescriptors, 
		IState->TotalDescriptors, IState->TotalSubDescriptors, IState->CurrentSubDescriptorPool, IState->TotalSubDescriptorPools, IState->IdentityPageTableMax, IState->MemoryMaxPages);
	for(uint64_t cc = 0; cc < (TotalMemory / PAGE_SIZE); ++cc){IState->PhysicalDescriptorIndexes[cc] = UINT16_MAX;}
	TypeEnd[0] = TypeEnd[1] = TypeEnd[2] = TypeEnd[3] = -1;
	uint64_t CurrentSubDescriptor = 0;	{
		int64_t ArrayCtr = -1;
		uint64_t TotalEntries = 0x00, Entries = 0, Pages = 0, Counter = 0, 
				LastAddress = ((EFI_MEMORY_DESCRIPTOR *)D_)->PhysicalStart,	Takeaway = 0;
		EFI_MEMORY_DESCRIPTOR *D = NULL;
		while((D = QueryContiguousDescriptors(D_, StructSize, &Entries, &Pages, &Counter, N)) && N > TotalEntries){
			if(!Pages){continue;}
			TotalEntries += Entries;	ArrayCtr++;
			int Class = memcheckl((uint32_t *)TypeMask0, D->Type, sizeof(TypeMask0))? 0: (memcheckl((uint32_t *)TypeMask1, D->Type, sizeof(TypeMask1))? 1: 
			(memcheckl((uint32_t *)TypeMask2, D->Type, sizeof(TypeMask2))? 2: (memcheckl((uint32_t *)TypeMask3, D->Type, sizeof(TypeMask3))? 3: -1)));
			if(Class < 0){continue;}
			IState->Descriptors[ArrayCtr] = (MemoryRangeDescriptor){.SubDescriptorIndex = CurrentSubDescriptor, .EfiMemoryType = D->Type, .PageLimit = Pages, .Physical = D->PhysicalStart};
			TypeEnd[Class] = D->PhysicalStart + (Pages * PAGE_SIZE);
			for(uint64_t cc_ = 0; cc_ < Pages; ++cc_){IState->PhysicalDescriptorIndexes[(D->PhysicalStart / PAGE_SIZE) + cc_] = (ArrayCtr & UINT16_MAX);}
			//	We split into 2mB descriptors, 
			uint32_t NSubdescriptors = __roundupt(Pages > (nMB(2ULL) / PAGE_SIZE)? __roundupt(Pages * PAGE_SIZE, nMB(2ULL)) / nMB(2ULL): Pages, SubDescriptorRoundup);
			bool IsNonPhysical = memcheckl((uint32_t *)TypeMask3, D->Type, sizeof(TypeMask3)), 
				IsSubDescriptorMapping = ((uint64_t)(IState->SubDescriptors) >= D->PhysicalStart) && ((uint64_t)(IState->SubDescriptors) < (D->PhysicalStart + (Pages * PAGE_SIZE)))? true: false, 
				Touchable = !memcheckl((uint32_t *)TypeMask4, D->Type, sizeof(TypeMask4)), Freeable = !memcheckl((uint32_t *)TypeMask0, D->Type, sizeof(TypeMask0)) && Touchable, 
				IsUsed = memcheckl((uint32_t *)TypeMask2, D->Type, sizeof(TypeMask2)) || memcheckl((uint32_t *)TypeMask0, D->Type, sizeof(TypeMask0)), 
				IsUsable = Touchable && (IsUsed || IsSubDescriptorMapping || Freeable);
			const uint64_t Precision = NSubdescriptors? (D->NumberOfPages * PAGE_SIZE) / NSubdescriptors: 0x00;
			for(uint64_t cc = 0; cc < NSubdescriptors; ++cc){
				const uint64_t L2 = (D->PhysicalStart + (Precision * cc)) / PAGE_SIZE, L3 = L2? (L2 / PagingTableLength): 0, L4 = L3? (L3 / PagingTableLength): 0x00, L5 = L4? (L4 / PagingTableLength): 0x00;
				IState->SubDescriptors[IState->CurrentSubDescriptorPool][CurrentSubDescriptor + cc] = (MemoryRangeSubDescriptor){
					.AllocationType = (IsUsed? PATUsedRegion: 0x00) | (IsNonPhysical? PATNonPhysicalDescriptor: 0x00) | (Touchable? 0x00: PATUntouchableRegion) | 
						(IsSubDescriptorMapping? PATSubDescriptorMapping: 0x00) | (Freeable? 0x00: (PATUnfreeableRegion | PATUntouchableRegion)), .Valid = IsUsed, 
					.PC = IsUsed? (PageCoordinate_t){.EnableL1 = false, .EnableL2 = false, .EnableL3 = true, .EnableL4 = true, .EnableL5 = IsLA57Enabled(), 
						.L5 = L5, .L4 = L4, .L3 = L3, .L2 = L2, .L1 = 0}: PageC_MAX, 
					.EndOfList = (((cc + 1) - NSubdescriptors) == 0? true: false)};
			}
			CurrentSubDescriptor += NSubdescriptors;
			Takeaway += (LastAddress > D->PhysicalStart? D->PhysicalStart - LastAddress: 0x00);
			LastAddress = D->PhysicalStart + (Pages * PAGE_SIZE);
		};
	}
	IState->Ready = true;
	return true;
}

#pragma region Memory Helpers

uint64_t TotalMemorySize(void){return (GetIState())->MemoryMaxPages * PAGE_SIZE;}
uint64_t TotalMemoryMax(void){return PageCoordinateToU64((GetIState())->IdentityPageTableMax);}
bool MemoryIsMapped(void *ptr){InternalAllocationState *IState = GetIState();	
	return (_GetSubDescriptorByVirtual(ptr, IState, NULL) == NULL? false: true);}
uint64_t TotalMappedMemory(void *ptr){
	InternalAllocationState *IState = GetIState();
	uint64_t out = 0;
	while(true){
		const MemoryRangeSubDescriptor *SD = (const MemoryRangeSubDescriptor *)_GetSubDescriptorByVirtual(ptr, IState, NULL);
		if(SD && SD->Valid){
			uint64_t Elapsed = _GetPageCoordinateElapsedBytes(SD->PC);
			if(!Elapsed){break;}
			out += Elapsed;
			ptr += Elapsed;
		}else{break;}
	}
	return out;
}

void SortSubDescriptors(MemoryRangeDescriptor *D){
	GatedExecution(Mtx, {
		InternalAllocationState *IState = GetIState();
		if(D->SubDescriptorIndex >= (IState->TotalSubDescriptors / IState->TotalSubDescriptorPools)){GatedReturn(Mtx, );}
		MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
		const uint64_t DescriptorIndex = (uint64_t)(D - IState->Descriptors), 
			BlockEnd = (DescriptorIndex + 1 < IState->TotalDescriptors)? 
				IState->Descriptors[DescriptorIndex + 1].SubDescriptorIndex: 
				(IState->TotalSubDescriptors / IState->TotalSubDescriptorPools);
		if(BlockEnd <= D->SubDescriptorIndex){GatedReturn(Mtx, );}
		const uint64_t MaxEntries = BlockEnd - D->SubDescriptorIndex;
		if(!MaxEntries){GatedReturn(Mtx, );}
		uint64_t N = 0;
		while((N < MaxEntries) && !SD[N].EndOfList){++N;}
		if(N == MaxEntries){GatedReturn(Mtx, );}else{++N;}
		//	Ascending selection sort by decoded physical address; unmapped entries (InvalidPointer64) end up last.
		for(uint64_t i = 0; (i + 1) < N; ++i){
			uint64_t Best = i, BestKey = _GetPageCoordinatePhysicalAddress(SD[i].PC);
			for(uint64_t j = i + 1; j < N; ++j){
				const uint64_t Key = _GetPageCoordinatePhysicalAddress(SD[j].PC);
				if(Key < BestKey){Best = j;		BestKey = Key;}}
			if(Best != i){MemoryRangeSubDescriptor Tmp = SD[i];	SD[i] = SD[Best];	SD[Best] = Tmp;}
		}
		for(uint64_t k = 0; k < N; ++k){SD[k].EndOfList = ((k + 1) == N);}
	});
}

//*	Returns Identity-Mapped Memory, so the Physical and Virtual Addresses are interchangeable.
//*	The Memory is Fragmented, so the caller must NEVER make assumptions about Memory
static uint32_t CompressOmission(SimpleMemoryRangeDescriptor_t *O, const uint32_t Length){
	if(Length < 2){return Length;}
	//	Insertion sort: the array is already sorted except for the newest entries, so this is near O(n).
	for(uint32_t i = 1; i < Length; ++i){
		const SimpleMemoryRangeDescriptor_t Key = O[i];
		uint32_t j = i;
		while(j > 0 && (uint64_t)O[j - 1].PhysicalBase > (uint64_t)Key.PhysicalBase){O[j] = O[j - 1];	--j;}
		O[j] = Key;
	}

	//	Merge in place. PhysicalLimit is exclusive, so Base == Limit means the ranges touch.
	uint32_t w = 0;
	for(uint32_t i = 1; i < Length; ++i){
		if(((uint64_t)O[i].PhysicalBase <= (uint64_t)O[w].PhysicalLimit) && (O[i].Type == O[w].Type)){
			if((uint64_t)O[i].PhysicalLimit > (uint64_t)O[w].PhysicalLimit){O[w].PhysicalLimit = O[i].PhysicalLimit;}
		}else{O[++w] = O[i];}
	}
	memset(O + (w + 1), 0, (Length - (w + 1)) * sizeof(SimpleMemoryRangeDescriptor_t));
	return w + 1;
}
SimpleMemoryRangeDescriptor_t *QueryFreeMemory(void *Physical, uint64_t Pages, uint64_t *Count, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskLength){
	volatile InternalAllocationState *IState = GetIState();
	static __linkersection(.bss) uint32_t Offset = 0, OmissionLength = 0;
	static __linkersection(.bss) SimpleMemoryRangeDescriptor_t bf[QueryFreeMemoryMaxRanges];
	static __linkersection(.bss) SimpleMemoryRangeDescriptor_t Omission[QueryFreeMemoryMaxRanges];
	if(Offset >= QueryFreeMemoryMaxRanges){Offset = 0;}
	SimpleMemoryRangeDescriptor_t *out = bf + Offset;
	uint64_t Ctr = 0, _Count = 0;
	if(!Count){Count = &_Count;}
	*Count = 0;	//	Was set AFTER the TypeMask0 early-return, so callers saw a stale Count.
	if(!memcmp(TypeMask0, TypeMask, TypeMaskLength)){_DebugPrintf("\nQueryFreeMemory: TypeMask selects the unusable class");	return InvalidPointer;}
	if(!IState->Ready){
	_DebugPrintf("\nD:0x%0z, I:0x%0z, SD:0x%0z, TD:%z, TSD:%z, CSDP:%z, TSDP:%z, DP:0b%2z, Max:%z", IState->Descriptors, IState->PhysicalDescriptorIndexes, IState->SubDescriptors, 
		IState->TotalDescriptors, IState->TotalSubDescriptors, IState->CurrentSubDescriptorPool, IState->TotalSubDescriptorPools, IState->IdentityPageTableMax, IState->MemoryMaxPages);
		_DebugPrintf("\t\tQueryFreeMemory: allocator is not Ready");	return NULL;}
	if(!Pages){_DebugPrintf("\nNo Requested Pages");	return out;}
	if(Physical != InvalidPointer){if((Pages + ((uint64_t)Physical / PAGE_SIZE)) > IState->MemoryMaxPages){_DebugPrintf("\nInvalid NoPages");	return NULL;}}
	//	Start is a BYTE address. (The old InvalidPointer branch read Omission[OmissionLength], one past the last entry.)
	const uint64_t Start = (Physical == InvalidPointer)? 0: __roundup((uint64_t)Physical, PAGE_SIZE);
	uint64_t FirstDescriptor = IState->PhysicalDescriptorIndexes[Start / PAGE_SIZE];	//	was indexed by Start (bytes) instead of pages
	if(FirstDescriptor == UINT16_MAX){FirstDescriptor = 0;}
	uint64_t Need = Pages;
	GatedExecution(Mtx, {
		//	Descriptors are in ascending physical order, so the result is too.
		for(uint64_t cc = FirstDescriptor; (cc < IState->TotalDescriptors) && Need; ++cc){
			if(Ctr >= (QueryFreeMemoryMaxRanges - Offset)){_DebugPrintf("\nQueryFreeMemory result buffer exhausted");	GatedReturn(Mtx, NULL);}
			const MemoryRangeDescriptor *D = IState->Descriptors + cc;
			if(!memcheckl((void *)TypeMask, D->EfiMemoryType, TypeMaskLength)){continue;}
			if(D->SubDescriptorIndex > (IState->TotalSubDescriptors / IState->TotalSubDescriptorPools)){_DebugPrintf("\tInv Desc");	continue;}
			SortSubDescriptors((MemoryRangeDescriptor *)D);
			const MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
			const uint64_t DescriptorEnd = D->Physical + (D->PageLimit * PAGE_SIZE);
			out[Ctr] = (SimpleMemoryRangeDescriptor_t){.PhysicalBase = (void *)__max(D->Physical, Start), 
				.PhysicalLimit = __min(__max(D->Physical, Start) + (Need * PAGE_SIZE), DescriptorEnd), .Type = D->EfiMemoryType};
			uint64_t cc_ = 0;
			while(Need){
				const uint64_t Base = (uint64_t)out[Ctr].PhysicalBase, Max = __min(Base + (Need * PAGE_SIZE), DescriptorEnd);
				uint64_t SubDescriptorLimit = InvalidPointer64, OmissionLimit = InvalidPointer64;
				out[Ctr].PhysicalLimit = Max;
				for(; true; ++cc_){
					if((uint64_t)(SD + cc_) >= (uint64_t)(IState->SubDescriptors[IState->CurrentSubDescriptorPool] + (IState->TotalSubDescriptors / IState->TotalSubDescriptorPools))){break;}
					if(((SD[cc_].AllocationType & AllocationMask) != 0) && SD[cc_].Valid){
						const uint64_t Phys = _GetPageCoordinatePhysicalAddress(SD[cc_].PC);
						if(Phys >= Max){break;}
						if(Phys >= Base){SubDescriptorLimit = Phys;}
						if(Phys >= Base){break;}
					}
					if(SD[cc_].EndOfList){break;}
				}
				for(uint64_t cc__ = 0; cc__ < OmissionLength; ++cc__){
					const uint64_t OB = (uint64_t)Omission[cc__].PhysicalBase, OL = Omission[cc__].PhysicalLimit, 
									B = (uint64_t)out[Ctr].PhysicalBase, L = __min(B + (Need * PAGE_SIZE), DescriptorEnd);
					if((B >= OB) && (B < OL)){out[Ctr].PhysicalBase = (void *)OL;}				//	Base is inside an omission: skip it
					else if((OB > B) && (OB < L)){OmissionLimit = __min(OmissionLimit, OB);}	//	omission ahead: stop before it
				}
				const uint64_t RecomputedLimit = __min((uint64_t)out[Ctr].PhysicalBase + (Need * PAGE_SIZE), DescriptorEnd);
				out[Ctr].PhysicalLimit = RecomputedLimit;
				if((SubDescriptorLimit >= (uint64_t)out[Ctr].PhysicalBase) && (SubDescriptorLimit < out[Ctr].PhysicalLimit)){out[Ctr].PhysicalLimit = SubDescriptorLimit;}
				if((OmissionLimit >= (uint64_t)out[Ctr].PhysicalBase) && (OmissionLimit < out[Ctr].PhysicalLimit)){out[Ctr].PhysicalLimit = OmissionLimit;}
				if((out[Ctr].PhysicalLimit > (uint64_t)out[Ctr].PhysicalBase)){
					const uint64_t _Pages = (out[Ctr].PhysicalLimit - (uint64_t)out[Ctr].PhysicalBase) / PAGE_SIZE;
					if(Need <= _Pages){Need = 0;}else{
						Need -= _Pages;
						if((Ctr + 1) >= (QueryFreeMemoryMaxRanges - Offset)){_DebugPrintf("\nQueryFreeMemory result buffer exhausted");	GatedReturn(Mtx, NULL);}
						out[Ctr + 1] = (SimpleMemoryRangeDescriptor_t){.PhysicalBase = (void *)out[Ctr].PhysicalLimit, 
							.PhysicalLimit = __min(out[Ctr].PhysicalLimit + (Need * PAGE_SIZE), DescriptorEnd), .Type = D->EfiMemoryType};
						Ctr++;
					}
				}else{break;}
			}
		}
		*Count = (Ctr + 1);
		if(Need){_DebugPrintf("\nFailed to Find enough Memory\t%z Pages Left\t(ledger: %z)", Need, (uint64_t)OmissionLength);	*Count = 0;	GatedReturn(Mtx, NULL);}
		if((OmissionLength + (*Count)) >= QueryFreeMemoryMaxRanges){
			//	Was `OmissionLength = 0`: forgot every live allocation, so the next call re-issued (and zeroed) memory in use.
			OmissionLength = CompressOmission(Omission, OmissionLength);
			if((OmissionLength + (*Count)) >= QueryFreeMemoryMaxRanges){_DebugPrintf("\nQueryFreeMemory: allocation ledger full");	*Count = 0;	GatedReturn(Mtx, NULL);}
		}
		for(uint64_t cc = 0; cc < (*Count); ++cc){
			out[cc].PhysicalLimit = __min(out[cc].PhysicalLimit, (uint64_t)out[cc].PhysicalBase + (Pages * PAGE_SIZE));
			if(memcheckl((void *)TypeMask1, out[cc].Type, TypeMaskLength)){memset(out[cc].PhysicalBase, 0, out[cc].PhysicalLimit - (uint64_t)out[cc].PhysicalBase);}
			// _DebugPrintf("\n\t[%z]{(%z)0x%0z-0x%0z}", cc, out[cc].Type, out[cc].PhysicalBase, out[cc].PhysicalLimit);
			Omission[OmissionLength] = out[cc];
			Omission[OmissionLength].Type = PATUsedRegion;
			OmissionLength++;
		}
		//	The return value was discarded, so the length only ever grew (and the list filled with zero gaps).
		OmissionLength = CompressOmission(Omission, OmissionLength);
		Offset += (*Count);
		if(Offset >= QueryFreeMemoryMaxRanges){Offset = 0;}
	});
	// OmissionLength++;
	return out;
}

MemoryRangeSubDescriptor *_AppendSingleAllocationTableEntry(uint64_t Physical, UATBitMask_e _BitMask, va_list ls){
	InternalAllocationState *IState = GetIState();
	static __linkersection(.bss) MemoryRangeDescriptor *_D = NULL;
	static __linkersection(.bss) uint64_t Ctr = 0;
	if(Physical != InvalidPointer64){
		GetDescriptor(D, Physical, IState){
			if((uint64_t)D != (uint64_t)_D){Ctr = 0;}	_D = D;
			if(D->SubDescriptorIndex > (IState->TotalSubDescriptors / IState->TotalSubDescriptorPools)){_DebugPrintf("\nInvalid Descriptor");	return NULL;}
			MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
			for(uint64_t N = Ctr; true; N++){
				GatedExecution(Mtx, {
					if((SD[N].AllocationType & AllocationMask) == 0){
						SD[N].AllocationType = __check(_BitMask, UATPageAllocationType)? va_arg(ls, PageAllocationType_e): 0x00;
						SD[N].PC = __check(_BitMask, UATPageCoordinate)? va_arg(ls, PageCoordinate_t): (PageCoordinate_t){0};
						SD[N].Valid = __check(_BitMask, UATValidBit)? va_arg(ls, uint32_t): 0x00;
						// _DebugPrintf("\n\t[%z:0x%0z]:{0x%0z\t%z\t0b%2z\t%z\t0x%0z}", N, SD + N, (uint64_t)SD[N].AllocationType, 
						// 	(uint64_t)SD[N].EndOfList, SD[N].PC, (uint64_t)SD[N].Valid, (uint64_t)SD[N].VirtualNeighbour);
						Ctr = N;
						GatedReturn(Mtx, SD + N);
					}
				});
				if(SD[N].EndOfList){break;}
			}
			_DebugPrintf("\nDescriptor Full");
		}else{_DebugPrintf("\nFailed to find associated Descriptor for Physical Region");	return false;}
	}else{
		//!	We need to frigging walk the Entire Descriptor Table
		//!		On everything slime out the Caller Function.
		for(uint64_t cc = 0; cc < IState->TotalDescriptors; ++cc){
			MemoryRangeDescriptor *D = IState->Descriptors + cc;
			MemoryRangeSubDescriptor *SD = IState->SubDescriptors[IState->CurrentSubDescriptorPool] + D->SubDescriptorIndex;
			for(uint8_t N = 0; true; ++N){
				GatedExecution(Mtx, {
					if((SD[N].AllocationType & AllocationMask) == 0){
						SD[N].AllocationType = __check(_BitMask, UATPageAllocationType)? va_arg(ls, PageAllocationType_e): 0x00;
						SD[N].PC = __check(_BitMask, UATPageCoordinate)? va_arg(ls, PageCoordinate_t): (PageCoordinate_t){0};
						SD[N].Valid = __check(_BitMask, UATValidBit)? va_arg(ls, uint32_t): 0x00;
						GatedReturn(Mtx, SD + N);
					}
				});
				if(SD[N].EndOfList){break;}
			}
			return NULL;
		}
	}
	//!	Not enough Memory
	//	We need to avoid going to PageTableAlloc, so we will use the Identity-Mapped Table.
	_DebugPrintf("\nReallocating SubDescriptor Tables");	
	//*	Allocate additional SubDescriptor pool; giving all 'sub'pools an extra %macro% SubdescriptorRoundup, number of entries.
	const uint64_t PreviousTotalDescriptors = IState->TotalSubDescriptors;
	uint64_t TotalBytes = ((IState->TotalSubDescriptors + (IState->TotalSubDescriptorPools * IState->TotalDescriptors * SubDescriptorRoundup)) * 
		sizeof(MemoryRangeSubDescriptor)) + (IState->TotalSubDescriptorPools * sizeof(uint64_t)), 
			TotalPages = __roundup(TotalBytes, PAGE_SIZE) / PAGE_SIZE, BfrCount = 0;
	GatedExecution(Mtx, {
		SimpleMemoryRangeDescriptor_t *Bfr = QueryFreeMemory(InvalidPointer, TotalPages, &BfrCount, TypeMask1, sizeof(TypeMask1));
		IState->TotalSubDescriptors += (IState->TotalSubDescriptorPools * IState->TotalDescriptors * SubDescriptorRoundup);
		//	I genuinely need to make this assumption about Memory, wallahi
		for(uint64_t cc = 0; (cc < 64) && (BfrCount > 1) && Bfr; ++cc){
			_DebugPrintf("\nRequerying Memory");	Bfr = QueryFreeMemory(InvalidPointer, TotalPages, &BfrCount, TypeMask1, sizeof(TypeMask1));}
		if(!BfrCount || !Bfr || (BfrCount > 1)){_DebugPrintf("\nFailed to Find Free Memory\t%z", BfrCount);	__chalt(true);}
		//	Since we're in Identity Mapped Mode we can js set whatever we frigging want.
		void *Base = (void *)Bfr->PhysicalBase;
		for(uint64_t cc = 0; cc < IState->TotalDescriptors; ++cc){
			MemoryRangeDescriptor *D = IState->Descriptors + cc;
			const uint64_t N = (cc + 1) < IState->TotalDescriptors? D[1].SubDescriptorIndex - D->SubDescriptorIndex: 
				(PreviousTotalDescriptors / IState->TotalSubDescriptorPools) - D->SubDescriptorIndex;
			for(uint64_t cc_ = 0; cc_ < IState->TotalSubDescriptorPools; ++cc_){
				((uint64_t *)Base)[cc_] = (uint64_t)Base + (IState->TotalSubDescriptorPools * sizeof(uint64_t)) + 
					((IState->TotalSubDescriptors / IState->TotalSubDescriptorPools) * sizeof(MemoryRangeSubDescriptor) * cc_);
				MemoryRangeSubDescriptor *SD = (MemoryRangeSubDescriptor *)(((uint64_t *)Base)[cc_]) + D->SubDescriptorIndex + (cc * SubDescriptorRoundup);
				memcpy((void *)SD, (const void *)(IState->SubDescriptors[cc_] + D->SubDescriptorIndex), N * sizeof(MemoryRangeSubDescriptor));
				do{SD++;}while(!SD->EndOfList);
				// SD->EndOfList = false;
				// SD[SubDescriptorRoundup].EndOfList = true;
				for(uint64_t cc__ = 0; cc__ < (SubDescriptorRoundup + 1); ++cc__){SD[cc__].EndOfList = ((cc__ + 1) - SubDescriptorRoundup) == 0;}
			}
			D->SubDescriptorIndex += (SubDescriptorRoundup * cc);
		}
		//	We need to alloc and update the SD Mappings for Individual SDs. Since D.SDIndex are sorted and Contiguous, it makes it easier.
		IState->SubDescriptors = Base;
		_DebugPrintf("\nD:0x%0z, I:0x%0z, SD:0x%0z, TD:%z, TSD:%z, CSDP:%z, TSDP:%z, DP:0b%2z, Max:%z", IState->Descriptors, IState->PhysicalDescriptorIndexes, IState->SubDescriptors, 
			IState->TotalDescriptors, IState->TotalSubDescriptors, IState->CurrentSubDescriptorPool, IState->TotalSubDescriptorPools, IState->IdentityPageTableMax, IState->MemoryMaxPages);
		while(TotalBytes){
			PageCoordinate_t PC = U64ToPageCoordinate((uint64_t)Base);
			uint64_t Elapsed = _GetPageCoordinateElapsedBytes(PC);
			if(!Elapsed || Elapsed == InvalidPointer64){break;}
			AppendSingleAllocationTableEntry((uint64_t)Base, UATPageAllocationType | UATPageCoordinate | UATValidBit, false, PATUsedRegion | PATSubDescriptorMapping, PC, (uint32_t)true,  UINT32_MAX);
			if(TotalBytes > Elapsed){TotalBytes -= Elapsed;}else{TotalBytes = 0;}	Base += Elapsed;
		}
	});
	_DebugPrintf("\nReallocated SD Table");
	return _AppendSingleAllocationTableEntry(Physical, _BitMask, ls);
}
MemoryRangeSubDescriptor *AppendSingleAllocationTableEntry(uint64_t Physical, UATBitMask_e _BitMask, ...){
	va_list ls;	va_start(ls, _BitMask);
	MemoryRangeSubDescriptor *out = _AppendSingleAllocationTableEntry(Physical, _BitMask, ls);
	va_end(ls);
	return out;
}

uint64_t _UpdateAllocationTableByPhysical(uint64_t Physical, UATBitMask_e _BitMask, va_list ls){
	if(Physical == InvalidPointer64){return 0;}
	InternalAllocationState *IState = GetIState();
	uint64_t Offset = 0x00;
	GatedExecution(Mtx, {
		MemoryRangeSubDescriptor *SD = _GetSubDescriptorByPhysical((void *)Physical, IState, &Offset);
		if(!SD){va_list _ls;	va_copy(_ls, ls);	
			/*Pop the boolean if it is Enabled*/
			if(__check(_BitMask, UATPageAllocationType)){va_arg(_ls, uint32_t);}
			if(!(SD = _AppendSingleAllocationTableEntry(Physical, _BitMask, _ls))){
				_DebugPrintf("\nCould not Append Allocation");	va_end(_ls);	GatedReturn(Mtx, 0);}
			va_end(_ls);
		}
		if(SD){
			if(__check(_BitMask, UATPageAllocationType)){
				SD->AllocationType = va_arg(ls, uint32_t)? 
					(SD->AllocationType & va_arg(ls, PageAllocationType_e)): 
					(SD->AllocationType | va_arg(ls, PageAllocationType_e));}
			if(__check(_BitMask, UATPageCoordinate)){SD->PC = va_arg(ls, PageCoordinate_t);}
			if(__check(_BitMask, UATValidBit)){SD->Valid = va_arg(ls, uint32_t);}
			uint64_t El = _GetPageCoordinateElapsedBytes(SD->PC);
			GatedReturn(Mtx, El? El: (uint64_t)true);
		}
	});
	_DebugPrintf("\tCould not Update SD");
	return 0;
}
#define UpdateAllocationTableByVirtual(Virtual, ...)	UpdateAllocationTableByPhysical((uint64_t)MapPhysical((void *)(Virtual)), __VA_ARGS__)
uint64_t UpdateAllocationTableByPhysical(uint64_t Physical, UATBitMask_e _BitMask, ...){
	va_list ls;	va_start(ls, _BitMask);
	uint64_t out = _UpdateAllocationTableByPhysical(Physical, _BitMask, ls);
	va_end(ls);
	return out;
}

#pragma region Allocation/Freeing
//*	Allocates Memory, without updating the SubDescriptor Table.
void *AllocNoUpdate(void *Base, uint64_t Pages, PageAllocationFlags_e Flags, uint8_t ProtectionKey, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
	uint64_t Count = 0;
	// _DebugPrintf("\nAlloc-NU: %z", Pages);
	//	Contiguous requests query inside the loop below; an extra query here handed out (and leaked) a second block.
	SimpleMemoryRangeDescriptor_t *Bfr = __check(Flags, ContiguousPhysicalPages)? NULL: QueryFreeMemory(Base, Pages, &Count, TypeMask, TypeMaskBufferSize);
	if(__check(Flags, ContiguousPhysicalPages)){bool _noncontiguous = true;	do{
		Bfr = QueryFreeMemory(Base, Pages, &Count, TypeMask, TypeMaskBufferSize);
		if(!Bfr || !Count){break;}	uint64_t curr = (uint64_t)Bfr[0].PhysicalBase;
		_noncontiguous = false;
		for(uint64_t cc = 0; cc < Count; ++cc){if(curr != (uint64_t)Bfr[cc].PhysicalBase){_noncontiguous = true;	break;}curr = Bfr[cc].PhysicalLimit;}
	}while(_noncontiguous);}
	if(!Bfr || !Count){_DebugPrintf("\nFailed to discover Free Memory");	__chalt(true);}
	BufferPageTableAlloc(Count, Bfr, PC);
	const PageCoordinate_t _PC = PC;
	uint64_t Bytes = Pages * PAGE_SIZE;
	while(Bytes){
		QuickPageWalk(PC, Page){
			uint64_t Offset = 0;
			for(uint64_t cc = 0; cc < Count; ++cc){
				uint64_t Bytes = Bfr[cc].PhysicalLimit - (uint64_t)Bfr[cc].PhysicalBase;
				bool Selected = false;
				Offset = (uint64_t)Bfr[cc].PhysicalBase;
				switch(PageLvl){
					case 3:	{
						if(Bytes >= (PAGE_SIZE3 - (8*PAGE_SIZE2))){
							Offset = (uint64_t)Bfr[cc].PhysicalBase;
							if(((uint64_t)Bfr[cc].PhysicalBase + PAGE_SIZE3) >= Bfr[cc].PhysicalLimit){Bfr = Bfr + 1;	Count--;}else{Bfr[cc].PhysicalBase += PAGE_SIZE3;}
							Selected = true;
						}
						break;
					} case 2: {
						if(Bytes >= (PAGE_SIZE2 - (8*PAGE_SIZE))){
							if(((uint64_t)Bfr[cc].PhysicalBase + PAGE_SIZE2) >= Bfr[cc].PhysicalLimit){
								Offset = (uint64_t)Bfr[cc].PhysicalBase;	Bfr = Bfr + 1;	Count--;}else{Bfr[cc].PhysicalBase += PAGE_SIZE2;}
							Selected = true;
						}
						break;
					} case 1: {
						if(((uint64_t)Bfr[cc].PhysicalBase + PAGE_SIZE) >= Bfr[cc].PhysicalLimit){
							Offset = (uint64_t)Bfr[cc].PhysicalBase;	Bfr = Bfr + 1;	Count--;}else{Bfr[cc].PhysicalBase += PAGE_SIZE;}
						Selected = true;
						break;
					} default: {_DebugPrintf("\n[AllocNoUpdate]Invalid Page");	__chalt(true);}
				}
				if(Selected == true){break;}
			}
			switch(PageLvl){
				case 3: {
					PDPTEntry1GB *L3 = Page;
					if(L3->PageSize){
						*L3 = (PDPTEntry1GB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), 
							.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), 
							.PageInMemory = true, .PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), 
							.PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), .PageSize = true, .PhysicalAddress = 0x00, 
							.Present = true, .ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable), .UserMode = __check(Flags, UserMode)};
						SetPagePhysicalAddress(*L3, (uint64_t)Offset >> PAGE_SHIFT3);
					}//	PrintPage(PC);
					if(Bytes > PAGE_SIZE3){Bytes -= PAGE_SIZE3;}else{Bytes = 0;}	Offset += PAGE_SIZE3;
					InvalidatePage((void *)PageCoordinateToU64(PC));
					AddPageCoordinate(&PC, PAGE_SIZE3);
					break;
				} case 2: {
					PageDirectoryEntry2MB *L2 = Page;
					if(L2->PageSize){
						*L2 = (PageDirectoryEntry2MB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), .UserMode = __check(Flags, UserMode), 
							.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), .PageInMemory = true, 
							.PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), .PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), 
							.PageSize = true, .PhysicalAddress = 0x00, .Present = true, .ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable)};
						SetPagePhysicalAddress(*L2, (uint64_t)Offset >> PAGE_SHIFT2);
					}//	PrintPage(PC);
					if(Bytes > PAGE_SIZE2){Bytes -= PAGE_SIZE2;}else{Bytes = 0;}	Offset += PAGE_SIZE2;
					InvalidatePage((void *)PageCoordinateToU64(PC));
					AddPageCoordinate(&PC, PAGE_SIZE2);
					break;
				} case 1: {
					PageTableEntry4KB *L1 = Page;
					*L1 = (PageTableEntry4KB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), 
						.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), 
						.PageInMemory = true, .PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), .Present = true, 
						.PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), .PhysicalAddress = 0x00, 
						.ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable), .UserMode = __check(Flags, UserMode)};
					SetPagePhysicalAddress(*L1, (uint64_t)Offset >> PAGE_SHIFT);
					//	PrintPage(PC);
					if(Bytes > PAGE_SIZE){Bytes -= PAGE_SIZE;}else{Bytes = 0;}	Offset += PAGE_SIZE;
					InvalidatePage((void *)PageCoordinateToU64(PC));
					AddPageCoordinate(&PC, PAGE_SIZE);
					break;
				} 
			}
		}else{_DebugPrintf("\nFailed to get Page"); break;}
	}
	VirtualAddress VA = InitVirtualAddress(_PC);
	return (void *)VirtualAddressToU64(VA);
}

void *AllocNonMapped(void *Base, uint64_t Pages, PageAllocationFlags_e Flags, uint8_t ProtectionKey){
	const uint64_t Total = Pages * PAGE_SIZE;
	_DebugPrintf("\nNM Alloc: %z Pages", Pages);
	QuickPageTableAlloc(Total, PC);
	const PageCoordinate_t _PC = PC;
	uint64_t Bytes = Pages * PAGE_SIZE, Offset = (uint64_t)Base;
	GatedExecution(Mtx, {
		while(Bytes){
			QuickPageWalk(PC, Page){
				switch(PageLvl){
					case 3: {
						PDPTEntry1GB *L3 = Page;
						if(L3->PageSize){
							*L3 = (PDPTEntry1GB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), 
								.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), 
								.PageInMemory = true, .PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), 
								.PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), .PageSize = true, .PhysicalAddress = 0x00, 
								.Present = true, .ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable), .UserMode = __check(Flags, UserMode)};
							SetPagePhysicalAddress(*L3, (uint64_t)Offset >> PAGE_SHIFT3);
						}
						if(Bytes > PAGE_SIZE3){Bytes -= PAGE_SIZE3;}else{Bytes = 0;}	Offset += PAGE_SIZE3;
						InvalidatePage((void *)PageCoordinateToU64(PC));
						AddPageCoordinate(&PC, PAGE_SIZE3);
						break;
					} case 2: {
						PageDirectoryEntry2MB *L2 = Page;
						if(L2->PageSize){
							*L2 = (PageDirectoryEntry2MB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), .UserMode = __check(Flags, UserMode), 
								.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), .PageInMemory = true, 
								.PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), .PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), 
								.PageSize = true, .PhysicalAddress = 0x00, .Present = true, .ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable)};
							SetPagePhysicalAddress(*L2, (uint64_t)Offset >> PAGE_SHIFT2);
						}
						if(Bytes > PAGE_SIZE2){Bytes -= PAGE_SIZE2;}else{Bytes = 0;}	Offset += PAGE_SIZE2;
						InvalidatePage((void *)PageCoordinateToU64(PC));
						AddPageCoordinate(&PC, PAGE_SIZE2);
						break;
					} case 1: {
						PageTableEntry4KB *L1 = Page;
						*L1 = (PageTableEntry4KB){.Accessed = false, .Dirty = false, .ExecuteDisable = !__check(Flags, ExecuteEnable), 
							.Global = __check(Flags, GlobalEnable), .PageAttributeTable = __check(Flags, PageAttributeTableEnable), 
							.PageInMemory = true, .PageLevelCacheDisable = !__check(Flags, PageLevelCacheEnable), .Present = true, 
							.PageLevelWriteThrough = __check(Flags, PageLevelWriteThroughEnable), .PhysicalAddress = 0x00, 
							.ProtectionKey = ProtectionKey, .ReadWrite = __check(Flags, ReadWritable), .UserMode = __check(Flags, UserMode)};
						SetPagePhysicalAddress(*L1, (uint64_t)Offset >> PAGE_SHIFT);
						if(Bytes > PAGE_SIZE){Bytes -= PAGE_SIZE;}else{Bytes = 0;}	Offset += PAGE_SIZE;
						InvalidatePage((void *)PageCoordinateToU64(PC));
						AddPageCoordinate(&PC, PAGE_SIZE);
						break;
					} 
				}
			}else{_DebugPrintf("\nFailed to get Page"); break;}
		}
	});
	uint64_t Tmp = PageCoordinateToU64(_PC);
	return (void *)Tmp;
}

void *AllocatePages(void *Base, uint64_t NBytes, PageAllocationFlags_e Flags, uint8_t ProtectionKey, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
	InternalAllocationState *IState = GetIState();
	const uint64_t Total = __roundup(NBytes, PAGE_SIZE);
	// _DebugPrintf("\nAllocating %z Bytes", Total);
	if(!Total){return InvalidPointer;}
	void *Out = AllocNoUpdate(Base, Total / PAGE_SIZE, Flags, ProtectionKey, TypeMask, TypeMaskBufferSize);
	if(Out == InvalidPointer){_DebugPrintf("\nAllocNoUpdate failed to Allocate Memory");	return InvalidPointer;}

	//	Link each SubDescriptor to the one covering the next part of THIS allocation (UINT32_MAX for the last).
	const uint64_t End = (uint64_t)Out + Total;
	GatedExecution(Mtx, {
		for(uint64_t V = (uint64_t)Out; V < End; ){
			PageCoordinate_t PC = U64ToPageCoordinate(V);
			uint64_t Elapsed = _GetPageCoordinateElapsedBytes(PC);
			if(!Elapsed || (Elapsed == InvalidPointer64) || (Elapsed == true)){break;}
			
			if((V + Elapsed) < End){UpdateAllocationTableByVirtual(V + Elapsed, UATPageAllocationType | UATPageCoordinate | UATValidBit, 
				false, PATUsedRegion, U64ToPageCoordinate(V+Elapsed), (uint32_t)true, UINT32_MAX);}
			MemoryRangeSubDescriptor *Next = (V + Elapsed) < End? _GetSubDescriptorByVirtual((void *)V + Elapsed, IState, NULL): NULL;
	
			UpdateAllocationTableByVirtual(V, UATPageAllocationType | UATPageCoordinate | UATValidBit, false, 
				PATUsedRegion | (((TypeMaskBufferSize == sizeof(TypeMask3)? !memcmp(TypeMask3, TypeMask, sizeof(TypeMask3)): false) || 
					(TypeMaskBufferSize == sizeof(TypeMask4)? !memcmp(TypeMask4, TypeMask, sizeof(TypeMask4)): false))? PATNonPhysicalDescriptor: false), PC, (uint32_t)true, 
				Next? (uint32_t)(((uint64_t)Next - (uint64_t)(IState->SubDescriptors[IState->CurrentSubDescriptorPool])) / sizeof(MemoryRangeSubDescriptor)): UINT32_MAX);
			V += Elapsed;
		}
	});
	// _DebugPrintf("\t0x%0z(0x%0z):0b%2z", Out, MapPhysical(Out), Flags);
	memset(Out, 0, Total);
	return Out;
}

void FreePages(void *Virtual){
	InternalAllocationState *IState = GetIState();
	uint64_t Total = TotalMappedMemory(Virtual);
	// _DebugPrintf("\nFreeing 0x%0z-0x%0z", Virtual, Virtual + Total);
	if(_GetSubDescriptorByVirtual(Virtual, IState, NULL)){
		GatedExecution(Mtx, {
			UpdatePageTable(Virtual, Total, PresentBitUsetBit, 0);
			while(Total){
				uint64_t Tmp = UpdateAllocationTableByVirtual(Virtual, UATPageAllocationType, true, ~PATUsedRegion);
				if(!Tmp){break;}
				if(Tmp > Total){Total = 0;}else{Total -= Tmp;}
			}
		});
	}
}

void FreePhysicalPages(void *Physical){
	InternalAllocationState *IState = GetIState();
	uint64_t Total = TotalMappedMemory(MapVirtual(Physical));
	// _DebugPrintf("\nFreeing 0x%0z-0x%0z", Physical, Physical + Total);
	if(_GetSubDescriptorByPhysical(Physical, IState, NULL)){
		GatedExecution(Mtx, {
			UpdatePageTable(MapVirtual(Physical), Total, PresentBitUsetBit, 0);
			while(Total){
				uint64_t Tmp = UpdateAllocationTableByPhysical((uint64_t)Physical, UATPageAllocationType, true, ~PATUsedRegion);
				if(!Tmp){break;}
				if(Tmp > Total){Total = 0;}else{Total -= Tmp;}
			}
		});
	}
}