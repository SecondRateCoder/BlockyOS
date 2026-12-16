#include "frat.h"
#include "kernel/libcrt/hardware/RTC/RTC.h"

static __noinline LBA getloc(conf_fsroot *root, fsblock *fb, rawenv re){
	// _DebugPrintf(" l: %z", DATAFIRST(root) + (((uint64_t)fb - (uint64_t)root->clusterbuffer.clusterMap) / sizeof(fsblock)));
	return DATAFIRST(root) + (((uint64_t)fb - (uint64_t)root->clusterbuffer.clusterMap) / sizeof(fsblock));}
static __noinline uint64_t ReBlocks(rawenv re, uint64_t bytes){
	const uint64_t _bl = re->RealBlockSize * re->CalcBlocks, _r = (bytes + (_bl - 1)) / _bl, _out = __max(_r, 1);	return _out;}
conf_fsroot *g_root;
uint64_t *getfcode(char *path){
	uint64_t *hash = (uint64_t *)mcalloc(2, sizeof(uint64_t));
	char *canonicalPath = strdup(path);
	if(!canonicalPath){return NULL;}
	uint64_t i = 0;
	for(; canonicalPath[i]; ++i){if(canonicalPath[i] == '\\'){canonicalPath[i] = '/';}}
	blake2b_state state;
	blake2b_init(&state, sizeof(hash) * 2);
	blake2b_update(&state, (const void *)canonicalPath, i);
	blake2b_final(&state, hash, sizeof(hash) * 2);
	hash[1] &= FCODEHASHMASK;
	_DebugPrintf("\nHASH:\t{%0z:%0z}", hash[0], hash[1]);
	mfree(canonicalPath);
	return hash;
}

bool checkdisk(rawenv re){
	bool out = false;
	const uint64_t blks = ReBlocks(re, sizeof(DiskGPT_t));
	uint8_t *block = ReadRawHandleBlocks(true, re, GPTLBA, blks);
	DiskGPT_t *gpt = (DiskGPT_t *)block;
	if(!memcmp(gpt->sig, "EFI PART", 8)){out = true;}else{out = false;}
	FreePages(block);
	_DebugPrintf("\nGPT Exists? %s", ((out == true)? "true": "false"));
	return out;
}

partdim loadpart(rawenv re, GPTNameStr name){
	char gptname[GPTNameLength + 1];	
	memset(gptname, 0, GPTNameLength + 1);
	for(uint8_t cc = 0x00; cc < GPTNameLength; ++cc){gptname[cc] = (name[cc] & 0xFF);}
	if(checkdisk(re)){
		uint64_t blks = ReBlocks(re, sizeof(DiskGPT_t));
		DiskGPT_t *gpt = (DiskGPT_t *)ReadRawHandleBlocks(true, re, GPTLBA, blks);
		blks = ReBlocks(re, gpt->nPartEntries * sizeof(DiskGPTPartitionD_t));
		DiskGPTPartitionD_t *ge = (DiskGPTPartitionD_t *)ReadRawHandleBlocks(true, re, gpt->partEntryLoc, blks);
		
		for(uint32_t i = 0x00; i < gpt->nPartEntries; i++){
			if(!memcmp(name, ge[i].name, GPTNameSize)){
				partdim out = {.base = ge[i].sLBA, .high = ge[i].eLBA};
				FreePages(gpt);	FreePages(ge);	return out;
			}
		}
		FreePages(gpt);	FreePages(ge);
	}
	return (partdim){0x00, 0x00};
}

void formatpart(
	rawenv re, GUID_t _GUID, GUID_t altGUID, 
	GPTNameStr name, 
	uint32_t confBlockSize, uint32_t confLogSectors, 
	uint32_t verMAJOR, uint32_t verMINOR
){
	partdim part = loadpart(re, name);
	if(!part.high){return;}
	re->PartitionBase = part.base;
	re->CalcBlocks = (re->RealBlockSize / confBlockSize) + ((re->RealBlockSize % confBlockSize) != 0);

	// Root-Block
	void *block = (void *)mcalloc(confLogSectors, confBlockSize);
	// ZeroMem(block, confBlockSize * confLogSectors);
	fsroot *fr = block;
	*fr = (fsroot){
		.confLogSectors = confLogSectors,
		.confBlockSize = confBlockSize,
		.confClusterSize = CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize),
		.verCode = MAKEVERSION(verMAJOR, verMINOR), .extension = {
			.ExtensionEnabled = false, .ExtensionTable = InvalidPointer64, 
			.MinimumExtensionSupport = UINT32_MAX, .TotalExtensions = UINT32_MIN
		}
	};
	// Write FSROOT
	memcpy(fr->signature, FRATSIG, sizeof(FRATSIG));
	uint64_t blks = ReBlocks(re, sizeof(fsroot));
	WriteRawHandleBlocks(true, re, part.base + FRATROOTOFFSET, blks, block);

	// Log-Block
	blks = ReBlocks(re, confBlockSize * confLogSectors);
	memset(block, 0x00, confBlockSize * confLogSectors);
	WriteRawHandleBlocks(true, re, part.base + LOGBLOCKOFFSET, blks, block);

	// Cluster-Map
	mfree(block);
	block = (void *)mcalloc(CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize), confBlockSize);
	blks = ReBlocks(re, CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize) * confBlockSize);
	WriteRawHandleBlocks(true, re, part.base + (CLUSTERMAPOFFSET(confLogSectors) * confBlockSize), blks, block);
	mfree(block);
}

