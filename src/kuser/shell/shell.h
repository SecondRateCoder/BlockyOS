#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/memory/allocator/malloc.h"
#include "src/kernel/services/USB/service.h"
#include "src/kernel/services/USB/drivers/kbd/kbd.h"

#define MaxFlags	8
//	In the Format ObjectInputFormat "\"OBJ NAME\""
#define ObjectInputFormat	"%o:"

enumdef(uint32_t, ShellSpecialCharacter_e){
	//	Get the Reference to an Object's stored value.
	GetObjectPropertyReference = ':', 
	//	Get the Property stored directly.
	GetObjectPropertyValue = '.', 
	//	Set a value, must be gotten with 'GetObjectPropertyValue'.
	SetObjectPropertyValue = '=', 
	AddValue = '+', MinusValue = '-', MulValue = '*', DivValue = '/', 
	//	Binary Operation
	BinaryAnd = '&', BinaryNot = '~', BinaryOr = '|', BinaryShift = '^', 

	ValueComparison = '?', ValueCompareEQ = '=', ValueCompareGT = '>', ValueCompareLT = '<', 

	OperationalCondiion = '&', OperationalConditionPreviousTrueThenNext = '&', OperationalConditionPreviousIgnoredThenNext = '|'
};
typedef struct{ShellSpecialCharacter_e c;	char *desc, *syntax;}__packed ShellSpecialChar_t;

enumdef(uint32_t, ShellObjectType_e){UnloadableObject = 0x80000000, 
	LoadedExecutable = 1, UnknownDiskIOHandle, FileHandle, DirectoryHandle, FSRoot, DriveRoot, GenericMemory = 0xFF};
typedef struct{char *Alias;	ShellObjectType_e Type;	void *Ptr; uint32_t Size;}__packed ShellObject_t;

enumdef(uint32_t, ShellFlagType_e){StringFlag = 0, IntegerFlag, SwitchFlag, LongDataFlag, LongIntegerFlag = LongDataFlag};
typedef struct{
	char *Name, *Help;
	ShellFlagType_e Type;
	bool Required;
}ShellFlag_t;

enumdef(uint32_t, ShellCommandGenericError_e){
	InvalidInputArgument = 0x1, NULLInputArgument = 0x2, 
	OperationRejection = 0x4
};
typedef struct{ShellCommandGenericError_e Err;	char *Message;}ShellCommandErr_t;

#define ShellCommandCallbackDef(Name)	ShellCommandErr_t Name##ShellF(void **persistent, uint64_t *data)
typedef ShellCommandErr_t (*ShellCommandCallback_f)(void **persistent, uint64_t *data);
typedef struct{
    char *Command, *Help, *Persistent;
	ShellFlag_t Flags[MaxFlags];
	uint8_t ImplementedFlags;
	ShellCommandCallback_f Callback;
}ShellCommand_t;

#define Out(sev, str, ...)		INFOPrintf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)
#define Err(sev, str, ...)		ERRORPrintf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)
#define Debug(sev, str, ...)	DEBUGPritnf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)

typedef ShellCommandErr_t (*ParseComamndString_f)(char *line);
LibAPI ShellCommandErr_t ParseComamndString(char *line);
#define ExplicitObjectCreateWrapper(out, name, type, data, datasize)	ShellCommandErr_t out = {0};	\
	{const uint64_t buffer[] = {(uint64_t)(datasize), (uint64_t)(name), (uint64_t)(type), (uint64_t)(in)};	out = ExplicitObjectCreate(NULL, (uint64_t *)buffer);}
LibAPI ShellCommandCallbackDef(ExplicitObjectCreate);