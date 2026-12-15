#pragma once

#include "src/kernel/libcrt/def.h"
#include "src/kernel/services/USB/service.h"
#include "src/kernel/services/USB/drivers/kbd/kbd.h"

#define MaxFlags	8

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

enumdef(uint32_t, ShellObjectType_e){LoadedExecutable = 0, FileHandle = 1, DirectoryHandle = 2, DriveRoot = 3};
typedef struct{ShellObjectType_e type;	void *ptr; uint32_t size;}__packed ShellObject_t;

enumdef(uint32_t, ShellFlagType_e){StringFlag = 0, PrintableIntegerFlag, IntegerFlag, SwitchFlag, LongDataFlag, LongIntegerFlag = LongDataFlag};
typedef void (*ShellCommandCallback_f)(void **persistent, uint64_t *data, bool *implemented);
typedef struct{
	char *flag, *desc;
	ShellFlagType_e Type;
	bool Required;
}__packed ShellFlag_t;
typedef struct{
    char *command, *desc, *persistent;
	ShellFlag_t Flags[MaxFlags];
	ShellCommandCallback_f Callback;
}__packed ShellCommand_t;

#define Out(str, ...)			INFOPrintf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)
#define Err(str, sev, ...)		ERRORPrintf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)
#define Debug(str, sev, ...)	DEBUGPritnf(sev, GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, str, __VA_ARGS__)
