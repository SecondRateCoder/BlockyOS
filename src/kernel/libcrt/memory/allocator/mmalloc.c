#include "malloc.h"
#include "kernel/libcrt/hardware/RNG/RNG.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

static allocstate_t *getastate(){
	static __linkersection(.bss) allocstate_t out = {0};
    return &out;
}

/*
* @remarks Typed 64-bit round up. Used instead of __roundup/__roundupt wherever the argument is an expression,
*			those macros are sensitive to unparenthesised arguments and to the width of their operands.
*/
static inline uint64_t alignup(uint64_t v, uint64_t a){return ((v + (a - 1)) / a) * a;}

/*
* @remarks This Function modifies the Pool ptr, losing the ptr will severly damage the Integrity of the Allocator
*/
bool allocatepool(uint64_t nblocks, const EFI_MEMORY_TYPE *TypeMask, uint64_t TypeMaskBufferSize){
	_DebugPrintf("\nPoolAlloc");
	allocstate_t *astate = getastate();
	// nblocks = __roundupt(nblocks << 1, allocALIGN);
	GatedExecution(Mtx, {
		// Grow the Pool Array only when the new entry no longer fits in the Pages already backing it.
		uint64_t need = sizeof(mempool_t) * (astate->npools + 1);
		uint64_t have = astate->pools? alignup(sizeof(mempool_t) * astate->npools, PAGE_SIZE): 0;
		if(!astate->pools || need > have){
			// Use a temporary: a failed (Re)Allocation must not clobber the live Pool Array pointer.
			void *newpools = astate->pools?
				ReallocatePages(InvalidPointer, (void *)astate->pools, (ReadWritable | SupervisorMode | PageLevelCacheEnable), 0x0,
					need, TypeMask, TypeMaskBufferSize):
				AllocatePages(InvalidPointer, need,
					(ReadWritable | SupervisorMode | PageLevelCacheEnable), 0x0, TypeMask, TypeMaskBufferSize);
			if(newpools == InvalidPointer){GatedReturn(Mtx, false);}
			// Only a brand new array is cleared, clearing a grown one would wipe the existing Pools.
			if(!astate->pools){memset(newpools, 0, need);}
			astate->pools = (mempool_t *)newpools;
		}
		void *PoolBase = AllocateAlignedPages(InvalidPointer, nblocks * BLOCKSIZE,
			(ReadWritable | SupervisorMode | PageLevelCacheEnable), 0x0, allocALIGN, TypeMask, TypeMaskBufferSize);
		if(PoolBase == InvalidPointer){GatedReturn(Mtx, false);}
		memset(PoolBase, 0, nblocks * BLOCKSIZE);
		astate->pools[astate->npools] = (mempool_t){.base = PoolBase, .nblocks = nblocks, .nDescriptors = 0};
		astate->npools++;
	});
	return true;
}

/*
* @remarks This Function Updates the Allocator State, whilst i'd like to lock it. 
*			I cant really do that as it needs to initialise the state.
*/
static void initastate(uint64_t nblocks, uint32_t npools){
	allocstate_t *astate = getastate();
	GatedExecution(Mtx, {
		if(!(astate->pools)){
			*astate = (allocstate_t){.pools = NULL, .npools = 0, .totalNAllocations = 0};
			// No early return here, it would skip the unlock. Just stop at the first failure.
			while(npools-- && allocatepool(nblocks, TypeMask1, sizeof(TypeMask1))){}
		}
	});
}

/*
* @remarks This Function only Read the Memory Pool, No need to lock.
*/
memdesc_t *querydescu(mempool_t *__restrict mp, uint64_t nbytes){
	memdesc_t *md = getdescarrn(mp);
	//		md points to the end of the memdesc_t array, walk from the start of the array backwards.
	//		whilst we could alternatively walk forward, i will keep the standard for consistency.
	for(uint64_t cc = (mp->nDescriptors? mp->nDescriptors - 1: InvalidPointer64); cc != InvalidPointer64; --cc){
		if(!__check(md[cc].flags, memdesc_e__used) && (md[cc].nbytes == nbytes)){
			return (md + cc);
		}
	}
	return NULL;
}

