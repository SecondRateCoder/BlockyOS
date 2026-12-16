#include "import.h"

__linkersection(.bss) MouseInit_f MouseInitFPTR;
__linkersection(.bss) MouseCount_f MouseCountFPTR;
__linkersection(.bss) MousePoll_f MousePollFPTR;
__linkersection(.bss) MouseFlush_f MouseFlushFPTR;
__linkersection(.bss) MouseSetBounds_f MouseSetBoundsFPTR;
__linkersection(.bss) MouseSetPosition_f MouseSetPositionFPTR;
__linkersection(.bss) GetMouseX_f GetMouseXFPTR;
__linkersection(.bss) GetMouseY_f GetMouseYFPTR;
__linkersection(.bss) WaitMouseEvent_f WaitMouseEventFPTR;
__linkersection(.bss) GetLastMouseEvent_f GetLastMouseEventFPTR;
__linkersection(.bss) GetLastMouseClick_f GetLastMouseClickFPTR;
__linkersection(.bss) GetMouseHoldTime_f GetMouseHoldTimeFPTR;

void LoadMouseDynImport(LoadedPeExecutable *ImportExe){
	MouseInitFPTR = (MouseInit_f)GetExport(ImportExe, STR(MouseInit));
	MouseCountFPTR = (MouseCount_f)GetExport(ImportExe, STR(MouseCount));
	MousePollFPTR = (MousePoll_f)GetExport(ImportExe, STR(MousePoll));
	MouseFlushFPTR = (MouseFlush_f)GetExport(ImportExe, STR(MouseFlush));
	MouseSetBoundsFPTR = (MouseSetBounds_f)GetExport(ImportExe, STR(MouseSetBounds));
	MouseSetPositionFPTR = (MouseSetPosition_f)GetExport(ImportExe, STR(MouseSetPosition));
	GetMouseXFPTR = (GetMouseX_f)GetExport(ImportExe, STR(GetMouseX));
	GetMouseYFPTR = (GetMouseY_f)GetExport(ImportExe, STR(GetMouseY));
	WaitMouseEventFPTR = (WaitMouseEvent_f)GetExport(ImportExe, STR(WaitMouseEvent));
	GetLastMouseEventFPTR = (GetLastMouseEvent_f)GetExport(ImportExe, STR(GetLastMouseEvent));
	GetLastMouseClickFPTR = (GetLastMouseClick_f)GetExport(ImportExe, STR(GetLastMouseClick));
	GetMouseHoldTimeFPTR = (GetMouseHoldTime_f)GetExport(ImportExe, STR(GetMouseHoldTime));
	UpdatePageTable(ImportExe->Base, ImportExe->This->Fmt.Opt.Pe32->mMagic == Pe32? 
		ImportExe->This->Fmt.Opt.Pe32->mSizeOfImage: ImportExe->This->Fmt.Opt.Pe32Plus->mSizeOfImage, 
		ReadWritable | UserMode | ExecuteEnable | GlobalEnable, 0x00);
	return;
}