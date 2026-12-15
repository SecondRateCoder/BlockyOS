#pragma once

#include "kernel/services/USB/drivers/kbd/kbd.h"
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

void LoadKbdDynImport(LoadedPeExecutable *ImportExe);