/*
* @remarks Returns the Descriptor whose memory ends the highest in the Pool (NULL if the Pool has none).
*			Memory is handed out from the bottom of the Pool, so this is where the next Descriptor goes.
*/
static memdesc_t *pooltip(mempool_t *mp){
	memdesc_t *md = getdescarrn(mp), *tip = NULL;
	for(uint64_t cc = (mp->nDescriptors? mp->nDescriptors - 1: InvalidPointer64); cc != InvalidPointer64; --cc){
		if(!tip || (((uint64_t)md[cc].ptr + md[cc].nbytes) > ((uint64_t)tip->ptr + tip->nbytes))){tip = md + cc;}}
	return tip;
}

/*
* @remarks Returns the Address where the Pool's data currently ends.
*/
static uint64_t pooldataend(mempool_t *mp){
	memdesc_t *tip = pooltip(mp);
	return (tip? ((uint64_t)tip->ptr + tip->nbytes): (uint64_t)mp->base);
}

/*
* @remarks Returns the number of bytes from ptr to the end of the Descriptor containing it, 0 if there isn't one.
*			With usedonly, a Descriptor that is free doesn't count. This Function locks.
*/
static uint64_t allocbytesfrom(const void *ptr, bool usedonly){
	allocstate_t *astate = getastate();
	GatedExecution(Mtx, {
		for(uint32_t cc = 0; cc < astate->npools; ++cc){
			memdesc_t *md = getdescarrn(astate->pools + cc);
			for(uint64_t cc_ = (astate->pools[cc].nDescriptors? astate->pools[cc].nDescriptors - 1: InvalidPointer64); cc_ != InvalidPointer64; --cc_){
				if(
					((uint64_t)ptr >= (uint64_t)md[cc_].ptr) && ((uint64_t)ptr < ((uint64_t)md[cc_].ptr + md[cc_].nbytes)) &&
					(!usedonly || __check(md[cc_].flags, memdesc_e__used))
				){GatedReturn(Mtx, ((uint64_t)md[cc_].ptr + md[cc_].nbytes) - (uint64_t)ptr);}
			}
		}
	});
	return 0;
}

/*
* @remarks This Function Modifies the Memory Pool, Lock it.
*			Any memdesc_t pointer taken before calling this is invalid afterwards, Descriptors can be moved.
*/
void fixmdarray(mempool_t *mp, uint64_t *ndescs){
	if(!mp || !ndescs || !(*ndescs)){return;}
	memdesc_t *md = getdescarrn(mp);
	// Pass 1: Remove 0-byte entries. The array grows downwards, so close the hole by shifting the entries below it up by one.
	for(uint64_t cc = *ndescs - 1; cc != InvalidPointer64; --cc){
		if(md[cc].nbytes == 0){
			if(cc){memmove_s((void *)(md + 1), sizeof(memdesc_t) * (*ndescs - 1), (const void *)md, sizeof(memdesc_t) * cc);}
			md++;
			(*ndescs)--;
		}
	}
	if(!(*ndescs)){return;}
	// Pass 2: Fix Next ptrs, Simply find the Closest Entry that comes after the current one.
	// This is done after the compaction so no Next ptr can point at a Descriptor that has since moved.
	for(uint64_t cc = *ndescs - 1; cc != InvalidPointer64; --cc){
		uint64_t end = (uint64_t)md[cc].ptr + md[cc].nbytes, diff = InvalidPointer64;
		memdesc_t *nextdesc = NULL;
		for(uint64_t cc_ = *ndescs - 1; cc_ != InvalidPointer64; --cc_){
			if((cc_ == cc) || ((uint64_t)md[cc_].ptr < end)){continue;}
			if(!nextdesc || (((uint64_t)md[cc_].ptr - end) < diff)){
				diff = (uint64_t)md[cc_].ptr - end;
				nextdesc = (md + cc_);
			}
		}
		md[cc].next = nextdesc;
	}
}

