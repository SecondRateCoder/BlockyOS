#include "shell.h"

#include "kernel/services/IO/service.h"
#include "kernel/services/IO/hostfs/controllers/frat/frat.h"

#define FORCE_LOCAL_EXEC
#include "kernel/services/Exec/struct.h"
#include "kernel/services/Exec/pe.h"

#include "kernel/services/Media/service.h"

#include "kernel/services/USB/service.h"
#include "kernel/services/USB/drivers/kbd/kbd.h"

static __linkersection(.bss) ShellObject_t *ObjectList;
static __linkersection(.bss) uint32_t ObjectCount;

static const __linkersection(.rdata) uint32_t TotalCommands;
static __linkersection(.data) ShellCommand_t CommandList[];
ShellCommand_t *GetCmd(char *c);
void *ResolveData(char *alias);
ShellCommandErr_t ParseComamndString(char *line);
ShellCommandCallbackDef(Help);
ShellCommandCallbackDef(ExplicitObjectCreate);
ShellCommandCallbackDef(ObjectCreate);
ShellCommandCallbackDef(ObjectDelete);
ShellCommandCallbackDef(ObjEcho);
ShellCommandCallbackDef(ObjWriteto);
ShellCommandCallbackDef(Fopen);
ShellCommandCallbackDef(FClose);
ShellCommandCallbackDef(FEcho);
ShellCommandCallbackDef(FReadto);


ShellCommand_t *GetCmd(char *c){
	for(uint64_t cc = 0; cc < TotalCommands; ++cc){
		if(!strcmp(CommandList[cc].Command, c)){return CommandList + cc;}
	}
	return NULL;
}

void *ResolveData(char *alias){
	char *dup = strdup(alias);
	while(*dup){
		if(*dup == FormatStart){
			if(!strncmp(dup, ObjectInputFormat, sizeof(ObjectInputFormat) - 1)){
				char *tmp = dup + sizeof(ObjectInputFormat) - 1, *end = tmp + 1;
				if(*tmp == '\"'){while(*end && *end != '\"'){end++;}}
				if(*end == '\"'){*end = 0;
					for(uint64_t cc = 0; cc < ObjectCount; ++cc){
						if(!strcmp(ObjectList[cc].Alias, tmp)){mfree(dup);	return ObjectList[cc].Ptr;}}
				}
			}
		}
		dup++;
	}
	mfree(dup);
	return NULL;
}

ShellCommandErr_t ParseComamndString(char *line){
	_DebugPrintf("\tShell Processing");
	strtok_t *tstate = strtok_i(line, " \"", strtok__ForceSameBorderingDelims);
	char *cmd = strtok_k(tstate);	_DebugPrintf("\n%s", cmd);
	ShellCommand_t *This = GetCmd(cmd);
	if(!This){Err(UINT8_MAX, "\nInvalid Command \"%s\"\tTry writing \"help\"(without the Quotes).", cmd);	return (ShellCommandErr_t){UINT8_MAX, NULL};}
	uint64_t *buffer = (void *)mcalloc(This->ImplementedFlags, sizeof(uint64_t));
	bool *init = (bool *)mcalloc(This->ImplementedFlags, 1);
	for(uint64_t cc = 0; cc < This->ImplementedFlags; ++cc){
		char *tok = strtok_k(tstate);
		if(!strcmp(This->Flags[cc].Name, tok)){
			init[cc] = true;
			switch(This->Flags[cc].Type){
				case StringFlag:	{
					char *tmp = strtok_k(tstate), *_tmp = ResolveData(tmp);
					buffer[cc] = (uint64_t)(_tmp? _tmp: tmp);
					break;
				} case IntegerFlag:	{
					char *tmp = strtok_k(tstate), *_tmp = ResolveData(tmp);
					buffer[cc] = tolonglong(_tmp? _tmp: tmp);
					break;
				} case SwitchFlag:	{buffer[cc] = true;	break;} 
				case LongDataFlag:	{
						char *tmp = strtok_ff(tstate), *_tmp = ResolveData(tmp);
						buffer[cc] = (uint64_t)(_tmp ? _tmp : tmp);	break;
				}	default:	{mfree(buffer);	
					_DebugPrintf("\nUnknown Flag Type");
					return (ShellCommandErr_t){UINT8_MAX, NULL};}
			}
		}
	}
	for(uint64_t cc = 0; cc < This->ImplementedFlags; ++cc){
		if(This->Flags[cc].Required && !init[cc]){mfree(buffer);	mfree(init);
			_DebugPrintf("\nNot all flags Implemented:\"%s\"", This->Flags[cc].Name);return (ShellCommandErr_t){UINT8_MAX, NULL};}
	}
	mfree(init);
	ShellCommandErr_t eo = This->Callback((void **)&This->Persistent, buffer);
	mfree(buffer);
	return eo;
}