partdim queryparttablefs(DiskGPT_t *gpt, rawenv re){
	// Query all Partitions for the FileSystem.
	const uint64_t blks = ReBlocks(re, gpt->nPartEntries * sizeof(DiskGPTPartitionD_t));
	DiskGPTPartitionD_t *ge = (DiskGPTPartitionD_t *)ReadRawHandleBlocks(true, re, gpt->partEntryLoc, blks);
	for(uint32_t i = 0x00; i < gpt->nPartEntries; i++){
		char gptname[GPTNameLength + 1];
		memset(gptname, 0, GPTNameLength + 1);
		for(uint8_t cc = 0x00; cc < GPTNameLength; ++cc){gptname[cc] = (ge[i].name[cc] & 0xFF);}
		if(queryfs(re, ge[i].sLBA)){partdim out = {.base = ge[i].sLBA, .high = ge[i].eLBA};	FreePages(ge);	return out;}
	}
	FreePages(ge);
	return (partdim){0x00, 0x00};
}

bool queryfs(rawenv re, LBA partbase){
	bool out = 0x00;
	const uint64_t blks = ReBlocks(re, sizeof(fsroot));
	fsroot *fr = (fsroot *)ReadRawHandleBlocks(true, re, partbase + FRATROOTOFFSET, blks);
	if(!memcmp(fr->signature, FRATSIG, sizeof(FRATSIG))){out = true;}else{out = false;}
	FreePages(fr);
	return out;
}

conf_fsroot *fmount(rawenv re, GUID_t _GUID, GUID_t altGUID){
	if(checkdisk(re)){
		// Get the LBA Info for a Partition
		uint64_t blks = ReBlocks(re, sizeof(DiskGPT_t));
		void *block = ReadRawHandleBlocks(true, re, GPTLBA, blks);
		DiskGPT_t *gpt = (DiskGPT_t *)block;
		// _DebugPrintf("\nQuerying Partitions");
		partdim partition;
		if((partition = queryparttablefs(gpt, re)).high){_DebugPrintf("\tPartition:\t{0x%0z:0x%0z}", partition.base, partition.high);	FreePages(gpt);}else{FreePages(gpt);	return NULL;}
		re->PartitionBase = partition.base;
		// _DebugPrintf("\nReading FSROOT");
		blks = ReBlocks(re, sizeof(fsroot));
		fsroot *fsroot_ = (fsroot *)ReadRawHandleBlocks(true, re, partition.base + FRATROOTOFFSET, blks);
		re->CalcBlocks = ReBlocks(re, fsroot_->confBlockSize);
		conf_fsroot *largeroot = (conf_fsroot *)mcalloc(1, sizeof(conf_fsroot));
		// _DebugPrintf("\nGenerating CONF:FSROOT\tCALC: %z", (uint64_t)re->CalcBlocks);
		*largeroot = (conf_fsroot){
			._GUID = {_GUID[0], _GUID[1]}, .altGUID = {altGUID[0], altGUID[1]}, .loc = partition.base, .root = fsroot_, .lastClusterAlloc = 0x00, 
			.logblocks = {.nLogSectors = fsroot_->confLogSectors, 
				.logBlock = ReadRawHandleBlocks(true, re, partition.base + (LOGBLOCKOFFSET * fsroot_->confBlockSize), ReBlocks(re, fsroot_->confBlockSize * fsroot_->confLogSectors)),
			}, .clusterbuffer = {
				.nClusterItems = fsroot_->confClusterSize / sizeof(fsblock), .nClusterSectors = __roundupt(fsroot_->confClusterSize, fsroot_->confBlockSize) / fsroot_->confBlockSize, 
				.clusterMap = ReadRawHandleBlocks(true, re, partition.base + (CLUSTERMAPOFFSET(fsroot_->confLogSectors) * fsroot_->confBlockSize), ReBlocks(re, fsroot_->confClusterSize))
			}, 
		};
		_DebugPrintf("\n\nroot:\t{.root: {.CBS: %0z, .CCS: %0z, NCI: %z, .CLS: %0z, .Ext: {.EN: %z, .Tab: 0x%0z, .Min: %0z, .Total: %0z}, .Sig: \"%c%c%c%c%c%c%c%c%c%c%c%c%c%c%c%c\", .Ver: %0z, .Loc: 0x%0z}}", 
			(uint64_t)largeroot->root->confBlockSize, (uint64_t)largeroot->root->confClusterSize, (uint64_t)largeroot->clusterbuffer.nClusterItems, (uint64_t)largeroot->root->confLogSectors, 
			(uint64_t)largeroot->root->extension.ExtensionEnabled, (uint64_t)largeroot->root->extension.ExtensionTable, (uint64_t)largeroot->root->extension.MinimumExtensionSupport, 
			(uint64_t)largeroot->root->extension.TotalExtensions, (uint64_t)largeroot->root->signature[0], (uint64_t)largeroot->root->signature[1], (uint64_t)largeroot->root->signature[2], 
			(uint64_t)largeroot->root->signature[3], (uint64_t)largeroot->root->signature[4], (uint64_t)largeroot->root->signature[5], (uint64_t)largeroot->root->signature[6], 
			(uint64_t)largeroot->root->signature[7], (uint64_t)largeroot->root->signature[8], (uint64_t)largeroot->root->signature[9], (uint64_t)largeroot->root->signature[10], 
			(uint64_t)largeroot->root->signature[11], (uint64_t)largeroot->root->signature[12], (uint64_t)largeroot->root->signature[13], (uint64_t)largeroot->root->signature[14], 
			(uint64_t)largeroot->root->signature[15], (uint64_t)largeroot->root->verCode, (uint64_t)largeroot->loc);
		// uint64_t _hash[2] = {UINT64_MAX, UINT64_MAX};
		// for(uint64_t cc = 0; cc < largeroot->clusterbuffer.nClusterItems; ++cc){
		// 	if(largeroot->clusterbuffer.clusterMap[cc].fcodehigh != _hash[0] && largeroot->clusterbuffer.clusterMap[cc].fcodelow != _hash[1]){
		// 		_hash[0] = largeroot->clusterbuffer.clusterMap[cc].fcodehigh;
		// 		_hash[1] = largeroot->clusterbuffer.clusterMap[cc].fcodelow;
		// 		_DebugPrintf("\n[%z]:\t{%0z:%0z\t%z}", cc, _hash[1], _hash[0], (uint64_t)largeroot->clusterbuffer.clusterMap[cc].index);
		// 	}
		// }
		_DebugPrintf("\n");
		return largeroot;
	}
	return NULL;
}