/*
* @remarks This Function modifies the Memory Descriptor Array.
*/
void fragmemory(
	mempool_t *mp, 
	memdesc_t *target, 
	volatile uint64_t *ndescs, uint64_t nbytes
){
	if(!mp || !target || !ndescs){return;}
	// Fragment Memory by splitting a Memory Descriptor into nbytes(to the 8-byte boundary) and a Overflow
	if(nbytes){nbytes = __roundup(nbytes, allocALIGN);}
	memdesc_t *table = getdescarrn(mp);
	if(!table || nbytes >= target->nbytes){return;}
	// The new Descriptor is carved from the top of the Pool, it must not run into the data.
	if(((uint64_t)table - sizeof(memdesc_t)) < pooldataend(mp)){return;}
	(getastate())->totalNAllocations++;
	(*ndescs)++;
	// Fragment Standardly.
	table--;
	*table = (memdesc_t){
		.ptr = (void *)((uint64_t)target->ptr + nbytes),
		.nbytes = target->nbytes - nbytes,
		.next = target->next,
		.flags = 0
	};
	target->nbytes = nbytes;
	target->next = table;
	fixmdarray(mp, (uint64_t *)ndescs);
}

/*
* @remarks This Function doesn't modify the Memory Descriptor Array.
*/
memdesc_t *chaintip(memdesc_t *__restrict md){
	// Iterative, a long chain would otherwise be a long recursion.
	while(md && md->next){md = md->next;}
	return md;
}

/*
* @remarks This Function doesn't modify the Memory Descriptor Array.
*/
uint64_t memusedsize(mempool_t *__restrict mp){
	memdesc_t *md = getdescarrn(mp);
	uint64_t out = 0;
	for(uint64_t cc = (mp->nDescriptors? mp->nDescriptors - 1: InvalidPointer64); cc != InvalidPointer64; --cc){
		uint64_t end = (uint64_t)md[cc].ptr + md[cc].nbytes;
		// Additionally check for Padding with this Entry and the Next.
		out += md[cc].nbytes + /*Ensure that we account for Padding/Gaps*/((md[cc].next && ((uint64_t)md[cc].next->ptr > end))? ((uint64_t)md[cc].next->ptr - end): 0);
	}
	return out;
}

/*
* @remarks This Function modifies The Memory Descriptor Array
*/
memdesc_t *allocatedesc(mempool_t *__restrict pool, uint64_t nbytes){
	// Get the end of the array
	memdesc_t *md = getdescarrn(pool);
	nbytes = __roundup(nbytes, allocALIGN);
	memdesc_t *tip = pooltip(pool);
	uint64_t dataend = tip? ((uint64_t)tip->ptr + tip->nbytes): (uint64_t)pool->base;
	dataend = alignup(dataend, allocALIGN);
	// Data grows up from the base, Descriptors grow down from the end of the Pool. Ensure there's room for
	// the aligned Memory and one more Descriptor without the two meeting (written to be safe from overflow).
	uint64_t limit = (uint64_t)md - sizeof(memdesc_t);
	if(!nbytes || (dataend < (uint64_t)pool->base) || (limit < dataend) || (nbytes > (limit - dataend))){return NULL;}
	(getastate())->totalNAllocations++;
	pool->nDescriptors++;
	md--;
	if(tip){tip->next = md;}
	*md = (memdesc_t){
		.flags = 0,
		.nbytes = nbytes,
		.next = NULL,
		.ptr = (void *)dataend
	};
	return md;
}

