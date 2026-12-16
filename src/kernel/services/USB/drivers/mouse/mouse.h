#pragma once
/*
 * mouse.h - USB HID boot-protocol mouse driver (on top of the xHCI driver).
 *
 *   MouseInit(ctrl)          find + configure mice on an initialised xHCI controller
 *   MouseSetBounds(w, h)     cursor range 0..w-1, 0..h-1 (default 1280x800)
 *
 *   GetMouseX() / GetMouseY()          current cursor position
 *   WaitMouseEvent(&e, t)    block until the next event, or t microseconds pass (0 = forever)
 *   GetLastMouseEvent(&e)    most recent event, without consuming anything
 *   GetLastMouseClick(&e)    most recent event in which a click completed (sticky)
 *
 * A "click" is a completed press-and-release of a button: ClickHappened is set on the event
 * carrying the release, and HoldTimeUs says how long the button was down.
 *
 * Like the keyboard, this is polled: timestamps are when a report was *processed*, so call
 * MousePoll() regularly (timer tick, idle loop) if precision matters. Single context only.
 */
#include "src/kernel/services/USB/xhci/xhci_driver.h"

/* Button bits (HID boot report byte 0). */
enum {
	MOUSE_LEFT = 1u << 0, MOUSE_RIGHT = 1u << 1, MOUSE_MIDDLE = 1u << 2,
	MOUSE_BACK = 1u << 3, MOUSE_FORWARD = 1u << 4,
	MOUSE_BUTTON_COUNT = 5
};

typedef struct {
	int32_t  X, Y;				/* cursor position after this event (clamped to the bounds) */
	int32_t  DeltaX, DeltaY;	/* raw motion in this event; Y grows downward */
	int32_t  Wheel;				/* scroll steps in this event (+ = away from the user); 0 if the mouse has no wheel */
	uint8_t  Buttons;			/* MOUSE_* held after this event */
	uint8_t  Pressed;			/* buttons that went down in this event */
	uint8_t  Released;			/* buttons that went up in this event: the buttons that were clicked */
	bool     Moved;
	bool     ClickHappened;		/* a press-and-release completed (Released != 0) */
	uint64_t HoldTimeUs;		/* how long the clicked button was held; if several were released, the lowest-numbered one */
	uint64_t ButtonHoldUs[MOUSE_BUTTON_COUNT];	/* per released button, 0 for the rest */
	uint64_t TimestampUs;		/* kbd_plat_time_us() when the report was processed */
} MouseEvent_t;

/* ---- clock: the same hook keyboard.h uses; implement it once ---------- */
// uint64_t kbd_plat_time_us(void);
#ifndef kbd_plat_time_us
#define kbd_plat_time_us()	(HPETIsPresent()? (uint64_t)HPETNow(): (uint64_t)PITInternalCount(0))
#endif

/* ---- driver API ----------------------------------------------------- */
LibAPI USBStatus_e MouseInit(xhci_ctrl_t *c);	/* Success if at least one mouse is live; safe to call again to rescan */
LibAPI uint32_t MouseCount(void);
LibAPI void MousePoll(void);
LibAPI void MouseFlush(void);			/* discard unread events */
LibAPI void MouseSetBounds(uint32_t Width, uint32_t Height);
LibAPI void MouseSetPosition(int32_t X, int32_t Y);

LibAPI int32_t GetMouseX(void);
LibAPI int32_t GetMouseY(void);
LibAPI bool WaitMouseEvent(MouseEvent_t *out, uint64_t TimeoutUs);
LibAPI bool GetLastMouseEvent(MouseEvent_t *out);	/* false until the first event */
LibAPI bool GetLastMouseClick(MouseEvent_t *out);	/* false until the first click */
LibAPI uint64_t GetMouseHoldTime(uint8_t Button);		/* a single MOUSE_* bit: µs held so far, 0 if up */