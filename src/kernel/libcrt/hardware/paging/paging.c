#include "paging.h"
#include "kernel/libcrt/hardware/IDT/IDT.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

void *WalkPageTreeByPhysical(void *Physical, uint32_t *Level){
	void *Virtual = MapVirtual(Physical);
	if(Virtual){return WalkPageTreeByVirtual(Virtual, Level);}
	return NULL;
}

void *WalkPageTreeByVirtual(void *Virtual, uint32_t *Level){
	VirtualAddress VA = *(VirtualAddress *)&Virtual;
	(*Level) = IsLA57Enabled()? 5: 4;
	PageCoordinate_t Temp = InitPageCoordinate(VA);
	Temp.EnableL5 = (*Level == 5);
	return WalkPageTree(Level, Temp);
}

void InvalidatePages(void *Virtual, uint64_t Bytes){
	GatedExecution(Mtx, {
		Bytes = __roundup(Bytes, PAGE_SIZE) / PAGE_SIZE;
		for(uint32_t cc = 0; cc < Bytes; cc++){InvalidatePage(Virtual + (cc * PAGE_SIZE));}
	});
	return;
}
void InvalidatePage(void *Virtual){
	GatedExecution(Mtx, {__asm__ __volatile__ ("invlpg %0" : : "m" (*(char *)Virtual) : "memory");});
	return;
}

void *WalkPageTree(uint32_t *Level, PageCoordinate_t Coordinate){
	bool L5Support = false;
	void *Root = GetPageTable(&L5Support, _StoredPageTableMode, NULL);
	if(!Root){return NULL;}
	return WalkEmulatedPageTree(Coordinate, Root, Level);
}

void *MapPTVirtual(void *Physical){
	bool L5 = false;
	const uint64_t Max = TotalMemorySize();
	PageCoordinate_t _PC = U64ToPageCoordinate(Max);
	void *PT = GetPageTable(&L5, _StoredPageTableMode, NULL);
	while(true){
		uint32_t lv = L5? 5: 4;
		void *page = WalkEmulatedPageTree(_PC, PT, &lv);
		if(!page){return InvalidPointer;}else{
			uint64_t phys = 0, pagsize = 0, bshift = 0;
			switch(lv){
				case 3:	{bshift = PAGE_SHIFT3;	pagsize = PAGE_SIZE3;	
					phys = ((PDPTEntry1GB *)page)->Present && ((PDPTEntry1GB *)page)->PageSize? ((PDPTEntry1GB *)page)->PhysicalAddress: InvalidPointer64;	break;}
				case 2:	{bshift = PAGE_SHIFT2;	pagsize = PAGE_SIZE2;	
					phys = ((PageDirectoryEntry2MB *)page)->Present && ((PageDirectoryEntry2MB *)page)->PageSize? ((PageDirectoryEntry2MB *)page)->PhysicalAddress: InvalidPointer64;	break;}
				case 1:	{bshift = PAGE_SHIFT;	pagsize = PAGE_SIZE;	
					phys = ((PageTableEntry4KB *)page)->Present? ((PageTableEntry4KB *)page)->PhysicalAddress: UINT64_MAX;	break;}
				default:{return InvalidPointer;}
			}
			if(phys != InvalidPointer64){if((phys << bshift) == ((uint64_t)Physical & BitMaskH(bshift))){return (void *)PageCoordinateToU64(_PC) + ((uint64_t)phys & BitMask(bshift));}}
			AddPageCoordinate(&_PC, pagsize);
		}
	}
}