ShellCommandCallbackDef(Help){
	if(data[0]){
		ShellCommand_t *Cmd = GetCmd((char *)data[0]);
		if(!Cmd){return (ShellCommandErr_t){InvalidInputArgument, "Invalid Argument. Try writing \"help\"(Without the Quote Marks)."};}
		_DebugPrintf("\n[%s]:{\n\t\"%s\",\n\t[%z]{", Cmd->Command, Cmd->Help, Cmd->ImplementedFlags);
		for(uint64_t cc = 0; cc < Cmd->ImplementedFlags; ++cc){
			char *t = NULL;	switch(Cmd->Flags[cc].Type){
				case StringFlag:	t = "string";	break;
				case IntegerFlag:	t = "integer";	break;
				case SwitchFlag:	t = "switch";	break;
				case LongDataFlag:	t = "long-data";break;
				default:			t = "unknown";	break;
			}
			_DebugPrintf("\n\t\t[%s]:{\"%s\",\n\t\tType: %s,\n\t\tRequired: %s}", 
				Cmd->Flags[cc].Name, Cmd->Flags[cc].Help, t, Cmd->Flags[cc].Required? "TRUE": "FALSE");}
	}else{
		for(uint64_t cc = 0; cc < TotalCommands; ++cc){
			ShellCommand_t *Cmd = CommandList + cc;
			if(!Cmd){return (ShellCommandErr_t){InvalidInputArgument, "Invalid Argument. Try writing \"help\"(Without the Quote Marks)."};}
			_DebugPrintf("\n[%s]:{\n\t\"%s\",\n\t[%z]{", Cmd->Command, Cmd->Help, Cmd->ImplementedFlags);
			for(uint64_t cc_ = 0; cc_ < Cmd->ImplementedFlags; ++cc_){
				char *t = NULL;	switch(Cmd->Flags[cc_].Type){
					case StringFlag:	t = "string";	break;
					case IntegerFlag:	t = "integer";	break;
					case SwitchFlag:	t = "switch";	break;
					case LongDataFlag:	t = "long-data";break;
					default:			t = "unknown";	break;
				}
				_DebugPrintf("\n\t\t[%s]:{\"%s\",\n\t\tType: %s,\n\t\tRequired: %s}", 
					Cmd->Flags[cc_].Name, Cmd->Flags[cc_].Help, t, Cmd->Flags[cc_].Required? "TRUE": "FALSE");}
		}
	}
}
ShellCommandCallbackDef(ExplicitObjectCreate){
	uint64_t n = data[0];
	char *name = (char *)data[1];
	ShellObjectType_e type = data[2];
	void *in = (void *)data[3];
	if(!n || !name || !in || !type){return (ShellCommandErr_t){NULLInputArgument | InvalidInputArgument, "Invalid Input"};}
	if((ObjectCount % 8) == 0){ObjectList = (ShellObject_t *)mrealloc(ObjectList, (ObjectCount + 8) * sizeof(ShellObject_t));}
	ObjectList[ObjectCount] = (ShellObject_t){
		.Alias = memacopy(name, strlen(name)), .Ptr = in, .Size = n, .Type = type};
	return (ShellCommandErr_t){0, NULL};
}

