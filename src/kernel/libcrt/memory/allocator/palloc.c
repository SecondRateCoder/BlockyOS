#include "malloc.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"
#include "kernel/libcrt/memory/memory.h"

void *ReallocatePages(void *Phys, void *Base, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint64_t size, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    void *New = AllocatePages(Phys, size, Flags, ProtectionKey, TypeMask, TypeMaskBufferSize);
    if(New == InvalidPointer){return InvalidPointer;}
    const uint64_t CopySize = __min(TotalMappedMemory(Base), __roundup(size, PAGE_SIZE));
    if(CopySize){memcpy(New, Base, CopySize);}
    FreePages(Base);
    return New;
}

void __noinline FreeAlignedPages(void *Page){
    if(!Page || Page == InvalidPointer){return;}
    void *Raw = (void *)(*(((uint64_t *)Page) - 1));
    if(Raw && Raw != InvalidPointer){FreePages(Raw);}
}

void *AllocateAlignedPages(void *Phys, uint64_t size, PageAllocationFlags_e Flags, uint8_t ProtectionKey, uint8_t Align, const EFI_MEMORY_TYPE *TypeMask, const uint64_t TypeMaskBufferSize){
    /* Reject non-power-of-two alignments (allow 0 as default 8-byte alignment) */
    if(Align && (Align & (Align - 1)) != 0){return InvalidPointer;}
    const uint64_t _Align = __max(Align, sizeof(uint64_t));

    /* Allocate enough room for the requested size + up to _Align bytes for header & alignment padding */
    void *Out = AllocatePages(Phys, size + _Align, Flags, ProtectionKey, TypeMask, TypeMaskBufferSize);
    if(!Out || Out == InvalidPointer){return Out;}

    /* Advance past the 8-byte back-pointer slot, then round up to _Align */
    const uint64_t Aligned = __roundupt((uint64_t)Out + sizeof(uint64_t), _Align);
    uint64_t *Header = ((uint64_t *)Aligned) - 1;
    *Header = (uint64_t)Out;
    return (void *)Aligned;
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