fsblock *allocatecluster(conf_fsroot *root){
	for(uint64_t i = root->lastClusterAlloc; i < root->clusterbuffer.nClusterItems; ++i){
		if(!(root->clusterbuffer.clusterMap[i].fcodelow) && !(root->clusterbuffer.clusterMap[i].fcodehigh)){
			root->lastClusterAlloc = i;
			return root->clusterbuffer.clusterMap + i;
		}
	}
	root->lastClusterAlloc = 0x00;
	return NULL;
}

void __ffremove(conf_fsroot *root, char *path){
	fsblock *fb = __ffind(root, path);
	fb->fcodehigh = 0x00;
	fb->fcodelow = 0x00;
}
void __ffremoveh(conf_fsroot *root, uint64_t hash[2]){
	hash[1] &= FCODEHASHMASK;
	fsblock *fb = __ffindh(root, hash);
	fb->fcodehigh = 0x00;
	fb->fcodelow = 0x00;
}

void __ffremovel(conf_fsroot *root, char *path){const uint64_t *_h = getfcode(path);	__ffremovelh(root, (uint64_t *)_h);	mfree((void *)_h);}

void __ffremovelh(conf_fsroot *root, uint64_t hash[2]){
	hash[1] &= FCODEHASHMASK;
	for(uint64_t cc = 0x00; cc < root->clusterbuffer.nClusterItems; ++cc){
		if(root->clusterbuffer.clusterMap[cc].fcodelow == hash[0] && 
			root->clusterbuffer.clusterMap[cc].fcodehigh == hash[1]){
				root->clusterbuffer.clusterMap[cc].fcodehigh = 0x00;
				root->clusterbuffer.clusterMap[cc].fcodelow = 0x00;
			}
	}
}

void __fcreate(rawenv re, conf_fsroot *root, char *path, char *flags){
	// _DebugPrintf("\nCreating File at: ./%s", path);
	if(__ffind(root, path)){if(strcheck(flags, 'F')){__ffremove(root, path);}else{return;}}
	fsblock *fb = allocatecluster(root);
	if(fb){
		if(strcheck(flags, 'P')){fb->attributes |= __fsproxy;}else{
			if(strcheck(flags, 'd') && !strcheck(flags, 'f')){fb->attributes |= __fsdirectory;}
			if(strcheck(flags, 'f') && !__check(fb->attributes, __fsdirectory)){fb->attributes &= __fsfile;}
			if(strcheck(flags, 'r')){fb->attributes |= __fsreadonly;}
		}
		fb->attributes |= __fsmetadatacluster;
		const uint64_t *hash = getfcode(path), temp[2] = {hash[0], hash[1]};	mfree((void *)hash);
		// _DebugPrintf("\n\tFcode: %z", fb->fcode);
		fb->fcodelow = temp[0];
		fb->fcodehigh = temp[1] & FCODEHASHMASK;
		fb->index = 0x00;
		dirhandle *dhandle = __fgetparent(re, root, path);
		if(dhandle && (dhandle->file->fcodelow != fb->fcodelow && dhandle->file->fcodehigh != fb->fcodehigh)){
			__fdiradd(dhandle, fb);
			fuloaddir(dhandle);
		}
		char *_path = (char *)mcalloc(1, strlen(path) + 2);
		*_path = '\\';
		memcpy(_path + 1, path, strlen(path) + 1);
		__finit(re, root, fb, _path);
	}
}

fsblock *__faddr(rawenv re, conf_fsroot *root, fsblock *family){
	// _DebugPrintf("\nAdding FS Table Entry: %z, Type: %s", family->fcode, (__check(family->attributes, __fsdirectory)? "DIRECTORY": "FILE"));
	fsblock *fb = allocatecluster(root);
	if(fb){
		fb->index = 0x00;
		for(uint64_t i = 0x00; i < root->clusterbuffer.nClusterItems; ++i){
			if(root->clusterbuffer.clusterMap[i].fcodelow == family->fcodelow && 
				root->clusterbuffer.clusterMap[i].fcodehigh == family->fcodehigh){fb->index++;}
		}
		fb->attributes = family->attributes;
		fb->fcodehigh = family->fcodehigh;
		fb->fcodelow = family->fcodelow;
		__uset(fb->attributes, __fsmetadatacluster);
		// Clear Block
		void *bl0 = (void *)mcalloc(1, root->root->confBlockSize);
		memset(bl0, 0x00, root->root->confBlockSize);
		const uint64_t loc = getloc(root, fb, re), blks = ReBlocks(re, root->root->confBlockSize);
		WriteRawHandleBlocks(true, re, loc, blks, bl0);
		mfree(bl0);
	}
	return fb;
}