ShellCommandCallbackDef(ObjectCreate){
	uint64_t n = data[0];
	char *name = (char *)data[1];
	if(!n || !name){return (ShellCommandErr_t){NULLInputArgument | InvalidInputArgument, "Invalid Input"};}
	for(uint64_t cc = 0; cc < ObjectCount; cc++){if(!strcmp(name, ObjectList[cc].Alias)){
		return (ShellCommandErr_t){OperationRejection, "A Same-name Object already exists"};}}
	if((ObjectCount % 8) == 0){ObjectList = (ShellObject_t *)mrealloc(ObjectList, (ObjectCount + 8) * sizeof(ShellObject_t));}
	ObjectList[ObjectCount] = (ShellObject_t){
		.Alias = memacopy(name, strlen(name)), .Ptr = (void *)mcalloc(n, 1), .Size = n, .Type = GenericMemory};
	return (ShellCommandErr_t){0, NULL};
}
ShellCommandCallbackDef(ObjectDelete){
	void *alias = (void *)data[0];
	if(!alias){return (ShellCommandErr_t){NULLInputArgument, "Alias is NULL?"};}
	for(uint64_t cc = 0; cc < ObjectCount; ++cc){
		if(ObjectList[cc].Ptr == alias){
			if(__check(ObjectList[cc].Type, UnloadableObject)){
				return (ShellCommandErr_t){OperationRejection, "The specified Object is Unlaodable"};}
			switch(ObjectList[cc].Type & ~UnloadableObject){
				case LoadedExecutable:		UnloadExecutable((LoadedPeExecutable *)ObjectList[cc].Ptr);	break;
				case UnknownDiskIOHandle:	if(((unhandle *)ObjectList[cc].Ptr)->dir){
					fuloaddir(((unhandle *)ObjectList[cc].Ptr)->dhandle_);}else{fuloadh(((unhandle *)ObjectList[cc].Ptr)->fhandle_);}
				case FileHandle:			fuloadh((fhandle *)ObjectList[cc].Ptr);	break;
				case DirectoryHandle:		fuloaddir((dirhandle *)ObjectList[cc].Ptr);	break;
				case DriveRoot:				CloseRawHandle((rawenv)ObjectList[cc].Ptr);	break;
				case FSRoot:				return (ShellCommandErr_t){OperationRejection | InvalidInputArgument, 
					"This program will NEVER close a File Root; a File Root was targeted"};
				default:					return (ShellCommandErr_t){InvalidInputArgument, "The Object is possibly Corrupted and has no Valid Type"};
			}
			memcpy(ObjectList + cc, ObjectList + cc + 1, sizeof(ShellObject_t) * (ObjectCount - (cc + 1)));
			ObjectCount--;	return (ShellCommandErr_t){0, NULL};
		}
	}
	return (ShellCommandErr_t){OperationRejection, "Could not find the Requested Alias"};
}
ShellCommandCallbackDef(ObjEcho){
	void *alias = (void *)data[0];
	uint64_t pos = data[1], nreads = data[2], rowlen = __min(data[3], 32);
	char *fmt = (char *)data[4];
	bool IsValid = false;	uint64_t cc = 0;
	for(; cc < ObjectCount; ++cc){if(ObjectList[cc].Ptr == alias){IsValid = true;	break;}}
	if(!IsValid){return (ShellCommandErr_t){InvalidInputArgument, "The Inputted value is corrupted and not in the Object List."};}
	switch(ObjectList[cc].Type & ~UnloadableObject){
		case LoadedExecutable:		PrintPeExecutableFormat(((LoadedPeExecutable *)ObjectList[cc].Ptr)->This, __max(nreads, rowlen));	break;
		case UnknownDiskIOHandle:	{meta_fsblock *this = NULL;	if(((unhandle *)ObjectList[cc].Ptr)->dir){
				this = _dreadinfo(((unhandle *)ObjectList[cc].Ptr)->dhandle_);
			}else{this = _freadinfo(((unhandle *)ObjectList[cc].Ptr)->fhandle_);}	if(this){__fprint_info(this);	FreePages(this);}
					const uint64_t buffer[] = {(uint64_t)alias, pos, nreads, rowlen, (uint64_t)fmt};	return FEchoShellF(NULL, (uint64_t *)buffer);}
		case FileHandle:			{meta_fsblock *this = _freadinfo((fhandle *)ObjectList[cc].Ptr);
			if(this){__fprint_info(this);	FreePages(this);}	const uint64_t buffer[] = {(uint64_t)alias, pos, nreads, rowlen, (uint64_t)fmt};	return FEchoShellF(NULL, (uint64_t *)buffer);}
		case DirectoryHandle:		{meta_fsblock *this = _dreadinfo((dirhandle *)ObjectList[cc].Ptr);
			if(this){__fprint_info(this);	FreePages(this);}	break;}
		case DriveRoot:				rawenv re = (rawenv)ObjectList[cc].Ptr;	Out(UINT8_MAX, "\n{%z:%z:%z:%z}, 0x%0z, %z, 0x%0z, .RBS: %z, .CB: %z, .PB: 0x%0z", 
			(uint64_t)re->Device.RevisionID, (uint64_t)re->Device.ClassCode, (uint64_t)re->Device.SubClass, (uint64_t)re->Device.ProgIF, (uint64_t)re->Mutex, (uint64_t)re->Queue, 
			(uint64_t)re->Handle, (uint64_t)re->RealBlockSize, (uint64_t)re->CalcBlocks, (uint64_t)re->PartitionBase);	break;
		case FSRoot:				conf_fsroot *fr = (conf_fsroot *)ObjectList[cc].Ptr;	Out(UINT8_MAX, "{[%0z:%0z], 0x%0z, .l: 0x%0z, last: %z, .log:{.l: 0x%0z, .n: %z}, .cluster:{.map: 0x%0z, .ns: %z, .n: %z}}", 
			(uint64_t)fr->_GUID[0], (uint64_t)fr->_GUID[1], (uint64_t)fr->root, (uint64_t)fr->loc, (uint64_t)fr->lastClusterAlloc, (uint64_t)fr->logblocks.logBlock, (uint64_t)fr->logblocks.nLogSectors, 
			(uint64_t)fr->clusterbuffer.clusterMap, (uint64_t)fr->clusterbuffer.nClusterSectors, (uint64_t)fr->clusterbuffer.nClusterItems);	break;
		default:					return (ShellCommandErr_t){InvalidInputArgument, "The Object is possibly Corrupted and has no Valid Type"};
	}
}
ShellCommandCallbackDef(ObjWriteto){
	void *src = (fhandle *)data[0];
	uint64_t p = data[1], n = data[2];
	void *trgt = (void *)data[3];
	
	void *bridge = NULL;
	ShellObjectType_e otype = 0;
	uint64_t cc = 0;
	#define otypebasedfree(ot, ptr)	switch(ot){case UnknownDiskIOHandle: case LoadedExecutable:	mfree((void *)ptr);	break;	case DriveRoot:	FreePages((void *)ptr);}
	
	//	Process source to bridge
	for(cc = 0; cc < ObjectCount; ++cc){
		if(ObjectList[cc].Ptr == trgt){
			otype = ObjectList[cc].Type & ~UnloadableObject;
			switch(otype){
				case LoadedExecutable:	{if(p >= (((LoadedPeExecutable *)src)->This->Fmt.Opt.Pe32->mMagic == Pe32? 
						((LoadedPeExecutable *)src)->This->Fmt.Opt.Pe32->mNumberOfRvaAndSizes: 
						((LoadedPeExecutable *)src)->This->Fmt.Opt.Pe32Plus->mNumberOfRvaAndSizes)){return (ShellCommandErr_t){InvalidInputArgument, "Input Position is too large"};}
					bridge = ReadSectionPe(((LoadedPeExecutable *)src)->This->fh, 
						((LoadedPeExecutable *)src)->This->Raw, ((LoadedPeExecutable *)src)->This->Fmt.SectionTable[p].mName);	break;}
				case UnknownDiskIOHandle:{if(((unhandle *)src)->dir){return (ShellCommandErr_t){InvalidInputArgument, "The Input is not a file."};}else{
					_fseek(((unhandle *)src)->fhandle_, p);	_fread(((unhandle *)src)->fhandle_, n, &bridge);	break;}}
				case FileHandle:		{_fseek((fhandle *)src, p);	_fread((fhandle *)src, n, &bridge);}
				case DriveRoot:			{bridge = ReadRawHandleBlocks(true, (rawenv)src, p, n);	break;}
				default:				return (ShellCommandErr_t){InvalidInputArgument, "The Input is not of a type valid for read Operations."};
			}
		}
	}
	if(!bridge){return (ShellCommandErr_t){OperationRejection, "Read fail"};}

	//	Process Bridge to Target
	for(cc = 0; cc < ObjectCount; ++cc){
		if(ObjectList[cc].Ptr == trgt){
			otype = ObjectList[cc].Type & ~UnloadableObject;
			switch(otype){
				case UnknownDiskIOHandle:{if(((unhandle *)trgt)->dir){return (ShellCommandErr_t){InvalidInputArgument, "The Input is not a file."};}else{
					_fseek(((unhandle *)trgt)->fhandle_, p);	_fwrite(((unhandle *)trgt)->fhandle_, n, bridge);	break;}}
				case FileHandle:		{_fseek((fhandle *)trgt, p);	_fwrite((fhandle *)trgt, n, bridge);}
				case DriveRoot:			{WriteRawHandleBlocks(true, (rawenv)trgt, p, n, bridge);	break;}
				default:				otypebasedfree(otype, bridge);
					return (ShellCommandErr_t){InvalidInputArgument, "The Input is not of a type valid for write Operations."};
			}
		}
	}
	otypebasedfree(otype, bridge);
	return (ShellCommandErr_t){0, (ObjectList[cc].Size < n? "The Buffer was smaller than the Read; Read Truncated.": (ObjectList[cc].Size > n? "The Buffer was larger than the Read.": NULL))};
}