/*
* @remarks This Function modifies The Memory Descriptor Array
*			Fuses chainstart with the free(none of blockflags set), adjacent Descriptors that follow it, if together they hold targetbytes.
*			On success any memdesc_t pointer taken before this call is invalid.
*/
bool fusememory(
	mempool_t *mp, volatile uint64_t *ndescs, 
	memdesc_t *chainstart, uint64_t targetbytes, 
	memdesc_e blockflags
){
	if(!mp || !ndescs || !chainstart || __check(chainstart->flags, blockflags)){return false;}
	// Validation Check
	uint64_t metbytes = chainstart->nbytes, nfuse = 0;
	memdesc_t *last = chainstart, *temp = chainstart->next;
	while(
		temp && (nfuse < *ndescs) && !__check(temp->flags, blockflags) && 
		(((uint64_t)last->ptr + last->nbytes) == (uint64_t)temp->ptr)
	){
		metbytes += temp->nbytes;
		nfuse++;
		last = temp;
		temp = temp->next;
	}
	if(!nfuse || (metbytes < targetbytes)){return false;}	// Validation Fail
	// Validation No-Fail
	// Absorb the Descriptors into chainstart and zero them, fixmdarray removes 0-byte entries and remaps the Next ptrs.
	allocstate_t *astate = getastate();
	temp = chainstart->next;
	for(uint64_t cc = 0; cc < nfuse; ++cc){
		memdesc_t *next = temp->next;
		chainstart->nbytes += temp->nbytes;
		temp->nbytes = 0;
		temp->next = NULL;
		temp->flags = 0;
		if(astate->totalNAllocations){astate->totalNAllocations--;}
		temp = next;
	}
	chainstart->next = temp;
	fixmdarray(mp, (uint64_t *)ndescs);
	return true;
}

/*
* @remarks This Function already uses Mutex Locked Dependencies
*/
volatile __malloc void *mrealloc(volatile void *__restrict ptr, uint64_t new){
	// _DebugPrintf("\n(ReAlloc)\t0x%0z: %z", ptr, new);
	if(!ptr){return mmalloc(new);}
	if(!new){mfree((void *)ptr); return NULL;}
	allocstate_t *astate = getastate();
	if(!astate->pools){initastate(__max(dBLOCKS, alignup(new + sizeof(memdesc_t), PAGE_SIZE) / BLOCKSIZE), dPOOLS);}
	// Only a block that is currently allocated can be reallocated.
	uint64_t originalsize = allocbytesfrom((const void *)ptr, true);
	if(!originalsize){return NULL;}
	volatile void *out = mmalloc(new);
	if(!out){return NULL;}	memset((void *)out, 0, new);
	memcpy((void *)out, (const void *)ptr, __min(originalsize, new));
	mfree((void *)ptr);
	return out;
}

/*
* @remarks This Function already uses Mutex Locked Dependencies
*/
volatile __malloc void *mcalloc(uint64_t nItems, uint64_t itemSize){
	if(itemSize && (nItems > (InvalidPointer64 / itemSize))){return NULL;}	// nItems * itemSize would wrap
	return mmalloczero(nItems * itemSize);
}

/*
* @remarks This Function already uses Mutex Locked Dependencies
*/
volatile __malloc void *mmalloczero(uint64_t nbytes){
	volatile void *out = mmalloc(nbytes);
	if(out){memset((void *)out, 0, nbytes);}
	return out;
}

volatile void *mclone(void *original){
	uint64_t size = allocbytesfrom(original, true);
	if(size){
		void *out = (void *)mmalloczero(size);
		if(!out){return NULL;}
		memcpy(out, original, size);
		// _DebugPrintf("\nCloning Memory 0x%0z, outputting 0x%0z of %z bytes", original, out, size);
		return out;
	}
	return NULL;
}

bool mIsMapped(void *m){
	if(allocbytesfrom(m, false)){return true;}
	return MemoryIsMapped(m);
}

