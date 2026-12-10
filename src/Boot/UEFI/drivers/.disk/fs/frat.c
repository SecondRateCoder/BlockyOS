#include "src/Boot/UEFI/tools/tools.h"
#include "frat.h"

BOOLEAN strcheck(char *s, char c);

LBA getloc(conf_fsroot *root, fsblock *fb){
	// DEBUGPRINT(L" l: %llu", DATAFIRST(root) + __safediv(((UINT64)fb - (UINT64)root->clusterbuffer.clusterMap), sizeof(fsblock)));
	return DATAFIRST(root) + __safediv(((UINT64)fb - (UINT64)root->clusterbuffer.clusterMap), sizeof(fsblock));
}

BOOLEAN checkdisk(EFI_GUID GUID, EFI_GUID altGUID){
	// DEBUGPRINT(L"\nVerifying Disk GPT");
	bool out = false;
	rawenv re = startup(GUID, altGUID, 0x00, __FS_DEFAULTBLOCKSIZE);
	uint8_t *block = readblocks(re, GPT_LBA, sizeof(DiskGPT_t));
	DiskGPT_t *gpt = (DiskGPT_t *)block;
	DEBUGDO{
		// DEBUGPRINT(
		// 	L"\nGPT Dump:"
		// 	L"\n    Sig: \"%a\""
		// 	L"\n    Rev: %u"
		// 	L"\n    Header-Size: %u"
		// 	L"\n    Header Checksum: %u"
		// 	L"\n    localLBA: %llu"
		// 	L"\n    altLBA: %llu"
		// 	L"\n    firstUsable: %llu"
		// 	L"\n    lastUsable: %llu"
		// 	L"\n    Disk-GUID: ",
		// 	gpt->sig, gpt->rev, gpt->hSize, gpt->hChecksum,
		// 	gpt->localLBA, gpt->alternateLBA, gpt->fUsable, gpt->lUsable
		// );
		// prGUID(gpt->dGUID);
		// DEBUGPRINT(
		// 	L"\n    Partition-Table: %llu"
		// 	L"\n    # of Partition-Entries: %u"
		// 	L"\n    Partition-Entry Size: %u"
		// 	L"\n    Partition-Table Checksum: %u",
		// 	gpt->partEntryLoc, gpt->nPartEntries, gpt->partEntrySize,
		// 	gpt->partArrayChecksum
		// );
	}
	if(!__memcmp(gpt->sig, "EFI PART", 8)){out = TRUE;}else{out = FALSE;}
	__free(block);
	dispose(re);
	// DEBUGPRINT(L"\nGPT Exists? %a", ((out == true)? "TRUE": "FALSE"));
	return out;
}

partdim loadpart(EFI_GUID GUID, EFI_GUID altGUID, GPTeNSTR name){
	char gptname[GPTeNAMELEN + 1];	ZeroMem(gptname, GPTeNAMELEN + 1);
	for(UINT8 cc = 0x00; cc < GPTeNAMELEN; ++cc){gptname[cc] = (name[cc] & 0xFF);}
		// DEBUGPRINT(L"\n[%s:%u]  >>  Loading Partition:    %a", (L"" __FILE__), __LINE__, gptname);
	if(checkdisk(GUID, altGUID)){
		rawenv re = startup(GUID, altGUID, 0x00, __FS_DEFAULTBLOCKSIZE);
		DiskGPT_t *gpt = (DiskGPT_t *)readblocks(re, GPT_LBA, sizeof(DiskGPT_t));
		DiskGPTPartitionD_t *ge = (DiskGPTPartitionD_t *)readblocks(re, gpt->partEntryLoc, gpt->nPartEntries * sizeof(DiskGPTPartitionD_t));
		dispose(re);
		for(UINT32 i = 0x00; i < gpt->nPartEntries; i++){
			if(!__memcmp(name, ge[i].name, GPTeNAMESIZE)){
				partdim out = {.base = ge[i].sLBA, .high = ge[i].eLBA};
				__free(gpt);
				__free(ge);
				// DEBUGPRINT(L"\n[%s:%u]  >>  Found Partition: %llu:%llu", (L"" __FILE__), __LINE__, out.base, out.high);
				return out;
			}
		}
		__free(gpt);
		__free(ge);
	}
	// DEBUGPRINT(L"\n[%s:%u]  >>  Found No Partition named: %a", (L"" __FILE__), __LINE__, gptname);
	return (partdim){0x00, 0x00};
}