ShellCommandCallbackDef(Fopen){
	char *path = (char *)data[0], *alias = (char *)data[1], *largs = (char *)data[2];
	if(!path || !largs){return (ShellCommandErr_t){NULLInputArgument, "Invalid Input"};}
	uint32_t drive = data[3], root = data[4];
	rawenv re = NULL;
	conf_fsroot *fr = NULL;
	for(uint64_t cc = 0; cc < ObjectCount; ++cc){
		if((ObjectList[cc].Type & ~UnloadableObject) == DriveRoot){if(drive){drive--;}else{re = ObjectList[cc].Ptr;	break;}}}
	for(uint64_t cc = 0; cc < ObjectCount; ++cc){
		if((ObjectList[cc].Type & ~UnloadableObject) == FSRoot){if(root){root--;}else{fr = ObjectList[cc].Ptr;	break;}}}
	if(!re){return (ShellCommandErr_t){InvalidInputArgument, "The chosen Drive does not exist"};}
	if(!fr){return (ShellCommandErr_t){InvalidInputArgument, "The chosen FS Root does not exist"};}
	fhandle *fh = floadh(re, fr, path, largs);
	if(alias){const uint64_t buffer[] = {sizeof(fhandle), (uint64_t)alias, FileHandle, (uint64_t)fh};
		ExplicitObjectCreateShellF(NULL, (uint64_t *)buffer);
	}else{fuloadh(fh);}
	return (ShellCommandErr_t){0, NULL};
}
ShellCommandCallbackDef(FClose){
	fhandle *alias = (fhandle *)data[0];	unhandle *uh = (unhandle *)alias;
	if(!alias){return (ShellCommandErr_t){NULLInputArgument, "The Input is NULL."};}
	bool IsValid = false;	uint64_t cc = 0;
	for(; cc < ObjectCount; ++cc){if(ObjectList[cc].Ptr == alias && 
		((ObjectList[cc].Type & ~UnloadableObject) == UnknownDiskIOHandle || (ObjectList[cc].Type & ~UnloadableObject) == FileHandle)){IsValid = true;	break;}}
	if(IsValid){const uint64_t buffer[] = {(uint64_t)ObjectList[cc].Alias};	return ObjectDeleteShellF(NULL, (uint64_t *)buffer);}
	return (ShellCommandErr_t){InvalidInputArgument, "The Inputted value is corrupted and not int the Object List."};
}
ShellCommandCallbackDef(FEcho){
	fhandle *alias = (fhandle *)data[0];	unhandle *uh = (unhandle *)alias;
	uint64_t pos = data[1], nreads = data[2], rowlen = __min(data[3], 32);
	char *fmt = (char *)data[4];
	if(!uh || !nreads){return (ShellCommandErr_t){NULLInputArgument, "The Input was NULL."};}
	bool IsValid = false, IsUH = false;	uint64_t cc = 0;
	for(; cc < ObjectCount; ++cc){if(ObjectList[cc].Ptr == alias && 
		((IsUH = ((ObjectList[cc].Type & ~UnloadableObject) == UnknownDiskIOHandle)) || (ObjectList[cc].Type & ~UnloadableObject) == FileHandle)){IsValid = true;	break;}}
	if(!IsValid){return (ShellCommandErr_t){InvalidInputArgument, "Input is not Valid."};}
	if(IsValid && IsUH){if(uh->dir){return (ShellCommandErr_t){InvalidInputArgument, "Input is not a File."};}else{alias = uh->fhandle_;}}
	void *tmp = NULL;	_fseek(alias, pos);	nreads = _fread(alias, nreads, &tmp);
	while(nreads > 7){
		if((nreads % rowlen) == 0){Out(UINT8_MAX, "\n", 0);}
		Out(UINT8_MAX, fmt, *(uint64_t *)tmp);	tmp += sizeof(uint64_t);
		if(nreads < 8){nreads = 0;}else{nreads -= 8;}
	}
	return (ShellCommandErr_t){0, NULL};
}

