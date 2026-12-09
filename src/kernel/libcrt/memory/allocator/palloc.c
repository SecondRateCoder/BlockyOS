#include "malloc.h"
#include "kernel/libcrt/memory/memory.h"

void *ReallocatePages(void *Phys, void *Base, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint64_t size, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    void *New = AllocatePages(Phys, size, Flags, ProtectionKey, TypeMask, TypeMaskBufferSize);
    if(New == InvalidPointer){return InvalidPointer;}
    const uint64_t CopySize = __min(TotalMappedMemory(Base), __roundup(size, PAGE_SIZE));
    if(CopySize){memcpy(New, Base, CopySize);}
    InvalidatePages(Base, size);
    FreePages(Base);
    return New;
}

void __noinline FreeAlignedPages(void *Page){FreePages((void *)*(((uint64_t *)Page) - 1));}
void *AllocateAlignedPages(void *Phys, uint64_t size, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    void *Out = AllocatePages(Phys, size + sizeof(uint64_t) + Align, Flags, ProtectionKey, TypeMask, TypeMaskBufferSize);
	void *Tmp = (void *)__roundupt((uint64_t)Out, Align);
	*((uint64_t *)Tmp) = (uint64_t)Out;
	return Tmp + sizeof(uint64_t);
	
}
void *ReallocateAlignedPages(void *Phys, void *Base, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint64_t size, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    void *Ptr = ReallocatePages(Phys, Base, Flags, ProtectionKey, __roundupt(size + sizeof(uint64_t), Align), TypeMask, TypeMaskBufferSize);
	*((uint64_t *)__roundup((uint64_t)Ptr, Align)) = (uint64_t)Ptr;
	return (uint64_t *)__roundup((uint64_t)Ptr, Align) + 1;
}

void *SafeAllocatePages(void *Physical, uint32_t Bytes, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    void *Virtual = NULL;
    if((Virtual = MapPTVirtual(Physical)) != InvalidPointer){return Virtual;}
    return AllocateAlignedPages(Physical, Bytes, Flags, ProtectionKey, Align, TypeMask, TypeMaskBufferSize);
}