void formatpart(
	EFI_GUID GUID, EFI_GUID altGUID, 
	GPTeNSTR name, 
	UINT32 confBlockSize, UINT32 confLogSectors, 
	UINT32 verMAJOR, UINT32 verMINOR
){
	DEBUGDO{
		char gptname[GPTeNAMELEN + 1];	ZeroMem(gptname, GPTeNAMELEN + 1);
		for(UINT8 cc = 0x00; cc < GPTeNAMELEN; ++cc){gptname[cc] = (name[cc] & 0xFF);}
		// DEBUGPRINT(L"\n[%s:%u]  >>  Formatting Partition:    %a", (L"" __FILE__), __LINE__, gptname);
	}
	partdim part = loadpart(GUID, altGUID, name);
	if(!part.high){return;}
	rawenv re = startup(GUID, altGUID, part.base, confBlockSize);
	DEBUGPRINT(
		L"\n[%s:%u]  >>  Format Target: %llu:%llu -> %llu LBAs"
		L"\n    Version-Code: [%u:%u]"
		L"\n    Configured Block-Size: %u"
		L"\n    Configured Cluster-Size: %u"
		L"\n    Configured # of Log-Sectors: %u"
		L"\n    Configured Log-Size: %u",
		((L"" __FILE__)), __LINE__, 
		part.base, part.high, part.high - part.base, 
		verMAJOR, verMINOR, confBlockSize, 
		CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize), 
		confLogSectors, confLogSectors * sizeof(fslogitem)
	);

	// Root-Block
	void *block = __calloc(confLogSectors, confBlockSize);
	// ZeroMem(block, confBlockSize * confLogSectors);
	fsroot *fr = block;
	*fr = (fsroot){
		.confLogSectors = confLogSectors,
		.confBlockSize = confBlockSize,
		.confClusterSize = CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize),
		.verCode = MAKEVERSION(verMAJOR, verMINOR), .extension = {
			.ExtensionEnabled = false, .ExtensionTable = UINT64_MAX, 
			.MinimumExtensionSupport = UINT32_MAX, .TotalExtensions = UINT64_MIN
		}
	};
	// Write FSROOT
	__memcpy(fr->signature, FRATSIG, sizeof(FRATSIG));
	writeblocks(re, block, part.base + FRATROOTOFFSET, sizeof(fsroot));

	// Log-Block
	__memset(block, 0x00, confBlockSize * confLogSectors);
	writeblocks(re, block, part.base + LOGBLOCKOFFSET, confBlockSize * confLogSectors);

	// Cluster-Map
	__free(block);
	block = __realloc(block, confBlockSize * confLogSectors, CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize) * confBlockSize);
	// __memset(block, 0x00, CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize) * confBlockSize);
	writeblocks(re, block, part.base + (CLUSTERMAPOFFSET(confLogSectors) * confBlockSize), 
		CLUSTERMAPSECTORS_CALC(part.base, part.high, confLogSectors, confBlockSize) * confBlockSize);
	__free(block);
	dispose(re);
	// DEBUGPRINT(L"\n[%s:%u]  >>  Formatted Partition", (L"" __FILE__), __LINE__);
}

partdim queryparttablefs(DiskGPT_t *gpt, rawenv re){
	// DEBUGPRINT(L"\n[%s:%u]  >>  Querying Part Table", (L"" __FILE__), __LINE__);
	// Query all Partitions for the FileSystem.
	DiskGPTPartitionD_t *ge = (DiskGPTPartitionD_t *)readblocks(re, gpt->partEntryLoc, gpt->nPartEntries * sizeof(DiskGPTPartitionD_t));
	for(UINT32 i = 0x00; i < gpt->nPartEntries; i++){
		char gptname[GPTeNAMELEN + 1];	ZeroMem(gptname, GPTeNAMELEN + 1);
		for(UINT8 cc = 0x00; cc < GPTeNAMELEN; ++cc){gptname[cc] = (ge[i].name[cc] & 0xFF);}
		// DEBUGPRINT(L"\n[%s:%u]  >>  GPT-Entry: %a{%llu:%llu -> %llu}", (L"" __FILE__), __LINE__, gptname, ge[i].sLBA, ge[i].eLBA, ge[i].eLBA - ge[i].sLBA);
		if(queryfs(re, ge[i].sLBA)){
			partdim out = {.base = ge[i].sLBA, .high = ge[i].eLBA};
			__free(ge);
			return out;
		}
	}
	__free(ge);
	return (partdim){0x00, 0x00};
}

BOOLEAN queryfs(rawenv re, LBA partbase){
	// DEBUGPRINT(L"\n[%s:%u]  >>  Querying FS at %llu", (L"" __FILE__), __LINE__, partbase);
	// Check that a FileSystem exists at the bytebase.
	BOOLEAN out = 0x00;
	fsroot *fr = (fsroot *)readblocks(re, partbase + FRATROOTOFFSET, sizeof(fsroot));
	// DEBUGPRINT(
	// 	L"\nFS-Root Blob:"
	// 	L"\n    Version: [%u:%u]"
	// 	L"\n    Sig: %.16a"
	// 	L"\n    Configured Log Sectors: %u"
	// 	L"\n    Configured Block Size: %u"
	// 	L"\n    Configured Cluster-Map Size: %u",
	// 	fr->verCode[0x00], fr->verCode[1], 
	// 	fr->signature, fr->confLogSectors, 
	// 	fr->confBlockSize, fr->confClusterSize
	// );
	if(!__memcmp(fr->signature, FRATSIG, sizeof(FRATSIG))){
		DEBUGPRINT(
			L"\n[%s:%u]  >>  FS Found at [%llu]:"
			L"\n	Version-Code: [%u:%u]"
			L"\n	Configured Block-Size: %u"
			L"\n	Configured Cluster-Size: %u"
			L"\n	Configured # of Log-Sectors: %u"
			L"\n	Configured Log-Size: %u", 
			(L"" __FILE__), __LINE__, partbase, fr->verCode[0x00], fr->verCode[1], 
			fr->confBlockSize, fr->confClusterSize, fr->confLogSectors, fr->confLogSectors * sizeof(fslogitem)
		);
		out = TRUE;
	}else{out = FALSE;}
	__free(fr);
	return out;
}

