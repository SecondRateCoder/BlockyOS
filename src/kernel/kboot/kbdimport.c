#include "import.h"

__linkersection(.bss) KeyboardInit_f KeyboardInitFPTR;
__linkersection(.bss) KeyboardCount_f KeyboardCountFPTR;
__linkersection(.bss) KeyboardPoll_f KeyboardPollFPTR;
__linkersection(.bss) KeyboardFlush_f KeyboardFlushFPTR;
__linkersection(.bss) GetPressedKey_f GetPressedKeyFPTR;
__linkersection(.bss) IsKeyPressed_f IsKeyPressedFPTR;
__linkersection(.bss) WaitTillKeyPress_f WaitTillKeyPressFPTR;
__linkersection(.bss) GetKeyHoldTime_f GetKeyHoldTimeFPTR;

void LoadKbdDynImport(LoadedPeExecutable *ImportExe){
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
<<<<<<< Updated upstream
		ReadWritable | UserMode | ExecuteEnable | GlobalEnable, 0x00);
=======
		ReadOnly | SupervisorMode | ExecuteEnable | GlobalEnable, 0x00);
>>>>>>> Stashed changes
	return;
}