volatile void *mclone_s(void *original, uint64_t target){
	uint64_t size = allocbytesfrom(original, false);
	void *out = (void *)mmalloczero(target);
	if(!out){return NULL;}
	if(size){memcpy(out, original, __min(size, target));}
	else if(original){memcpy(out, original, target);}
	return out;
}

/*
* @remarks This Function already uses Mutex Locked Dependencies
*/
volatile __malloc void *mmalloc(uint64_t nbytes){
	if(!nbytes){
		// _DebugPrintf("\n[Alloc]:\t0 Bytes");
		return NULL;}
	if(nbytes > (InvalidPointer64 >> 1)){return NULL;}	// Can never be satisfied, and rounding it up could wrap.
	nbytes = __roundupt(nbytes, allocALIGN);
	allocstate_t *astate = getastate();
	if(!astate->pools){initastate(__max(dBLOCKS, alignup(nbytes + sizeof(memdesc_t), PAGE_SIZE) / BLOCKSIZE), dPOOLS);}
	if(!astate->pools || !astate->npools){return NULL;}
	// Attempt 0 searches the existing Pools and grows the Allocator if they're all full.
	// Attempt 1 searches again, and gives up if even a fresh Pool couldn't satisfy the request (no unbounded recursion).
	for(uint32_t attempt = 0; attempt < 2; ++attempt){
		GatedExecution(Mtx, {
			for(uint32_t cc = 0; cc < astate->npools; ++cc){
				mempool_t *pool = astate->pools + cc;
				if(astate->totalNAllocations && (astate->totalNAllocations % DefaultFixMemFrequency) == 0){fixmdarray(pool, (uint64_t *)&(pool->nDescriptors));}
				memdesc_t *md = querydescu(pool, nbytes);
				if(md && !__check(md->flags, memdesc_e__used)){
					__set(md->flags, memdesc_e__used);
					// _DebugPrintf("\n%z(FreeAlloc): 0x%0z", nbytes, md->ptr);
					FlushGlobalCache();
					GatedReturn(Mtx, md->ptr);
				}
				md = getdescarrn(pool);
				bool fused = false;
				for(uint64_t cc_ = (pool->nDescriptors? pool->nDescriptors - 1: InvalidPointer64); cc_ != InvalidPointer64; --cc_){
					if(__check(md[cc_].flags, memdesc_e__used)){continue;}
					if(md[cc_].nbytes > fragMul(nbytes)){
						// The descriptor is too large to be worth the allocation, fragment the Descriptor
						// Take the ptr and claim the block first, fragmenting can move Descriptors.
						void *ptr = md[cc_].ptr;
						__set(md[cc_].flags, memdesc_e__used);
						fragmemory(pool, (md + cc_), &pool->nDescriptors, nbytes);
						// _DebugPrintf("\n%z\t(FragAlloc): 0x%0z", nbytes, ptr);
						FlushGlobalCache();
						GatedReturn(Mtx, ptr);
					}else if(md[cc_].nbytes >= nbytes){
						__set(md[cc_].flags, memdesc_e__used);
						// _DebugPrintf("\n%z\t(GnricAlloc): 0x%0z", nbytes, md[cc_].ptr);
						FlushGlobalCache();
						GatedReturn(Mtx, md[cc_].ptr);
					}else if(fusememory(pool, &pool->nDescriptors, (md + cc_), nbytes, memdesc_e__used)){
						// Descriptors were moved, md is stale. Rescan this Pool, the fused block now satisfies the request.
						fused = true;
						break;
					}
				}
				if(fused){--cc; continue;}
				// Failed to do all other Memory Ops, Allocate Memory Descriptor
				memdesc_t *out;
				if((out = allocatedesc(pool, nbytes))){
					// _DebugPrintf("\n%z\t(IntAlloc): 0x%0z", nbytes, out->ptr);
					__set(out->flags, memdesc_e__used);
					FlushGlobalCache();
					GatedReturn(Mtx, out->ptr);
				}// Dont return NULL here because it wont let the allocator search across multiple pools.
			}
			// Allocate Pool to allow for more space (room for the Descriptor is included so the request is guaranteed to fit)
			if(attempt || !allocatepool(alignup(nbytes + sizeof(memdesc_t), dBLOCKS * BLOCKSIZE) / BLOCKSIZE, TypeMask1, sizeof(TypeMask1))){GatedReturn(Mtx, NULL);}
		});
	}
	return NULL;
}