conf_fsroot *fmount(EFI_GUID GUID, EFI_GUID altGUID){
	// DEBUGDO{DEBUGPRINT(L"\n[%s:%u]  >>  Mounting FS Root: [", (L"" __FILE__), __LINE__);	prGUID(GUID);	Print(L"]    [");	prGUID(altGUID);	Print(L"]");}
	partdim partition;
	if(checkdisk(GUID, altGUID)){
		// Get the LBA Info for a Partition
		rawenv re = startup(GUID, altGUID, 0x00, __FS_DEFAULTBLOCKSIZE);
		void *block = readblocks(re, GPT_LBA, sizeof(DiskGPT_t));
		DiskGPT_t *gpt = (DiskGPT_t *)block;
		if((partition = queryparttablefs(gpt, re)).high){__free(gpt);}else{__free(gpt);    return NULL;}
		DEBUGPRINT(L"\n[%s:%u]  >>  Found Formatted Partition: %llu:%llu -> %llu", 
			(L"" __FILE__),__LINE__, partition.base, partition.high, partition.high - partition.base);
		// Generate the fsroot
		re->Partition = partition.base;
		fsroot *fsroot_ = (fsroot *)readblocks(re, partition.base + FRATROOTOFFSET, sizeof(fsroot));
		setblocksize(re, fsroot_->confBlockSize);
		conf_fsroot *largeroot = __calloc(1, sizeof(conf_fsroot));
		*largeroot = (conf_fsroot){
			.re = re, .loc = partition.base, 
			.root = fsroot_, .lastClusterAlloc = 0x00, 
			.logblocks = {
				.logBlock = readblocks(re, partition.base + LOGBLOCKOFFSET, fsroot_->confBlockSize * fsroot_->confLogSectors), 
				.nLogSectors = fsroot_->confLogSectors
			},
			.clusterbuffer = {
				.nClusterSectors = __safediv(fsroot_->confClusterSize, fsroot_->confBlockSize), 
				.clusterSize = fsroot_->confClusterSize, 
				.nClusterItems = __safediv(fsroot_->confClusterSize, sizeof(fsblock)), 
				.clusterMap = readblocks(re, partition.base + (CLUSTERMAPOFFSET(fsroot_->confLogSectors) * fsroot_->confBlockSize), fsroot_->confClusterSize)
			}, .GUID = GUID, .altGUID = altGUID
		};
		DEBUGPRINT(L"\nroot:\t{.root: {.CBS: %llu, .CCS: %llu, .CLS: %llu, .Ext: {.EN: %llu, .Tab: 0x%llu, .Min: %llu, .Total: %llu}, .Sig: \"%c%c%c%c%c%c%c%c%c%c%c%c%c%c%c%c\", .Ver: %llu, .Loc: %llu}}\n\n", 
			(uint64_t)largeroot->root->confBlockSize, (uint64_t)largeroot->root->confClusterSize, (uint64_t)largeroot->root->confLogSectors, (uint64_t)largeroot->root->extension.ExtensionEnabled, 
			(uint64_t)largeroot->root->extension.ExtensionTable, (uint64_t)largeroot->root->extension.MinimumExtensionSupport, (uint64_t)largeroot->root->extension.TotalExtensions, 
			(uint64_t)largeroot->root->signature[0], (uint64_t)largeroot->root->signature[1], (uint64_t)largeroot->root->signature[2], (uint64_t)largeroot->root->signature[3], 
			(uint64_t)largeroot->root->signature[4], (uint64_t)largeroot->root->signature[5], (uint64_t)largeroot->root->signature[6], (uint64_t)largeroot->root->signature[7], 
			(uint64_t)largeroot->root->signature[8], (uint64_t)largeroot->root->signature[9], (uint64_t)largeroot->root->signature[10], (uint64_t)largeroot->root->signature[11], 
			(uint64_t)largeroot->root->signature[12], (uint64_t)largeroot->root->signature[13], (uint64_t)largeroot->root->signature[14], (uint64_t)largeroot->root->signature[15], 
			(uint64_t)largeroot->root->verCode, (uint64_t)largeroot->loc);
		return largeroot;
	}
	return NULL;
}

