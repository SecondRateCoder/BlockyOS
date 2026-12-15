#pragma once
/*
 * keyboard.h - USB HID boot-protocol keyboard driver (on top of the xHCI driver).
 *
 *   KeyboardInit(ctrl)     find + configure keyboards on an initialised xHCI controller
 *   KeyboardPoll()         drain the controller and update key state (called by every query below)
 *
 *   GetPressedKey(&k)      pop the oldest unread key press            (non-blocking)
 *   IsKeyPressed(code)     is this key down right now? (KEY_ANY = any key)
 *   WaitTillKeyPress(&k,t) block until a key is pressed, or t microseconds pass (0 = forever)
 *   GetKeyHoldTime(code)   how long has this key been down, in microseconds (0 if up)
 *
 * The controller is polled, not interrupt driven: key-down/up times are the moment the
 * report was *processed*, so call KeyboardPoll() regularly (timer tick, idle loop) if
 * hold-time precision matters. Single context only (do not call from an ISR and the
 * main thread at the same time).
 */
#include "src/kernel/services/USB/xhci/xhci_driver.h"

#define KEY_ANY		0x00

/* Modifier bits as reported by the keyboard, and in KeyPress_t.Modifiers. */
enum {
	KEYMOD_LCTRL = 1u << 0, KEYMOD_LSHIFT = 1u << 1, KEYMOD_LALT = 1u << 2, KEYMOD_LGUI = 1u << 3,
	KEYMOD_RCTRL = 1u << 4, KEYMOD_RSHIFT = 1u << 5, KEYMOD_RALT = 1u << 6, KEYMOD_RGUI = 1u << 7,
	KEYMOD_CTRL = KEYMOD_LCTRL | KEYMOD_RCTRL, KEYMOD_SHIFT = KEYMOD_LSHIFT | KEYMOD_RSHIFT,
	KEYMOD_ALT = KEYMOD_LALT | KEYMOD_RALT, KEYMOD_GUI = KEYMOD_LGUI | KEYMOD_RGUI
};

/* Keycodes are USB HID usage IDs (Keyboard/Keypad page 0x07). Letters are 0x04 + (c - 'a'),
 * digits 1..9,0 are 0x1E..0x27. Modifier keys are 0xE0..0xE7 and are only visible through
 * IsKeyPressed()/GetKeyHoldTime(); they never appear as GetPressedKey events. */
enum {
	KEY_A = 0x04, KEY_Z = 0x1D, KEY_1 = 0x1E, KEY_0 = 0x27,
	KEY_ENTER = 0x28, KEY_ESCAPE = 0x29, KEY_BACKSPACE = 0x2A, KEY_TAB = 0x2B, KEY_SPACE = 0x2C,
	KEY_CAPSLOCK = 0x39, KEY_F1 = 0x3A, KEY_F12 = 0x45, KEY_PRINTSCREEN = 0x46, KEY_SCROLLLOCK = 0x47,
	KEY_PAUSE = 0x48, KEY_INSERT = 0x49, KEY_HOME = 0x4A, KEY_PAGEUP = 0x4B, KEY_DELETE = 0x4C,
	KEY_END = 0x4D, KEY_PAGEDOWN = 0x4E, KEY_RIGHT = 0x4F, KEY_LEFT = 0x50, KEY_DOWN = 0x51, KEY_UP = 0x52,
	KEY_NUMLOCK = 0x53,
	KEY_LCTRL = 0xE0, KEY_LSHIFT = 0xE1, KEY_LALT = 0xE2, KEY_LGUI = 0xE3,
	KEY_RCTRL = 0xE4, KEY_RSHIFT = 0xE5, KEY_RALT = 0xE6, KEY_RGUI = 0xE7
};

typedef struct {
	uint8_t  Keycode;		/* HID usage ID */
	char     Ascii;			/* US layout, honours Shift/CapsLock/NumLock; 0 if the key has no ASCII equivalent */
	uint8_t  Modifiers;		/* KEYMOD_* bits held when the key went down */
	bool     Held;			/* still down when this was read */
	uint64_t PressedAtUs;	/* kbd_plat_time_us() at key-down */
	uint64_t HoldTimeUs;	/* time held so far, or total time held if already released */
} KeyPress_t;

/* ---- you implement this one ---------------------------------------- */
/* Monotonic microsecond clock (HPET main counter * period_fs / 1e9 is fine). */
#define kbd_plat_time_us()	(HPETIsPresent()? (uint64_t)HPETNow(): (uint64_t)PITInternalCount(0))

/* ---- driver API ----------------------------------------------------- */
LibAPI USBStatus_e KeyboardInit(xhci_ctrl_t *c);	/* Success if at least one keyboard is live; safe to call again to rescan */
LibAPI uint32_t KeyboardCount(void);				/* live keyboards */
LibAPI void KeyboardPoll(void);
LibAPI void KeyboardFlush(void);				/* discard unread key presses */

LibAPI bool GetPressedKey(KeyPress_t *out);
LibAPI bool IsKeyPressed(uint8_t Keycode);
LibAPI bool WaitTillKeyPress(KeyPress_t *out, uint64_t TimeoutUs);
LibAPI uint64_t GetKeyHoldTime(uint8_t Keycode);