/*
* @remarks This Function only performs a small write, make sure that only the write is locked.
*/
void mfree(void *__restrict ptr){
	if(!ptr){return;}
	// _DebugPrintf("\nPtr Free 0x%0z", ptr);
	allocstate_t *state = getastate();
	if(!state->pools){initastate(dBLOCKS, dPOOLS);}else{
		GatedExecution(Mtx, {
			bool freed = false;
			for(uint32_t cc = 0; (cc < state->npools) && !freed; ++cc){
				memdesc_t *md = getdescarrn((state->pools + cc));
				for(uint64_t cc_ = (state->pools[cc].nDescriptors? state->pools[cc].nDescriptors - 1: InvalidPointer64); cc_ != InvalidPointer64; --cc_){
					if(
						((uint64_t)ptr >= (uint64_t)md[cc_].ptr) && ((uint64_t)ptr < ((uint64_t)md[cc_].ptr + md[cc_].nbytes)) && 
						!__check(md[cc_].flags, memdesc_e__nofree) && 
						__check(md[cc_].flags, memdesc_e__used)
					){__uset(md[cc_].flags, memdesc_e__used);	freed = true;	break;}
				}
			}
		});
	}
}

ml_t descinfo(volatile void *__restrict ptr){
	allocstate_t *state = getastate();
	GatedExecution(Mtx, {
		if(!state->pools){initastate(dBLOCKS, dPOOLS);}else{
			for(uint32_t cc = 0; cc < state->npools; ++cc){
				memdesc_t *md = getdescarrn((state->pools + cc));
				for(uint64_t cc_ = (state->pools[cc].nDescriptors? state->pools[cc].nDescriptors - 1: InvalidPointer64); cc_ != InvalidPointer64; --cc_){
					// The end is exclusive, otherwise ptr would also match the block that ends where its block starts.
					if(((uint64_t)ptr >= (uint64_t)md[cc_].ptr) && ((uint64_t)ptr < ((uint64_t)md[cc_].ptr + md[cc_].nbytes))){
						GatedReturn(Mtx, (ml_t){.free = !__check(md[cc_].flags, memdesc_e__used), .mdesc = md[cc_], .pool = cc});
					}
				}
			}
		}
	});
	return (ml_t){0};
}

ml_t *mtest(uint32_t ntries, bool print){
	// typedef union fui{float f;\tunsigned u;\tsigned i;}fui;
	ml_t *out = (ml_t *)mcalloc(ntries, sizeof(ml_t));
	if(!out){return NULL;}
	while(ntries--){
		uint64_t size = GetTrueRandomRange64(0, TestAllocRng),
				cmp = GetTrueRandomRange64(0, TestCmdRng);
		volatile void *temp = mmalloc(size);
		out[ntries] = descinfo(temp);
		if(cmp >= size){
			out[ntries].free = true;
			mfree((void *)temp);
		}else{out[ntries].ptr = (void *)temp;}
	}
	if(print){printmem();}
	return out;
}

/*
* @remarks Returns a copy of the Pool's Descriptor Array, or NULL. The copy has 2 spare (zeroed) entries at the end: 
*			allocating the copy can add Descriptors to the very Pool being copied.
*/
memdesc_t *mdump(uint32_t pool){
	allocstate_t *astate = getastate();
	if(!astate->pools || (pool >= astate->npools)){return (memdesc_t *)NULL;}
	uint64_t cap = astate->pools[pool].nDescriptors + 2;
	memdesc_t *out = (memdesc_t *)mcalloc(cap, sizeof(memdesc_t));
	if(!out){return (memdesc_t *)NULL;}
	GatedExecution(Mtx, {
		uint64_t n = __min(astate->pools[pool].nDescriptors, cap);
		memcpy((void *)out, (const void *)getdescarrn(astate->pools + pool), n * sizeof(memdesc_t));
	});
	return out;
}