fsblock *allocatecluster(conf_fsroot *root){
	for(UINT64 i = root->lastClusterAlloc; i < root->clusterbuffer.nClusterItems; ++i){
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
	fb->fcodelow = 0x00;	fb->fcodehigh = 0x00;
}
void __ffremoveh(conf_fsroot *root, UINT64 hash[2]){
	hash[1] &= FCODEHASHMASK;
	fsblock *fb = __ffindh(root, hash);
	fb->fcodehigh = 0x00;	fb->fcodelow = 0x00;
}

void __ffremovel(conf_fsroot *root, char *path){return __ffremovelh(root, __getfcode(path));}

void __ffremovelh(conf_fsroot *root, UINT64 hash[2]){
	hash[1] &= FCODEHASHMASK;
	for(UINT64 cc = 0x00; cc < root->clusterbuffer.nClusterItems; ++cc){
		if(root->clusterbuffer.clusterMap[cc].fcodelow == hash[0x00] && root->clusterbuffer.clusterMap[cc].fcodehigh == hash[1]){
			root->clusterbuffer.clusterMap[cc].fcodehigh = 0x00;	root->clusterbuffer.clusterMap[cc].fcodelow = 0x00;}
	}
}

void __fcreate(conf_fsroot *root, char *path, char *flags){
	DEBUGPRINT(L"\nCreating File at: ./%a", path);
	if(__ffind(root, path)){if(strcheck(flags, 'F')){__ffremove(root, path);}else{return;}}
	fsblock *fb = allocatecluster(root);
	if(fb){
		if(strcheck(flags, 'P')){fb->attributes |= __fsproxy;}else{
			if(strcheck(flags, 'd')){fb->attributes |= __fsdirectory;}
			if(strcheck(flags, 'f') && !flagcheck(fb->attributes, __fsdirectory)){fb->attributes |= __fsfile;}
			if(strcheck(flags, 'r')){fb->attributes |= __fsreadonly;}
		}
		fb->attributes |= __fsmetadatacluster;
		UINT64 *temp = __getfcode(path);
		fb->fcodelow = temp[0];
		fb->fcodehigh = temp[1] & FCODEHASHMASK;
		DEBUGPRINT(L"\n\tFcode: [%llu:%llu]", fb->fcodelow, fb->fcodehigh);
		fb->index = 0x00;
		dirhandle *dhandle = __fgetparent(root, path);
		if(dhandle && (dhandle->file->fcodelow != fb->fcodelow && dhandle->file->fcodehigh != fb->fcodehigh)){
			__fdiradd(dhandle, fb);
			fuloaddir(dhandle);
		}
		char *_path = __calloc(1, __strlen(path) + 2);
		*_path = '\\';
		__memcpy(_path + 1, path, __strlen(path) + 1);
		__finit(root, fb, _path);
	}
}

fsblock *__faddr(conf_fsroot *root, fsblock *family){
	// DEBUGPRINT(L"\nAdding FS Table Entry: [%llu:%llu], Type: %a", family->fcodelow, family->fcodehigh, (flagcheck(family->attributes, __fsdirectory)? "DIRECTORY": "FILE"));
	fsblock *fb = allocatecluster(root);
	if(fb){
		fb->index = 0x00;
		for(UINT64 i = 0x00; i < root->clusterbuffer.nClusterItems; ++i){
			if(root->clusterbuffer.clusterMap[i].fcodelow == family->fcodelow && 
				root->clusterbuffer.clusterMap[i].fcodehigh == family->fcodehigh){fb->index++;}
		}
		fb->attributes = family->attributes;
		fb->fcodelow = family->fcodelow;	fb->fcodehigh = family->fcodehigh;
		flagunset(fb->attributes, __fsmetadatacluster);
		// Clear Block
		void *bl0 = __calloc(1, root->root->confBlockSize);
		__memset(bl0, 0x00, root->root->confBlockSize);
		LBA loc = getloc(root, fb);
		// DEBUGPRINT(L"\n\tWriting 0x00-Block: %llu", loc);
		writeblocks(root->re, bl0, loc, root->root->confBlockSize);
		__free(bl0);
	}
	return fb;
}

void __finit(conf_fsroot *root, fsblock *fb, char *path){
	DEBUGPRINT(L"\nInitialising File MetaData: ./%a", path);
	LBA loc = getloc(root, fb);
	meta_fsblock *metadata = (meta_fsblock *)__calloc(1, root->root->confBlockSize);
	EFI_TIME time;
	if(EFI_ERROR(gRT->GetTime(&time, NULL))){time = (EFI_TIME){0x00};}
	char *name = NULL;
	for(UINT64 i = strlena(path); i > 0; i--){
		if(i > GPTeNAMELEN){path[i] = '\0';}else{
			if(path[i] == PATHnoSEP || path[i] == PATHSEP){name = path + i++;	break;}else 
			if(!isascii(path[i])){path[i] = 0x00;}
		}
	}
	if(!name){name = path;}
	*metadata = (meta_fsblock){
		.accessdate = time.Year,
		.writedate = 0x00,
		.accesstime = (time.Hour * 3600) + (time.Minute * 60) + time.Second,
		.writetime = 0x00,
		.f = {
			.attributes = fb->attributes,
			.fcodelow = flagcheck(fb->attributes, __fsproxy) ? 0x00 : fb->fcodelow,
			.fcodehigh = flagcheck(fb->attributes, __fsproxy) ? 0x00 : fb->fcodehigh
		}
	};
	__memcpy(metadata->fsig, FRATBLOCKSIG, 8);
	flagunset(metadata->f.attributes, __fsmetadatacluster);
	__memset(metadata->name, 0x00, GPTeNAMELEN);
	__memcpy(metadata->name, name, __strlen(name));
	writeblocks(root->re, metadata, loc, sizeof(meta_fsblock));
}


fsblock *__ffindhi(conf_fsroot *root, UINT64 hash[2], UINT64 index){
	hash[1] &= FCODEHASHMASK;
	for(UINT64 cc = 0x00; cc < root->clusterbuffer.nClusterItems; ++cc){
		if(root->clusterbuffer.clusterMap[cc].fcodelow == hash[0] && 
			root->clusterbuffer.clusterMap[cc].fcodehigh == hash[1] && 
			root->clusterbuffer.clusterMap[cc].index == index
		){return root->clusterbuffer.clusterMap + cc;}
	}
	return NULL;
}

fsblock *__ffindh(conf_fsroot *root, UINT64 hash[2]){return __ffindhi(root, hash, 0);}

fsblock *__ffindi(conf_fsroot *root, char *path, UINT64 index){return __ffindhi(root, __getfcode(path), index);}

fsblock *__ffind(conf_fsroot *root, char *path){return __ffindi(root, path, 0);}

void *__fread1(conf_fsroot *root, fsblock *fb, UINT64 *index){
	LBA loc = 0x00;
	if((*index) != fb->index){
		fsblock *fb_ = __ffindhi(root, (UINT64[2]){fb->fcodelow, fb->fcodehigh}, (*index));
		if(fb_ == NULL){return NULL;}else{
			while(flagcheck(fb_->attributes, __fsextensionallocatedcluster)){
				fb_ = __ffindhi(root, (UINT64[2]){fb->fcodelow, fb->fcodehigh}, (*index));
				(*index)++;
			}
		}
		loc = getloc(root, fb_);
	}else{loc = getloc(root, fb);}
	// DEBUGPRINT(L"\nReading File Block at %llu, Item: %llu.    Root: [%llu:%llu]", loc, (*index), fb->fcodelow, fb->fcodehigh);
	void *out = readblocks(root->re, loc, root->root->confBlockSize);
	return out;
}

void __fpush1(conf_fsroot *root, fsblock *fb, UINT64 *i, void *buffer){
	LBA loc = 0x00;
	if((*i) != fb->index){
		fsblock *fb_ = __ffindhi(root, (UINT64[2]){fb->fcodelow, fb->fcodehigh}, (*i));
		if((fb_ = __ffindhi(root, (UINT64[2]){fb->fcodelow, fb->fcodehigh}, (*i))) == NULL){
			fb_ = __faddr(root, fb);
			if(fb_){loc = getloc(root, fb_);
			}else{return;}
		}else{
			while(fb_ && flagcheck(fb_->attributes, __fsextensionallocatedcluster)){
				fb_ = __ffindhi(root, (UINT64[2]){fb->fcodelow, fb->fcodehigh}, *i);
				(*i)++;
			}
			if(!fb_){
				fb_ = __faddr(root, fb);
				if(fb_){loc = getloc(root, fb_);
				}else{return;}
			}
			loc = getloc(root, fb_);
		}
	}else{
		if(flagcheck(fb->attributes, __fsmetadatacluster)){
			// Reject the Write
			DEBUGPRINT(L"\nError: Attempted Write to Protected Metadata Cluster", 0);
			return;
		}else{loc = getloc(root, fb);}
		
	}
	// DEBUGPRINT(L"\nWriting File Block at %llu, Item: %llu.\tRoot: [%llu:%llu]", loc, i, fb->fcodelow, fb->fcodehigh);
	writeblocks(root->re, buffer, loc, root->root->confBlockSize);
}

dirhandle *floadhdir(conf_fsroot *root, char *path, char *args){
	DEBUGPRINT(L"\nMounting Dir [%a] with Args: \"%a\"", path, args);
	dirhandle *out = __calloc(1, sizeof(dirhandle));
	*out = (dirhandle){
		.root = root,
		.path = __strdup(path),
		.file = __ffind(root, path),
		.dirarray = NULL
	};
	DEBUGPRINT(L"\nOpening Directory %a[%llu:%llu]", path, out->file->fcodelow, out->file->fcodehigh);
	if(!out->file && strcheck(args, 'c')){
		__fcreate(root, path, args);
		out->file = __ffind(root, path);
		if(!out->file){return NULL;}
	}
	if(flagcheck(out->file->attributes, __fsdirectory)){__fdirrefresh(out);
	}else{
		__free(out->path);
		__free(out);
		return NULL;
	}
	return out;
}

void fuloaddir(dirhandle *handle){
	DEBUGPRINT(L"\nUn-Mounting Directory [%a]", handle->path);
	// Flush root
	writeblocks(handle->root->re, handle->root->root, handle->root->loc, sizeof(fsroot));
	// Flush cluster Array/Buffer
	writeblocks(handle->root->re, handle->root->clusterbuffer.clusterMap, 
		handle->root->loc + (CLUSTERMAPOFFSET(handle->root->logblocks.nLogSectors) * handle->root->root->confBlockSize), 
		handle->root->clusterbuffer.clusterSize);
	// Flush Entries
	UINT64 entry = 0x00;
	fsblock *f = NULL;
	do{
		f = __ffindhi(handle->root, (UINT64[2]){handle->file->fcodelow, handle->file->fcodehigh}, entry + 1);
		if(f){writeblocks(
			handle->root->re, ((void *)handle->dirarray) + (handle->root->root->confBlockSize * entry), 
			getloc(handle->root, f), handle->root->root->confBlockSize);
		}
		entry++;
	}while(f);
	__free(handle->dirarray);
	__free(handle->path);
	__free(handle);
}

void fuloadroot(conf_fsroot *fr){
	writeblocks(fr->re, fr->root, fr->loc, sizeof(fsroot));
	// Flush cluster Array/Buffer
	writeblocks(fr->re, fr->clusterbuffer.clusterMap, fr->loc + (CLUSTERMAPOFFSET(fr->logblocks.nLogSectors) * fr->root->confBlockSize), fr->clusterbuffer.clusterSize);
	dispose(fr->re);
	__free(fr->root);
	__free(fr->logblocks.logBlock);
	__free(fr->clusterbuffer.clusterMap);
}

void __fdirrefresh(dirhandle *handle){
	DEBUGPRINT(L"\nRefreshing Dir %a", handle->path);
	UINT64 blockprogress = 0x00;
	BOOLEAN exit_ = FALSE;
	do{
		// Find the associated Clusters/Blocks
		fsblock *fb = __ffindi(handle->root, handle->path, blockprogress + 1);
		if(fb){
			// Read off the Block 
			handle->dirarray = __realloc(handle->dirarray, handle->loadedblocks * getblocksize(handle->root->re), getblocksize(handle->root->re) * (blockprogress + 1));
			void *temp = readblocks(handle->root->re, getloc(handle->root, fb), handle->root->root->confBlockSize);
			__memcpy((void *)handle->dirarray + (getblocksize(handle->root->re) * blockprogress), temp, getblocksize(handle->root->re));
			__free(temp);
			for(UINT64 cc = 0x00; cc < __safediv(getblocksize(handle->root->re), sizeof(diritem)); ++cc){if(handle->dirarray[cc].local == 0x00){exit_ = TRUE;	break;}}
			blockprogress++;
		}else if(!fb){exit_ = TRUE;}
	}while(!exit_);
	handle->loadedblocks = blockprogress;
}

fhandle *floadh(conf_fsroot *root, char *path, char *args){
	DEBUGPRINT(L"\nMounting File [%a] with \"%a\"", path, args);
	// UINT64 proxyhash = 0x00;
	if(strcheck(args, 'c')){__fcreate(root, path, args);}
	// if(strcheck(args, 'P')){
	// 	conf_fsblock *finfo = __freadinfo(root, __ffind(root, path));
	// 	if(!strcheck(args, 'R')){
	// 		if(finfo->fcode){return floadh(root, path, args);}
	// 	}
	// }
	fsblock *fb = __ffind(root, path);
	DEBUGPRINT(L"\nOpening File %a[%llu:%llu]", path, fb->fcodelow, fb->fcodehigh);
	if(!fb){return NULL;}
	fhandle *out = __calloc(1, sizeof(fhandle));
	*out = (fhandle){
		.file = fb,
		.root = root,
		.path = __strdup(path),
		.progress = root->root->confBlockSize	// Avoid Metadata Block
	};
	return out;
}

void fuloadh(fhandle *handle){
	DEBUGPRINT(L"\nUn-Mounting File [%llu:%llu]", handle->file->fcodelow, handle->file->fcodehigh);
	// Flush root
	writeblocks(handle->root->re, handle->root->root, handle->root->loc, sizeof(fsroot));
	// Flush cluster Array/Buffer
	writeblocks(handle->root->re, handle->root->clusterbuffer.clusterMap, 
		handle->root->loc + (CLUSTERMAPOFFSET(handle->root->logblocks.nLogSectors) * handle->root->root->confBlockSize), 
		handle->root->clusterbuffer.clusterSize);
	__free(handle->path);
	__free(handle);
}


meta_fsblock *__freadinfo(conf_fsroot *root, fsblock *fb){
	LBA loc = getloc(root, fb);
	// DEBUGPRINT(L"\nReading File Info");
	void *out = readblocks(root->re, loc, sizeof(meta_fsblock));
	return out;
}

void __fupdatetstamp(conf_fsroot *root, fsblock *file, BOOLEAN wt){
	meta_fsblock *finfo = __freadinfo(root, file);//	__fprint_info(finfo);
	LBA loc = getloc(root, file);
	EFI_TIME time;
	if(!EFI_ERROR(uefi_call_wrapper(gRT->GetTime, 0x00, &time, NULL))){
		if(wt){
			finfo->writetime = (time.Hour * 3600) + (time.Minute * 60) + time.Second;
			finfo->writedate = time.Day;
		}
		finfo->accesstime = (time.Hour * 3600) + (time.Minute * 60) + time.Second;
		finfo->accessdate = time.Day;
		// DEBUGPRINT(L"\nWriting Time Stamp");
		writeblocks(root->re, finfo, loc, sizeof(meta_fsblock));
	}
}

UINT64 __fsize(fhandle *fh){
	UINT64 size = 0x00;
	UINT32 cc = 0;
	while(__ffindhi(fh->root, (uint64_t[2]){fh->file->fcodelow, fh->file->fcodehigh}, cc)){size += fh->root->root->confBlockSize;	cc++;}
	return size;
}
UINT64 __dsize(dirhandle *dh){
	UINT64 size = 0x00;
	for(UINT64 cc = 0x00; cc < __safediv((dh->loadedblocks * dh->root->root->confBlockSize), sizeof(diritem)); ++cc){
		size += (((dh->dirarray + cc)->local) ? dh->root->root->confBlockSize: 0x00);}
	DEBUGPRINT(L"\nDirectory Size %llu", size);
	return size;
}

meta_fsblock *_dreadinfo(dirhandle *handle){return __freadinfo(handle->root, handle->file);}
meta_fsblock *_freadinfo(fhandle *handle){return __freadinfo(handle->root, handle->file);}

void _fseeko(fhandle *handle, INT64 progress){
	if(!handle){return;}
	if(progress < 0){
		UINT64 minProgress = handle->root->root->confBlockSize;
		UINT64 distance = (UINT64)(-(progress + 1)) + 1;
		if(handle->progress <= minProgress || distance >= handle->progress - minProgress){
			handle->progress = minProgress;
		}else{handle->progress -= distance;}
	}else if((UINT64)progress > UINT64_MAX - handle->progress){
		handle->progress = UINT64_MAX;
	}else{handle->progress += (UINT64)progress;}
}
void _fseek(fhandle *handle, UINT64 progress){
	if(!handle){return;}
	UINT64 minProgress = handle->root->root->confBlockSize;
	handle->progress = progress > UINT64_MAX - minProgress ? UINT64_MAX : minProgress + progress;
}

UINT64 _fwrite(fhandle *handle, UINT64 nbytes, const void *data){
    if(!handle || !data || !nbytes){
		// DEBUGPRINT(L"\nIncompatible Arguments\t[%llu:%llu:%llu]", handle, nbytes, data);
		return nbytes;
	}else{/*DEBUGPRINT(L"\nWriting %p of %llu bytes", data, nbytes);*/}
    UINT64 blkSize = handle->root->root->confBlockSize, 
			pos = handle->progress, 
			left = nbytes, 
			written = 0x00;
    __fupdatetstamp(handle->root, handle->file, TRUE);
    if(flagcheck((__ffindh(handle->root, (UINT64[2]){handle->file->fcodelow, handle->file->fcodehigh}))->attributes, __fsreadonly)){return 0x00;}
    while(left > 0x00){
        UINT64 blkIndex   = __safediv(pos, blkSize);
        UINT64  blkOffset  = (UINT64)(pos % blkSize);
        UINT64  chunk      = blkSize - blkOffset;
        if(chunk > left){chunk = left;}
		if(chunk < blkSize){
			void *blk = __fread1(handle->root, handle->file, &blkIndex);
			if(!blk){
				blk = __calloc(1, blkSize);
				if(!blk){break;}
			}
			__safecopy(blk + blkOffset, (void *)data + written, chunk);
			__fpush1(handle->root, handle->file, &blkIndex, blk);
			__free(blk);
		}else{__fpush1(handle->root, handle->file, &blkIndex, (void *)data + written);}
        written += chunk;
        pos += chunk;
        left -= chunk;
		// DEBUGPRINT(L"\nWriting Block");
    }
    handle->progress = pos;
    return (nbytes - left);
}
UINT64 _fread(fhandle *h, UINT64 nbytes, void **dataout){
	if(((h->progress - h->root->root->confBlockSize) + nbytes) > __fsize(h)){
		// DEBUGPRINT(L"\nIncompatible Arguments\t[%llu:%llu:%llu]\n\t\t[%llu:%llu]", 
			// h, nbytes, dataout, (UINT64)((h->progress - h->root->root->confBlockSize) + nbytes), __fsize(h));
		return nbytes;
	}else{/*DEBUGPRINT(L"\nReading %llu bytes to %p", nbytes, dataout);*/}
    UINT32 bsize = h->root->root->confBlockSize;
    UINT64 progress = h->progress, 
			remaining = nbytes, 
			written = 0x00;

	__fupdatetstamp(h->root, h->file, false);

    void *out = __calloc(1, nbytes);
    if(!out){return 0x00;}
    while(remaining > 0x00){
        UINT64 block_index = __safediv(progress, bsize), 
				offset      = progress % bsize, 
				chunk = bsize - offset;

        void *blk = __fread1(h->root, h->file, &block_index);
        if(!blk){break;}
        if(chunk > remaining){chunk = remaining;}

        __memcpy(out + written, blk + offset, chunk);
        __free(blk);
        written  += chunk;
        progress += chunk;
        remaining -= chunk;
		// DEBUGPRINT(L"\nReading Block");
    }
    h->progress = progress;
    *dataout = out;
    return (nbytes - remaining);
}

dirhandle *__fgetparent(conf_fsroot *root, char *path){
	UINT32 cc = __strlen(path);
	char *dup = __strdup(path);
	while(dup[cc] == PATHnoSEP || dup[cc] == PATHSEP){cc--;}
	for(; cc > 0x00; --cc){if(dup[cc] == PATHSEP || dup[cc] == PATHnoSEP){dup[cc] = '\0';	break;}}
	if(cc == 0x00){return NULL;}
	dirhandle *out = floadhdir(root, dup, "dc");
	__free(dup);
	return out;
}

void __fdiradd(dirhandle *dir, fsblock *fb){
	DEBUGPRINT(L"\nAdding Entry:[%llu:%llu] to Dir [%a:[%llu:%llu]]", fb->fcodelow, fb->fcodehigh, dir->path, dir->file->fcodelow, dir->file->fcodehigh);
	do{
		__fdirrefresh(dir);
		UINT32 cc = 0x00;
		if(dir->dirarray){
			do{
				if(!(dir->dirarray[cc].f.fcodelow) && !(dir->dirarray[cc].f.fcodehigh)){
					dir->dirarray[cc].f.attributes = fb->attributes;
					dir->dirarray[cc].f.fcodehigh = fb->fcodehigh;
					dir->dirarray[cc].f.fcodelow = fb->fcodelow;
					dir->dirarray[cc].local = 0x00;
					return;
				}else if(dir->dirarray[cc].f.fcodehigh == fb->fcodehigh && dir->dirarray[cc].f.fcodelow == fb->fcodelow){
					dir->dirarray[cc].f.attributes = fb->attributes;
					return;
				}else{dir->dirarray[cc].local++;}
				cc++;
			}while(dir->dirarray[cc == 0x00? cc: (cc - 1)].local);
		}
		__faddr(dir->root, dir->file);
	}while(TRUE);
}

BOOLEAN __ftest(fhandle *h){
	DEBUGPRINT(L"\nPerforming File Test. Code: [%llu:%llu]", h->file->fcodelow, h->file->fcodehigh);
	BOOLEAN out = TRUE;
	void *_block = __calloc(1, h->root->root->confBlockSize);
	trng__(_block, h->root->root->confBlockSize);
	_fseek(h, 1);
	_fwrite(h, h->root->root->confBlockSize, _block);
	_fseeko(h, -1);
	void *__block = NULL;
	_fread(h, h->root->root->confBlockSize, &__block);
	if(__block){
		Print(L"\n");
		for(UINT64 cc = 0x00; cc < h->root->root->confBlockSize; ++cc){
			if(((uint8_t *)_block)[cc] != ((uint8_t *)__block)[cc]){
				out = FALSE;
				DEBUGPRINT(L"✖ %u:%u  ", ((uint8_t *)_block)[cc], ((uint8_t *)__block)[cc]);
			}else{DEBUGPRINT(L"✔ %u:%u  ", ((uint8_t *)_block)[cc], ((uint8_t *)__block)[cc]);}
		}
	   __free(__block);
	}
	__free(_block);
	return out;
}

unhandle *__fdirlist(dirhandle *dir, UINT64 *index){
	__fdirrefresh(dir);
	if(__safediv(((*index) * sizeof(diritem)), dir->root->root->confBlockSize) < dir->loadedblocks){
		diritem *ditem = dir->dirarray + (*index);
		(*index)++;
		fsblock *fb = __ffindh(dir->root, (UINT64[2]){ditem->f.fcodelow, ditem->f.fcodehigh});
		if((fb && (fb->fcodelow && fb->fcodehigh))){
			meta_fsblock *finfo = __freadinfo(dir->root, fb);
			char *temp = __strdup(dir->path);
			temp = __realloc(temp, __strlen(dir->path), __strlen(temp) + __strlen(finfo->name) + 2);
			__memcpy(temp + __strlen(dir->path) + (*finfo->name != '/'), finfo->name, __strlen(finfo->name) + 1);
			temp[__strlen(dir->path)] = PATHSEP;
			__free(finfo);
			unhandle *out = __calloc(1, sizeof(unhandle));
			if((out->dir = flagcheck(fb->attributes, __fsdirectory))){
				out->dhandle_ = floadhdir(dir->root, temp, "");
			}else{out->fhandle_ = floadh(dir->root, temp, "f");}
			__free(temp);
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
	dirrunner *dr = __calloc(1, sizeof(dirrunner));
	if(!dr){return NULL;}
	dr->dir = handle;
	dr->pattmatcher = patternmatcher;
	dr->stack_size = 8;
	dr->stack_depth = 1;
	dr->dir_stack = __calloc(dr->stack_size, sizeof(dirhandle*));
	dr->idx_stack = __calloc(dr->stack_size, sizeof(UINT64));
	if(!dr->dir_stack || !dr->idx_stack){
		__free(dr->dir_stack);
		__free(dr->idx_stack);
		__free(dr);
		return NULL;
	}
	dr->dir_stack[0x00] = handle;
	dr->idx_stack[0x00] = 0x00;
	return dr;
}

static BOOLEAN __dirr_matches(dirrunner *dr, unhandle *item){
	meta_fsblock *info = item->dir ? _dreadinfo(item->dhandle_) : _freadinfo(item->fhandle_);
	if(!info){return FALSE;}
	BOOLEAN match = __pattmatch(dr->pattmatcher, info->name);
	__free(info);
	return match;
}

static BOOLEAN __dirr_push(dirrunner *dr, dirhandle *handle){
	if(dr->stack_depth == dr->stack_size){
		UINT64 new_size = dr->stack_size ? dr->stack_size * 2 : 8;
		dr->dir_stack = __realloc(dr->dir_stack, dr->stack_size * sizeof(dirhandle *), new_size * sizeof(dirhandle*));
		dr->idx_stack = __realloc(dr->idx_stack, dr->stack_size * sizeof(dirhandle *), new_size * sizeof(UINT64));
		if(!dr->dir_stack || !dr->idx_stack) return FALSE;
		dr->stack_size = new_size;
	}
	dr->dir_stack[dr->stack_depth] = handle;
	dr->idx_stack[dr->stack_depth] = 0x00;
	dr->stack_depth++;
	return TRUE;
}

static dirhandle *__dirr_pop(dirrunner *dr){
	if(dr->stack_depth == 0x00) return NULL;
	dr->stack_depth--;
	dirhandle *out = dr->dir_stack[dr->stack_depth];
	dr->dir_stack[dr->stack_depth] = NULL;
	return out;
}

void __dirr_free(dirrunner *dr){
	if(!dr){return;}
	for(UINT64 cc = 0x00; cc < dr->stack_depth; ++cc){
		if(dr->dir_stack[cc]){if(cc > 0x00){fuloaddir(dr->dir_stack[cc]);}}
	}
	__free(dr->dir_stack);
	__free(dr->idx_stack);
	__free(dr);
}

unhandle *__dirr(dirrunner *dr){
	if(!dr || dr->stack_depth == 0x00){return NULL;}
	while(dr->stack_depth > 0x00){
		UINT64 top = dr->stack_depth - 1;
		dirhandle *current = dr->dir_stack[top];
		UINT64 idx = dr->idx_stack[top];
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

		BOOLEAN matches = __dirr_matches(dr, item);
		if(item->dir){
			if(!__dirr_push(dr, item->dhandle_)){
				__free(item);
				return NULL;
			}
		}
		if(matches){return item;}
		__free(item);
	}

	return NULL;
}

void __fprint_info(meta_fsblock *finfo){
	DEBUGPRINT(
		L"\nFile Info:"
		L"\nSignature: %.8a"
		L"\nVersion: %llu"
		L"\nfCode: [%llu:%llu]"
		L"\nAttributes:"
		L"\n\tIs Directory: [%a]"
		L"\n\tIs File: [%a]"
		L"\n\tIs Readonly: [%a]"
		L"\nName: %a"
		L"\nAccess Time: %u:%u:%u"
		L"\nWrite Time: %u:%u:%u"
		L"\nAccess Date: %u"
		L"\nWrite Date: %u",
		finfo->fsig, finfo->headerversion, (UINT64)finfo->f.fcodelow, finfo->f.fcodehigh,
		(flagcheck(finfo->f.attributes, __fsdirectory) ? "TRUE": "FALSE"), (flagcheck(finfo->f.attributes, __fsfile) ? "TRUE": "FALSE"), 
		(flagcheck(finfo->f.attributes, __fsreadonly) ? "TRUE": "FALSE"), finfo->name, 
		(UINT32)(__safediv(finfo->accesstime, 3600)), 
		(UINT32)(__safediv((finfo->accesstime % 3600), 60)),
		(UINT32)(finfo->accesstime % 60), 
		(UINT32)(__safediv(finfo->writetime, 3600)), 
		(UINT32)(__safediv((finfo->writetime % 3600), 60)),
		(UINT32)(finfo->writetime % 60), 
		finfo->accessdate, finfo->writedate
	);
}