void __finit(rawenv re, conf_fsroot *root, fsblock *fb, char *path){
	// _DebugPrintf("\nInitialising File MetaData: ./%s", path);
	meta_fsblock *metadata = (meta_fsblock *)mcalloc(1, root->root->confBlockSize);
	char *name = NULL;
	for(uint64_t i = strlen(path); i > 0; i--){
		if(i > GPTNameLength){path[i] = '\0';}else{
			if(path[i] == '\\' || path[i] == '/'){name = path + i++;	break;}else 
			if(!isascii(path[i])){path[i] = 0x00;}
		}
	}
	if(!name){name = path;}
	CMOS_time_t time;
	CMOSGetTime(&time);
	*metadata = (meta_fsblock){
		//	We get the Low PIT Ticks
		.accessdate = CMOSGetElapsedDays(time.year, time.month, time.day),
		.writedate = 0x00,
		.accesstime = (time.hour * 3600) + (time.minute * 60) + time.second,
		.writetime = 0x00,
		.f = {
			.attributes = fb->attributes,
			.fcodelow = __check(fb->attributes, __fsproxy) ? 0x00 : fb->fcodelow,
			.fcodehigh = __check(fb->attributes, __fsproxy) ? 0x00 : fb->fcodehigh
		}
	};
	memcpy(metadata->fsig, FRATBLOCKSIG, 8);
	__uset(metadata->f.attributes, __fsmetadatacluster);
	memset(metadata->name, 0x00, GPTNameLength);
	memcpy(metadata->name, name, strlen(name));
	const uint64_t loc = getloc(root, fb, re), blks = ReBlocks(re, sizeof(meta_fsblock));
	WriteRawHandleBlocks(true, re, loc, blks, metadata);
	
}


__noinline fsblock *__ffindhi(conf_fsroot *root, uint64_t hash[2], uint64_t index){
	hash[1] &= FCODEHASHMASK;
	for(uint64_t cc = 0x00; cc < root->clusterbuffer.nClusterItems; ++cc){
		if(root->clusterbuffer.clusterMap[cc].fcodelow == hash[0] && 
			root->clusterbuffer.clusterMap[cc].fcodehigh == hash[1] && 
			root->clusterbuffer.clusterMap[cc].index == index){return root->clusterbuffer.clusterMap + cc;}
	}
	return NULL;
}

__noinline fsblock *__ffindh(conf_fsroot *root, uint64_t hash[2]){
	hash[1] &= FCODEHASHMASK;
	return __ffindhi(root, hash, 0x00);
}
static __noinline fsblock *__ffindi(conf_fsroot *root, char *path, uint64_t index){
	g_root = root;	const uint64_t *_h = getfcode(path);fsblock *out = __ffindhi(root, (uint64_t *)_h, index);	mfree((void *)_h);	return out;}

__noinline fsblock *__ffind(conf_fsroot *root, char *path){return __ffindi(root, path, 0);}

dirhandle *floadhdir(rawenv re, conf_fsroot *root, char *path, char *args){
	// _DebugPrintf("\nMounting Dir [%s] with Args: \"%s\"", path, args);
	dirhandle *out = (dirhandle *)mcalloc(1, sizeof(dirhandle));
	*out = (dirhandle){
		.root = root, .re = re, 
		.path = strdup(path),
		.file = __ffind(root, path),
		.dirarray = NULL
	};
	if(!out->file && strcheck(args, 'f') && strcheck(args, 'c')){
		__fcreate(re, root, path, args);
		out->file = __ffind(root, path);
		if(!out->file){return NULL;}
	}
	if(__check(out->file->attributes, __fsdirectory)){__fdirrefresh(out);
	}else{mfree(out->path);		mfree(out);		return NULL;}
	return out;
}

void __fdirrefresh(dirhandle *handle){
	// _DebugPrintf("\nRefreshing Dir %s", handle->path);
	uint64_t blockprogress = 0x00;
	bool exit_ = false;
	do{
		// Find the associated Clusters/Blocks
		fsblock *fb = __ffindi(handle->root, handle->path, blockprogress + 1);
		if(fb){
			// Read off the Block 
			handle->dirarray = (diribuffer)mrealloc(handle->dirarray, handle->re->CalcBlocks * (blockprogress + 1));
			const uint64_t loc = getloc(handle->root, fb, handle->re), blks = ReBlocks(handle->re, handle->root->root->confBlockSize);
			void *temp = ReadRawHandleBlocks(true, handle->re, loc, blks);
			memcpy((void *)handle->dirarray + (handle->re->CalcBlocks * blockprogress), temp, handle->re->CalcBlocks);
			FreePages(temp);
			for(uint64_t cc = 0x00; cc < __safediv(handle->re->CalcBlocks, sizeof(diritem)); ++cc){if(handle->dirarray[cc].local == 0x00){exit_ = true;	break;}}
			blockprogress++;
		}else if(!fb){exit_ = true;}
	}while(!exit_);
	handle->loadedblocks = blockprogress;
	
}

