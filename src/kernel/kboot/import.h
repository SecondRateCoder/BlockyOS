#pragma once

#include "kernel/services/USB/drivers/kbd/kbd.h"
#include "kernel/services/USB/drivers/mouse/mouse.h"

#include "src/kuser/shell/shell.h"

#include "kernel/services/Exec/struct.h"
#include "kernel/services/Exec/pe.h"

typedef USBStatus_e (*KeyboardInit_f)(xhci_ctrl_t *c);
typedef uint32_t (*KeyboardCount_f)(void);
typedef void (*KeyboardPoll_f)(void);
typedef void (*KeyboardFlush_f)(void);
typedef bool (*GetPressedKey_f)(KeyPress_t *out);
typedef bool (*IsKeyPressed_f)(uint8_t Keycode);
typedef bool (*WaitTillKeyPress_f)(KeyPress_t *out, uint64_t TimeoutUs);
typedef uint64_t (*GetKeyHoldTime_f)(uint8_t Keycode);

extern __linkersection(.bss) KeyboardInit_f KeyboardInitFPTR;
extern __linkersection(.bss) KeyboardCount_f KeyboardCountFPTR;
extern __linkersection(.bss) KeyboardPoll_f KeyboardPollFPTR;
extern __linkersection(.bss) KeyboardFlush_f KeyboardFlushFPTR;
extern __linkersection(.bss) GetPressedKey_f GetPressedKeyFPTR;
extern __linkersection(.bss) IsKeyPressed_f IsKeyPressedFPTR;
extern __linkersection(.bss) WaitTillKeyPress_f WaitTillKeyPressFPTR;
extern __linkersection(.bss) GetKeyHoldTime_f GetKeyHoldTimeFPTR;

typedef USBStatus_e (*MouseInit_f)(xhci_ctrl_t *c);
typedef uint32_t (*MouseCount_f)(void);
typedef void (*MousePoll_f)(void);
typedef void (*MouseFlush_f)(void);
typedef void (*MouseSetBounds_f)(uint32_t Width, uint32_t Height);
typedef void (*MouseSetPosition_f)(int32_t X, int32_t Y);
typedef int32_t (*GetMouseX_f)(void);
typedef int32_t (*GetMouseY_f)(void);
typedef bool (*WaitMouseEvent_f)(MouseEvent_t *out, uint64_t TimeoutUs);
typedef bool (*GetLastMouseEvent_f)(MouseEvent_t *out);
typedef bool (*GetLastMouseClick_f)(MouseEvent_t *out);
typedef uint64_t (*GetMouseHoldTime_f)(uint8_t Button);

extern __linkersection(.bss) MouseInit_f MouseInitFPTR;
extern __linkersection(.bss) MouseCount_f MouseCountFPTR;
extern __linkersection(.bss) MousePoll_f MousePollFPTR;
extern __linkersection(.bss) MouseFlush_f MouseFlushFPTR;
extern __linkersection(.bss) MouseSetBounds_f MouseSetBoundsFPTR;
extern __linkersection(.bss) MouseSetPosition_f MouseSetPositionFPTR;
extern __linkersection(.bss) GetMouseX_f GetMouseXFPTR;
extern __linkersection(.bss) GetMouseY_f GetMouseYFPTR;
extern __linkersection(.bss) WaitMouseEvent_f WaitMouseEventFPTR;
extern __linkersection(.bss) GetLastMouseEvent_f GetLastMouseEventFPTR;
extern __linkersection(.bss) GetLastMouseClick_f GetLastMouseClickFPTR;
extern __linkersection(.bss) GetMouseHoldTime_f GetMouseHoldTimeFPTR;

void LoadMouseDynImport(LoadedPeExecutable *ImportExe);
void LoadKbdDynImport(LoadedPeExecutable *ImportExe);