ShellCommandCallbackDef(FReadto){
	fhandle *alias = (fhandle *)data[0];	unhandle *uh = (unhandle *)alias;
	uint64_t p = data[1], n = data[2];
	void *trgt = (void *)data[3];

	bool IsValid = false, IsUH = false;	uint64_t cc = 0;
	for(; cc < ObjectCount; ++cc){if(ObjectList[cc].Ptr == alias && 
		((IsUH = ((ObjectList[cc].Type & ~UnloadableObject) == UnknownDiskIOHandle)) || (ObjectList[cc].Type & ~UnloadableObject) == FileHandle)){IsValid = true;	break;}}
	if(!IsValid){return (ShellCommandErr_t){InvalidInputArgument, "Input is not Valid."};}
	if(IsValid && IsUH){if(uh->dir){return (ShellCommandErr_t){InvalidInputArgument, "Input is not a File."};}else{alias = uh->fhandle_;}}
	bool TargetIsValid = false;
	for(cc = 0; cc < ObjectCount; ++cc){if(ObjectList[cc].Ptr == trgt && (ObjectList[cc].Type & ~UnloadableObject) == GenericMemory){TargetIsValid = true;	break;}}
	if(!TargetIsValid){return (ShellCommandErr_t){InvalidInputArgument, "The Target Buffer was Invalid"};}
	void *tmp = NULL;	_fseek(alias, p);	n = _fread(alias, n, &tmp);
	memcpy(trgt, tmp, __min(n, ObjectList[cc].Size));
	return (ShellCommandErr_t){0, (ObjectList[cc].Size < n? "The Buffer was smaller than the Read; Read Truncated.": (ObjectList[cc].Size > n? "The Buffer was larger than the Read.": NULL))};
}