fhandle *floadh(rawenv re, conf_fsroot *root, char *path, char *args){
	GatedExecution(Mtx, {
		if(!re || !root || !root->root || !path || !args){_DebugPrintf("\nInvalid Input");	GatedReturn(Mtx, NULL);}
		if(strcheck(args, 'c')){__fcreate(re, root, path, args);}
		fsblock *fb = __ffind(root, path);	if(!fb){_DebugPrintf("\nCould not find File");	GatedReturn(Mtx, NULL);}
		fhandle *out = (fhandle *)mcalloc(1, sizeof(fhandle));
		if(!out){_DebugPrintf("\nAlloc Fail");	GatedReturn(Mtx, NULL);}
		out->file = fb;	out->path = strdup(path);	out->root = root;
		out->progress = (uint64_t)root->root->confBlockSize;	out->re = re;
		_DebugPrintf("\nfile(0x%0z): {.fcode: {%0z:%0z}, .attr: 0b%2z, .path: \"%s\", .progress: 0x%0z, .root: 0x%0z}", out, (uint64_t)out->file->fcodelow, 
			(uint64_t)out->file->fcodehigh, (uint64_t)out->file->attributes, (uint64_t)out->path, (uint64_t)out->progress, (uint64_t)out->root);
		GatedReturn(Mtx, out);
	});
}

void __noinline fuloadroot(rawenv re, conf_fsroot *root){_DebugPrintf("\tUnloading Root\t0x%0z", root);
	WriteRawHandleBlocks(true, re, root->loc + (LOGBLOCKOFFSET * root->root->confBlockSize), ReBlocks(re, root->root->confBlockSize * root->root->confLogSectors), root->logblocks.logBlock);
	WriteRawHandleBlocks(true, re, root->loc + (CLUSTERMAPOFFSET(root->root->confLogSectors) * root->root->confBlockSize), ReBlocks(re, root->root->confClusterSize), root->clusterbuffer.clusterMap);
}
void __noinline fuloadh(fhandle *handle){
	_DebugPrintf("\nUnloading Handle:\t0x%0z:%s", handle, handle->path);	fuloadroot(handle->re, handle->root);	mfree(handle);}
void __noinline fuloaddir(dirhandle *handle){_DebugPrintf("\nUnloading Dir");	fuloadroot(handle->re, handle->root);
	// Flush Entries
	uint64_t entry = 0x00;
	fsblock *f = NULL;
	do{f = __ffindhi(handle->root, (uint64_t[2]){handle->file->fcodelow, handle->file->fcodehigh}, entry + 1);
		const uint64_t loc = getloc(handle->root, f, handle->re), blks = ReBlocks(handle->re, handle->root->root->confBlockSize);
		if(f){WriteRawHandleBlocks(true, handle->re, loc, blks, (void *)handle->dirarray + (handle->root->root->confBlockSize * entry));}
		entry++;
	}while(f);
	mfree(handle->dirarray);	mfree(handle->path);	mfree(handle);
}


__noinline meta_fsblock *__freadinfo(rawenv re, conf_fsroot *root, fsblock *fb){
	const uint64_t loc = getloc(root, fb, re), blks = ReBlocks(re, sizeof(meta_fsblock));
	return ReadRawHandleBlocks(true, re, loc, blks);}
void __fupdatetstamp(rawenv re, conf_fsroot *root, fsblock *file, bool wt){
	meta_fsblock *finfo = __freadinfo(re, root, file);//	__fprint_info(finfo);
	CMOS_time_t time;	CMOSGetTime(&time);
	if(wt){
		finfo->writetime = (time.hour * 3600) + (time.minute * 60) + time.second;
		finfo->writedate = CMOSGetElapsedDays(time.year, time.month, time.day);
	}
	finfo->accesstime = (time.hour * 3600) + (time.minute * 60) + time.second;
	finfo->accessdate = CMOSGetElapsedDays(time.year, time.month, time.day);
	const uint64_t loc = getloc(root, file, re), blks = ReBlocks(re, sizeof(meta_fsblock));
	WriteRawHandleBlocks(true, re, loc, blks, finfo);
}

uint64_t __fsize(fhandle *fh){
	uint64_t size = 0x00;
	uint32_t cc = 0;
	while(__ffindhi(fh->root, (uint64_t[2]){fh->file->fcodelow, fh->file->fcodehigh}, cc)){size += fh->root->root->confBlockSize;	cc++;}
	return size;
}
uint64_t __dsize(dirhandle *dh){
	uint64_t size = 0x00;
	for(uint64_t cc = 0x00; cc < __safediv((dh->loadedblocks * dh->root->root->confBlockSize), sizeof(diritem)); ++cc){
		size += (((dh->dirarray + cc)->local != 0x00) ? dh->root->root->confBlockSize: 0x00);}
	return size;
}

meta_fsblock *_dreadinfo(dirhandle *handle){return __freadinfo(handle->re, handle->root, handle->file);}
meta_fsblock *_freadinfo(fhandle *handle){return __freadinfo(handle->re, handle->root, handle->file);}