void printmem(){
	allocstate_t *astate = getastate();
	GatedExecution(Mtx, {
		_DebugPrintf("\n# of Allocations: %z", astate->totalNAllocations);
		for(uint32_t cc = 0; cc < astate->npools; ++cc){
			_DebugPrintf("\n  Pool #%z", cc);
			memdesc_t *md = getdescarrn(astate->pools + cc);
			for(uint64_t cc_ = (astate->pools[cc].nDescriptors? astate->pools[cc].nDescriptors - 1: InvalidPointer64); cc_ != InvalidPointer64; --cc_){
				_DebugPrintf(
					"\n    Descriptor #%z"
					"\n      .ptr: \t0x%0z"
					"\n      .nbytes: %z"
					"\n      .next: 0x%0z"
					"\n      .flags:"
					"\n        :Used? [%s]"
					"\n        :Un-Freeable? [%s]", 
					cc_, md[cc_].ptr, md[cc_].nbytes, md[cc_].next, 
					(__check(md[cc_].flags, memdesc_e__used)? "TRUE": "FALSE"), 
					(__check(md[cc_].flags, memdesc_e__nofree)? "TRUE": "FALSE")
				);
			}
			if(!astate->pools[cc].nDescriptors){_DebugPrintf("\n    No Mapped Memory");}
		}
		// Analyse Memory
		// For each Memory Descriptor, check if the adjacent Memory is filled by a Descriptor
		_DebugPrintf("\nMap Dump:");
		for(uint32_t cc = 0; cc < astate->npools; ++cc){
			mempool_t *pool = astate->pools + cc;
			fixmdarray(pool, (uint64_t *)&(pool->nDescriptors));
			uint64_t size = pool->nblocks * BLOCKSIZE, used = memusedsize(pool);
			_DebugPrintf(
				"\n  Pool #%z\tUsed: %z/%z\t(%z%%)\t", 
				cc, used, size, 
				// Shift the 100 up front to perform pure, precise integer math
				(uint64_t)(size? ((used * 100) / size): 0)
			);
			if(!pool->nDescriptors){continue;}
			// Walk the Descriptors in address order: start at the lowest one and follow Next.
			memdesc_t *table = getdescarrn(pool), *tmp = table;
			for(uint64_t cc_ = 1; cc_ < pool->nDescriptors; ++cc_){if((uint64_t)table[cc_].ptr < (uint64_t)tmp->ptr){tmp = table + cc_;}}
			if((uint64_t)tmp->ptr > (uint64_t)pool->base){
				_DebugPrintf("\n    <  [Un-Mapped]:  0x%0z  ->  0x%0z    >", (uint64_t)pool->base, (uint64_t)tmp->ptr);
			}
			for(uint64_t walked = 0; tmp && (walked < pool->nDescriptors); ++walked){
				uint64_t end = (uint64_t)tmp->ptr + tmp->nbytes;
				_DebugPrintf(
					"\n    <  [%s:#%z]:  0x%0z  ->  0x%0z    >", 
					__check(tmp->flags, memdesc_e__used)? "Allocated": "Freed    ", 
					(uint64_t)(tmp - table), 
					(uint64_t)tmp->ptr, end
				);
				// Anything between this Descriptor and the next one (or the Descriptor Array) isn't mapped.
				uint64_t gapend = tmp->next? (uint64_t)tmp->next->ptr: (uint64_t)table;
				if(gapend > end){_DebugPrintf("\n    <  [Un-Mapped]:  0x%0z  ->  0x%0z    >", end, gapend);}
				tmp = tmp->next;
			}
		}
	});
}