static __linkersection(.data) ShellCommand_t CommandList[] = {
	{"help", "Print Help Information", NULL, {"-c", "Select a specific Comamnd", StringFlag, false}, 1, HelpShellF}, 
	{"objopen", "Create an Unadulterated Object(The Object has no format).", NULL, 
		{{"-n", "The size of the Object, will be rounded up to 8.", IntegerFlag, true}, 
			{"-a", "The Alias the Object should be referred to as", StringFlag, true}}, 2, ObjectCreateShellF}, 
	{"objclose", "Delete an Object(This makes the Object Unavailable for later use.).", NULL, 
		{{"-a", "The Alias the Object is referred to as", StringFlag, true}}, 1, ObjectDeleteShellF}, 
	{"objecho", "Print units of data from an Object at the specified Location in the specified Format to the Console.", NULL, 
		{{"-a", "The Alias that the Object is reffered to as.", StringFlag, true}, {"-p", "The Position; in Units of 1", IntegerFlag, false}, 
			{"-n", "The Number of Units to read.", IntegerFlag, true}, {"-r", "The number of rows to print with; e.g. for Text you'd use this'd be the Text Wraparound.", IntegerFlag, false}, 
			{"-fmt", "The Format the data should be printed in; [\'%c\':Letter] [\'%z\':Integer(%0z, %1z, %2z)].", StringFlag, true}}, 5, ObjEchoShellF}, 
	{"objwriteto", "Write units from one object to another", NULL, 
		{{"-src", "The Object where the Data will be sourced from.", StringFlag, true}, 
			{"-p", "The Position; in Units of 1", IntegerFlag, false}, {"-n", "The Number of Units to read.", IntegerFlag, true}, 
			{"-trgt", "The Object where the Data will be written to.", StringFlag, true}}, 4, ObjWritetoShellF}, 
	
			{"fopen", "Open a File Handle.", NULL, 
		{{"-p", "The Path of the File.", StringFlag, true}, 
			{"-a", "The Alias that the File Handle Object can then be referred to as.", StringFlag, false}, 
			{"-la", "The Load Args for the File [f|c].", StringFlag, true}, 
			{"-d", "The drive Number to open this File on; 0 for the Main Drive of the OS.", IntegerFlag, true}, 
			{"-r", "The Filesystem Number to open this File on; 0 for the Main FS of the OS.", IntegerFlag, true}}, 5, FopenShellF}, 
	{"fclose", "Close a File Handle.", NULL, {{"-a", "The Alias that the File Handle Object is reffered to as.", StringFlag, true}}, 1, FCloseShellF}, 
	{"fecho", "Print units of data from a File at the specified Location in the specified Format to the Console.", NULL, 
		{{"-a", "The Alias that the File Handle Object is reffered to as.", StringFlag, true}, {"-p", "The Position; in Units of 1", IntegerFlag, false}, 
			{"-n", "The Number of Units to read.", IntegerFlag, true}, {"-r", "The number of rows to print with; e.g. for Text you'd use this'd be the Text Wraparound.", IntegerFlag, false}, 
			{"-fmt", "The Format the data should be printed in; [\'%c\':Letter] [\'%z\':Integer(%0z, %1z, %2z)].", StringFlag, true}}, 5, FEchoShellF}, 
	{"freadto", "Read the Units of a File Handle to an Unadulterated Object", NULL, {{"-a", "The Alias that the File Handle Object is reffered to as.", StringFlag, true}, 
			{"-p", "The Position; in Units of 1", IntegerFlag, false}, {"-n", "The Number of Units to read.", IntegerFlag, true}, 
			{"-a", "The Alias of the Object to read to.", StringFlag, true}}, 4, FReadtoShellF}
	
};
static const __linkersection(.rdata) uint32_t TotalCommands = sizeof(CommandList) / sizeof(ShellCommand_t);