void _fseeko(fhandle *handle, int64_t progress){
	if(!handle){return;}
	if(progress < 0){
		uint64_t minProgress = handle->root->root->confBlockSize;
		uint64_t distance = (uint64_t)(-(progress + 1)) + 1;
		if(handle->progress <= minProgress || distance >= handle->progress - minProgress){
			handle->progress = minProgress;
		}else{handle->progress -= distance;}
	}else if((uint64_t)progress > InvalidPointer64 - handle->progress){
		handle->progress = InvalidPointer64;
	}else{handle->progress += (uint64_t)progress;}
}
void _fseek(fhandle *handle, uint64_t progress){
	_DebugPrintf(" 0");
	if(!handle){return;}
	_DebugPrintf(" 1:\t0x%0z:0x%0z:0x%0z:0x%0z", handle, handle->root, handle->root->root, handle->root->root->confBlockSize);
	const uint64_t minProgress = handle->root->root->confBlockSize;
	_DebugPrintf(" 2");
	handle->progress = progress > (InvalidPointer64 - minProgress)? minProgress: minProgress + progress;
	_DebugPrintf("\nSeek:\t0x%0z", (uint64_t)handle->progress);
	return;
}

void *__fread1(rawenv re, conf_fsroot *root, fsblock *fb, uint64_t *index){
	LBA loc = 0x00;
	if(*index != fb->index){
		fsblock *fb_ = __ffindhi(root, (uint64_t[2]){fb->fcodelow, fb->fcodehigh}, *index);
		if(fb_ == NULL){_DebugPrintf("\nCould not find BLK for %z", *index);	return NULL;}else{
			while(__check(fb_->attributes, __fsextensionallocatedcluster)){
				fb_ = __ffindhi(root, (uint64_t[2]){fb->fcodelow, fb->fcodehigh}, *index);
				(*index)++;
			}
		}
		loc = getloc(root, fb_, re);
	}else{loc = getloc(root, fb, re);}//	_DebugPrintf("\tFREAD1:\t0x%0z\t%z", (uint64_t)loc, *index);
	return ReadRawHandleBlocks(true, re, loc, ReBlocks(re, root->root->confBlockSize));
}

void __fpush1(rawenv re, conf_fsroot *root, fsblock *fb, uint64_t *i, const void *buffer){
	LBA loc = 0x00;
	if(*i != fb->index){
		fsblock *fb_ = __ffindhi(root, (uint64_t[2]){fb->fcodelow, fb->fcodehigh}, *i);
		if((fb_ = __ffindhi(root, (uint64_t[2]){fb->fcodelow, fb->fcodehigh}, *i)) == NULL){
			fb_ = __faddr(re, root, fb);	if(fb_){loc = getloc(root, fb_, re);}else{return;}
		}else{
			while(fb_ && __check(fb_->attributes, __fsextensionallocatedcluster)){
				fb_ = __ffindhi(root, (uint64_t[2]){fb->fcodelow, fb->fcodehigh}, *i);
				(*i)++;
			}
			if(!fb_){fb_ = __faddr(re, root, fb);	if(fb_){loc = getloc(root, fb_, re);}else{return;}}
			loc = getloc(root, fb_, re);
		}
	}else{if(__check(fb->attributes, __fsmetadatacluster)){return;}else{loc = getloc(root, fb, re);}}
	_DebugPrintf(" W1");
	WriteRawHandleBlocks(true, re, loc, ReBlocks(re, root->root->confBlockSize), buffer);
}
uint64_t _fwrite(fhandle *h, uint64_t nbytes, const void *data){
    if(!h || !data || nbytes == 0x00){return 0x00;}
    uint64_t blkSize = h->root->root->confBlockSize, 
			pos = h->progress, left = nbytes, written = 0;
    __fupdatetstamp(h->re, h->root, h->file, true);
	_DebugPrintf("\nFWRITE: 0x%0z of %z", h->progress / h->root->root->confBlockSize, nbytes);
    if(__check((__ffindh(h->root, (uint64_t[2]){h->file->fcodelow, h->file->fcodehigh}))->attributes, __fsreadonly)){return 0x00;}
	void *out = NULL, *blk = mcalloc(h->root->root->confBlockSize, 1);
	_fread(h, nbytes, &out);	memcpy(out, data, nbytes);	_fseek(h, h->progress - nbytes);
    while(left > 0x00){
        uint64_t blkIndex = __safediv(pos, blkSize), 
				blkOffset = (uint64_t)(pos % blkSize), 
				chunk = blkSize - blkOffset;
        if(chunk > left){chunk = left;}
		if(chunk < blkSize){__fpush1(h->re, h->root, h->file, &blkIndex, blk + (blkIndex * h->root->root->confBlockSize) + blkOffset);	FreePages(blk);
		}else{__fpush1(h->re, h->root, h->file, &blkIndex, data + written);}
        written += chunk;
        pos += chunk;
        left -= chunk;
    }
    h->progress = pos;
    return (nbytes - left);
}
uint64_t _fread(fhandle *h, uint64_t nbytes, void **dataout){
	if(!h || !h->root || !h->root->root || !h->file || !dataout || nbytes == 0x00){_DebugPrintf("\nInvalid Args");	return 0x00;}
	const uint64_t blkSize = h->root->root->confBlockSize / h->root->root->confBlockSize;
	if(!blkSize || h->progress < __max(blkSize, 1)){_DebugPrintf("\nInvalid Counter Underflow");	return 0x00;}
	uint64_t fileSize = __fsize(h), start = (h->progress / h->root->root->confBlockSize) - blkSize;
	if(start > fileSize || nbytes > fileSize - start){_DebugPrintf("\nData Request Error, File has %z Bytes", fileSize); return 0x00;}
	uint64_t remaining = nbytes, read = 0;
	__fupdatetstamp(h->re, h->root, h->file, false);
	void *out = (void *)mcalloc(1, nbytes);
	if(!out){_DebugPrintf("Alloc Fail");	return 0x00;}
	_DebugPrintf("\nFREAD: 0x%0z of %z", h->progress, nbytes);
	while(remaining > 0x00){
		const uint64_t _prgss = h->progress / h->root->root->confBlockSize;
		uint64_t block_index = _prgss / __max(blkSize, 1), offset = _prgss % __max(blkSize, 1), 
				 chunk = (__max(blkSize, 1) * h->root->root->confBlockSize) - offset;
		void *blk = __fread1(h->re, h->root, h->file, &block_index);
		if(!blk){break;}
		if(chunk > remaining){chunk = remaining;}
		// _DebugPrintf("\tcpy offset:\t%z\tbofs: %z", offset * h->root->root->confBlockSize, h->progress % h->root->root->confBlockSize);
		memcpy(out + read, blk + (offset * h->root->root->confBlockSize) + (h->progress % h->root->root->confBlockSize), chunk);
		FreePages(blk);
		read += chunk;
		h->progress += chunk;
		remaining -= chunk;
	}
	*dataout = out;
	return read;
}

