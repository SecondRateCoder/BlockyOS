#include "kbdimport.h"

__linkersection(.bss) KeyboardInit_f KeyboardInitFPTR;
__linkersection(.bss) KeyboardCount_f KeyboardCountFPTR;
__linkersection(.bss) KeyboardPoll_f KeyboardPollFPTR;
__linkersection(.bss) KeyboardFlush_f KeyboardFlushFPTR;
__linkersection(.bss) GetPressedKey_f GetPressedKeyFPTR;
__linkersection(.bss) IsKeyPressed_f IsKeyPressedFPTR;
__linkersection(.bss) WaitTillKeyPress_f WaitTillKeyPressFPTR;
__linkersection(.bss) GetKeyHoldTime_f GetKeyHoldTimeFPTR;

void LoadKbdDynImport(LoadedPeExecutable *ImportExe){
	__sync_synchronize();
	KeyboardInitFPTR = (KeyboardInit_f)GetExport(ImportExe, STR(KeyboardInit));
	KeyboardCountFPTR = (KeyboardCount_f)GetExport(ImportExe, STR(KeyboardCount));
	KeyboardPollFPTR = (KeyboardPoll_f)GetExport(ImportExe, STR(KeyboardPoll));
	KeyboardFlushFPTR = (KeyboardFlush_f)GetExport(ImportExe, STR(KeyboardFlush));
	GetPressedKeyFPTR = (GetPressedKey_f)GetExport(ImportExe, STR(GetPressedKey));
	IsKeyPressedFPTR = (IsKeyPressed_f)GetExport(ImportExe, STR(IsKeyPressed));
	WaitTillKeyPressFPTR = (WaitTillKeyPress_f)GetExport(ImportExe, STR(WaitTillKeyPress));
	GetKeyHoldTimeFPTR = (GetKeyHoldTime_f)GetExport(ImportExe, STR(GetKeyHoldTime));
	UpdatePageTable(ImportExe->Base, ImportExe->This->Fmt.Opt.Pe32->mMagic == Pe32? 
		ImportExe->This->Fmt.Opt.Pe32->mSizeOfImage: ImportExe->This->Fmt.Opt.Pe32Plus->mSizeOfImage, 
		ReadOnly | SupervisorMode | ExecuteEnable | GlobalEnable, 0x00);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(KeyboardInit)":0x%0z", (uint64_t)KeyboardInitFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(KeyboardCount)":0x%0z", (uint64_t)KeyboardCountFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(KeyboardPoll)":0x%0z", (uint64_t)KeyboardPollFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(KeyboardFlush)":0x%0z", (uint64_t)KeyboardFlushFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(GetPressedKey)":0x%0z", (uint64_t)GetPressedKeyFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(IsKeyPressed)":0x%0z", (uint64_t)IsKeyPressedFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(WaitTillKeyPress)":0x%0z", (uint64_t)WaitTillKeyPressFPTR);
	VideoPrintf(GetTrueRandomRange64(UINT16_MAX, UINT32_MAX), 1, "\nIMP:\t"STR(GetKeyHoldTime)":0x%0z", (uint64_t)GetKeyHoldTimeFPTR);
	return;
}