dirhandle *__fgetparent(rawenv re, conf_fsroot *root, char *path){
	uint32_t cc = strlen(path);
	char *dup = strdup(path);
	while(dup[cc] == FRATPATHnoSEP || dup[cc] == FRATPATHSEP){cc--;}
	for(; cc > 0x00; --cc){if(dup[cc] == FRATPATHSEP || dup[cc] == FRATPATHnoSEP){dup[cc] = '\0';	break;}}
	if(cc == 0x00){return NULL;}
	dirhandle *out = floadhdir(re, root, dup, "dc");
	mfree(dup);
	return out;
}

void __fdiradd(dirhandle *dir, fsblock *fb){
	// _DebugPrintf("\nAdding Entry:%z to Dir [%s:%z]", fb->fcode, dir->path, dir->file->fcode);
	do{
		__fdirrefresh(dir);
		uint32_t cc = 0x00;
		if(dir->dirarray){
			do{
				if(!(dir->dirarray[cc].f.fcodelow) && !(dir->dirarray[cc].f.fcodehigh)){
					dir->dirarray[cc] = (diritem){.f = *fb, .local = 0x00};
					return;
				}else if(dir->dirarray[cc].f.fcodehigh == fb->fcodehigh && dir->dirarray[cc].f.fcodelow == fb->fcodelow){
					dir->dirarray[cc].f.attributes = fb->attributes;
					return;
				}else{dir->dirarray[cc].local++;}
				cc++;
			}while(dir->dirarray[cc == 0x00? cc: (cc - 1)].local != 0x00);
		}
		__faddr(dir->re, dir->root, dir->file);
	}while(true);
}

bool __ftest(fhandle *h){
	bool out = true;
	void *_block = (void *)AllocatePages(InvalidPointer, h->root->root->confBlockSize, ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1));
	for(uint64_t cc = 0; cc < (h->root->root->confBlockSize / 8); ++cc){((uint64_t *)_block)[cc] = mt_rng();}
	_fseek(h, 1);	_fwrite(h, h->root->root->confBlockSize, _block);	_fseeko(h, -1);
	void *__block = NULL;	_fread(h, h->root->root->confBlockSize, &__block);
	if(__block){
		// Print(L"\n");
		const uint64_t _tmp = sqrti(h->root->root->confBlockSize);
		for(uint64_t cc = 0x00; cc < h->root->root->confBlockSize; ++cc){
			if(!(cc % _tmp)){_DebugPrintf("\n");}	_DebugPrintf("%z ", ((uint8_t *)__block)[cc]);
			if(((uint8_t *)_block)[cc] != ((uint8_t *)__block)[cc]){out = false;	break;}
		}
	   mfree(__block);
	}
	FreePages(_block);
	return out;
}

unhandle *__fdirlist(dirhandle *dir, uint64_t *index){
	__fdirrefresh(dir);
	if(__safediv(((*index) * sizeof(diritem)), dir->root->root->confBlockSize) < dir->loadedblocks){
		diritem *ditem = dir->dirarray + (*index);
		(*index)++;
		fsblock *fb = __ffindh(dir->root, (uint64_t[2]){ditem->f.fcodelow, ditem->f.fcodehigh});
		if((fb && (fb->fcodelow && fb->fcodehigh))){
			meta_fsblock *finfo = __freadinfo(dir->re, dir->root, fb);
			char *temp = strdup(dir->path);
			temp = (char *)mrealloc(temp, strlen(temp) + strlen(finfo->name) + 2);
			memcpy(temp + strlen(dir->path) + (*finfo->name != '/'), finfo->name, strlen(finfo->name) + 1);
			temp[strlen(dir->path)] = FRATPATHSEP;
			mfree(finfo);
			unhandle *out = (unhandle *)mcalloc(1, sizeof(unhandle));
			if((out->dir = __check(fb->attributes, __fsdirectory))){
				out->dhandle_ = floadhdir(out->dhandle_->re, dir->root, temp, "");
			}else{out->fhandle_ = floadh(out->fhandle_->re, dir->root, temp, "f");}
			mfree(temp);
			return out;
		}else{
			// Remove Entry
			ditem->f.fcodehigh = 0x00;
			ditem->f.fcodelow = 0x00;
			return NULL;
		}
	}
	return NULL;
}

dirrunner *__dirr_init(dirhandle *handle, char *patternmatcher){
	if(!handle){return NULL;}
	dirrunner *dr = (dirrunner *)mcalloc(1, sizeof(dirrunner));
	if(!dr){return NULL;}
	dr->dir = handle;
	dr->pattmatcher = patternmatcher;
	dr->stack_size = 8;
	dr->stack_depth = 1;
	dr->dir_stack = (dirhandle **)mcalloc(dr->stack_size, sizeof(dirhandle*));
	dr->idx_stack = (uint64_t *)mcalloc(dr->stack_size, sizeof(uint64_t));
	if(!dr->dir_stack || !dr->idx_stack){
		mfree(dr->dir_stack);
		mfree(dr->idx_stack);
		mfree(dr);
		return NULL;
	}
	dr->dir_stack[0x00] = handle;
	dr->idx_stack[0x00] = 0x00;
	return dr;
}

static bool __dirr_matches(dirrunner *dr, unhandle *item){
	meta_fsblock *info = item->dir ? _dreadinfo(item->dhandle_) : _freadinfo(item->fhandle_);
	if(!info){return false;}
	bool match = pattmatch(dr->pattmatcher, info->name);
	mfree(info);
	return match;
}

static bool __dirr_push(dirrunner *dr, dirhandle *handle){
	if(dr->stack_depth == dr->stack_size){
		dr->dir_stack = (dirhandle **)mrealloc(dr->dir_stack, (dr->stack_size ? dr->stack_size * 2 : 8) * sizeof(dirhandle*));
		dr->idx_stack = (uint64_t *)mrealloc(dr->idx_stack, (dr->stack_size ? dr->stack_size * 2 : 8) * sizeof(uint64_t));
		if(!dr->dir_stack || !dr->idx_stack){return false;}
		dr->stack_size = (dr->stack_size ? dr->stack_size * 2 : 8);
	}
	dr->dir_stack[dr->stack_depth] = handle;
	dr->idx_stack[dr->stack_depth] = 0x00;
	dr->stack_depth++;
	return true;
}

static dirhandle *__dirr_pop(dirrunner *dr){
	if(dr->stack_depth == 0x00){return NULL;}
	dr->stack_depth--;
	dirhandle *out = dr->dir_stack[dr->stack_depth];
	dr->dir_stack[dr->stack_depth] = NULL;
	return out;
}

void __dirr_free(dirrunner *dr){
	if(!dr){return;}
	for(uint64_t cc = 0x00; cc < dr->stack_depth; ++cc){if(dr->dir_stack[cc]){if(cc > 0x00){fuloaddir(dr->dir_stack[cc]);}}}
	mfree(dr->dir_stack);
	mfree(dr->idx_stack);
	mfree(dr);
}

unhandle *__dirr(dirrunner *dr){
	if(!dr || dr->stack_depth == 0x00){return NULL;}
	while(dr->stack_depth > 0x00){
		uint64_t top = dr->stack_depth - 1;
		dirhandle *current = dr->dir_stack[top];
		uint64_t idx = dr->idx_stack[top];
		unhandle *item = __fdirlist(current, &idx);
		dr->idx_stack[top] = idx;
		if(!item){
			if(top > 0x00){fuloaddir(current);}
			__dirr_pop(dr);
			continue;
		}
		if(!item->dhandle_){
			if(top > 0x00){fuloaddir(current);}
			__dirr_pop(dr);
			continue;
		}
		if(!item->dhandle_->file){
			if(top > 0x00){fuloaddir(current);}
			__dirr_pop(dr);
			continue;
		}

		bool matches = __dirr_matches(dr, item);
		if(item->dir){
			if(!__dirr_push(dr, item->dhandle_)){
				mfree(item);
				return NULL;
			}
		}
		if(matches){return item;}
		mfree(item);
	}
	return NULL;
}

void __fprint_info(meta_fsblock *finfo){
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, 
		"\nFile Info:"
		"\n\tSignature: %s"
		"\n\tVersion: %z"
		"\n\tfCode: %0z:%0z"
		"\n\tAttributes:"
		"\n\t\tIs Directory: [%s]"
		"\n\t\tIs File: [%s]"
		"\n\t\tIs Readonly: [%s]"
		"\n\tName: %s"
		"\n\tAccess Time: %z:%z:%z"
		"\n\tWrite Time: %z:%z:%z"
		"\n\tAccess Date: %z"
		"\n\tWrite Date: %z",
		finfo->fsig, finfo->headerversion, (uint64_t)finfo->f.fcodelow, finfo->f.fcodehigh,
		(__check(finfo->f.attributes, __fsdirectory)? "true": "false"), (__check(finfo->f.attributes, __fsfile) ? "true": "false"), 
		(__check(finfo->f.attributes, __fsreadonly)? "true": "false"), finfo->name, 
		(uint64_t)(__safediv(finfo->accesstime, 3600)), 
		(uint64_t)(__safediv((finfo->accesstime % 3600), 60)),
		(uint64_t)(finfo->accesstime % 60), 
		(uint64_t)(__safediv(finfo->writetime, 3600)), 
		(uint64_t)(__safediv((finfo->writetime % 3600), 60)),
		(uint64_t)(finfo->writetime % 60), 
		(uint64_t)finfo->accessdate, (uint64_t)finfo->writedate
	);
}