#include "kbd.h"
#include "src/kernel/services/USB/drivers/hid/hid.h"

#define KBD_MAX_DEVICES		32
#define KBD_QUEUE_LEN		64
#define KBD_REPORT_LEN		8		/* boot protocol: mods, reserved, 6 keycodes */
#define KBD_MAX_ERRORS		3		/* consecutive failed completions before a keyboard is dropped */

/* ================================================================== */
/* State                                                               */
/* ================================================================== */

typedef struct {
	hid_pipe_t pipe;
	uint8_t  prev[KBD_REPORT_LEN];		/* last report, for diffing */
	uint8_t  mods;
	uint8_t  errors;
	bool     alive;
} kbd_t;

typedef struct {
	uint8_t  keycode;
	char     ascii;
	uint8_t  mods;
	uint64_t press_us, release_us;		/* release_us == 0: still held */
} kbd_event_t;

static __linkersection(.bss) xhci_ctrl_t *g_ctrl;
static __linkersection(.bss) kbd_t g_kbd[KBD_MAX_DEVICES];
static __linkersection(.bss) uint32_t g_nkbd;
static __linkersection(.bss) bool g_down[256];

static __linkersection(.bss) uint64_t g_since[256];
static __linkersection(.bss) uint32_t g_down_count;
static __linkersection(.bss) uint8_t g_mods;
static __linkersection(.bss) bool g_caps, g_scroll, g_leds_dirty;
static bool g_num = true;
static __linkersection(.bss) kbd_event_t g_queue[KBD_QUEUE_LEN];

static __linkersection(.bss) uint32_t g_qhead, g_qcount;
static __linkersection(.bss) bool g_polling;

/* ================================================================== */
/* HID usage -> ASCII (US layout)                                      */
/* ================================================================== */

/* Index = HID usage ID, 0x00..0x38. */
static const char kUnshifted[] = "\0\0\0\0abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./";
static const char kShifted[]   = "\0\0\0\0ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?";
/* Keypad 0x54..0x63: / * - + Enter 1-9 0 . (digits and '.' only with NumLock on) */
static const char kKeypad[]    = "/*-+\n1234567890.";

_Static_assert(sizeof(kUnshifted) - 1 == 0x39, "kUnshifted must cover usages 0x00..0x38");
_Static_assert(sizeof(kShifted) - 1 == 0x39, "kShifted must cover usages 0x00..0x38");
_Static_assert(sizeof(kKeypad) - 1 == 0x10, "kKeypad must cover usages 0x54..0x63");

static char kbd_ascii(uint8_t kc, uint8_t mods){
	const bool shift = (mods & KEYMOD_SHIFT) != 0;
	if(kc < sizeof(kUnshifted) - 1){
		const char plain = kUnshifted[kc];
		if(!plain){return 0;}
		const bool letter = (kc >= KEY_A) && (kc <= KEY_Z);
		return (letter? (shift != g_caps): shift)? kShifted[kc]: plain;
	}
	if(kc == KEY_DELETE){return 0x7F;}
	if((kc >= 0x54) && (kc <= 0x63)){
		const uint8_t i = kc - 0x54;
		if(i >= 5 && !g_num){return 0;}		//	navigation function, not a character
		return kKeypad[i];
	}
	return 0;
}

/* ================================================================== */
/* Key state + event queue                                             */
/* ================================================================== */

static void queue_push(const kbd_event_t *e){
	if(g_qcount == KBD_QUEUE_LEN){g_qhead = (g_qhead + 1) % KBD_QUEUE_LEN;	g_qcount--;}	//	full: drop the oldest
	g_queue[(g_qhead + g_qcount) % KBD_QUEUE_LEN] = *e;
	g_qcount++;
}

static void queue_mark_released(uint8_t kc, uint64_t now){
	for(uint32_t i = g_qcount; i > 0; --i){
		kbd_event_t *e = &g_queue[(g_qhead + i - 1) % KBD_QUEUE_LEN];
		if((e->keycode == kc) && !e->release_us){e->release_us = now? now: 1;	return;}
	}
}

static void key_down(uint8_t kc, uint64_t now, bool queue){
	if(g_down[kc]){return;}
	g_down[kc] = true;	g_since[kc] = now;	g_down_count++;
	if(kc == KEY_CAPSLOCK){g_caps = !g_caps;	g_leds_dirty = true;}
	else if(kc == KEY_NUMLOCK){g_num = !g_num;	g_leds_dirty = true;}
	else if(kc == KEY_SCROLLLOCK){g_scroll = !g_scroll;	g_leds_dirty = true;}
	if(!queue){return;}
	const kbd_event_t e = {.keycode = kc, .ascii = kbd_ascii(kc, g_mods), .mods = g_mods, .press_us = now, .release_us = 0};
	queue_push(&e);
}

static void key_up(uint8_t kc, uint64_t now, bool queue){
	if(!g_down[kc]){return;}
	g_down[kc] = false;	g_down_count--;
	if(queue){queue_mark_released(kc, now);}
}

static void apply_modifiers(uint64_t now){
	uint8_t all = 0;
	for(uint32_t i = 0; i < g_nkbd; ++i){if(g_kbd[i].alive){all |= g_kbd[i].mods;}}
	g_mods = all;
	for(uint32_t bit = 0; bit < 8; ++bit){
		if(all & (1u << bit)){key_down(KEY_LCTRL + bit, now, false);}else{key_up(KEY_LCTRL + bit, now, false);}
	}
}

/* Diff a boot report against the previous one and generate press/release edges. */
static void kbd_process(kbd_t *k, const uint8_t *r, uint64_t now){
	bool phantom = true;							//	all six slots 0x01 = ErrorRollOver: keep the previous state
	for(uint32_t i = 2; i < KBD_REPORT_LEN; ++i){if(r[i] != 0x01){phantom = false;}}
	if(phantom){return;}

	k->mods = r[0];
	apply_modifiers(now);							//	before the keys, so Shift+A in one report yields 'A'

	for(uint32_t i = 2; i < KBD_REPORT_LEN; ++i){	//	new keys
		const uint8_t kc = r[i];
		if(kc < 0x04){continue;}					//	0 = none, 1..3 = error codes
		bool was = false;
		for(uint32_t j = 2; j < KBD_REPORT_LEN; ++j){if(k->prev[j] == kc){was = true;}}
		if(!was){key_down(kc, now, true);}
	}
	for(uint32_t i = 2; i < KBD_REPORT_LEN; ++i){	//	released keys
		const uint8_t kc = k->prev[i];
		if(kc < 0x04){continue;}
		bool still = false;
		for(uint32_t j = 2; j < KBD_REPORT_LEN; ++j){if(r[j] == kc){still = true;}}
		if(!still){key_up(kc, now, true);}
	}
	memcpy(k->prev, r, KBD_REPORT_LEN);
}

/* ================================================================== */
/* Device side                                                         */
/* ================================================================== */

static USBStatus_e kbd_submit(kbd_t *k){return hid_arm(g_ctrl, &k->pipe);}

static void kbd_send_leds(kbd_t *k){
	uint8_t led = (g_num? 1: 0) | (g_caps? 2: 0) | (g_scroll? 4: 0);
	usb_setup_packet_t s = {0x21 /* class, interface, host->device */, 0x09 /* SET_REPORT */, 0x0200 /* output report 0 */, k->pipe.iface, 1};
	xhci_control_transfer(g_ctrl, k->pipe.dev, &s, &led);		//	best effort: some keyboards stall this
}

static void kbd_drop(kbd_t *k){
	const uint64_t now = kbd_plat_time_us();
	k->alive = false;
	for(uint32_t i = 2; i < KBD_REPORT_LEN; ++i){if(k->prev[i] >= 0x04){key_up(k->prev[i], now, true);}}
	memset(k->prev, 0, sizeof(k->prev));
	k->mods = 0;
	apply_modifiers(now);
	_DebugPrintf("\nKeyboard on slot %z dropped", (uint64_t)k->pipe.dev->slot_id);
}

static bool kbd_attach(xhci_ctrl_t *c, xhci_dev_t *d){
	kbd_t *k = &g_kbd[g_nkbd];
	memset(k, 0, sizeof(*k));
	if(!hid_attach(c, d, HID_PROTOCOL_KBD, KBD_REPORT_LEN, &k->pipe)){return false;}
	k->alive = true;
	g_nkbd++;
	g_leds_dirty = true;
	return true;
}

USBStatus_e KeyboardInit(xhci_ctrl_t *c){
<<<<<<< Updated upstream
	// _DebugPrintf("\nInitialising Keyboard:\t0x%0z:0x%0z", 
	// 	*(uint64_t *)((uint64_t)_DebugPrintf + 0x591a + 8), 
	// 	*(uint64_t *)((uint64_t)xhci_scan_ports + 0x5922 + 8));
=======
	_DebugPrintf("\nInitialising Keyboard:\t0x%0z", xhci_scan_ports);
>>>>>>> Stashed changes
	if(!c){return USBStatusInvalidArgument;}
	g_ctrl = c;		xhci_scan_ports(c);
	_DebugPrintf("\t%z:%z", (uint64_t)c->max_ports, (uint64_t)g_nkbd);
	for(uint32_t s = 0; (s <= c->max_ports) && (g_nkbd < KBD_MAX_DEVICES); ++s){
		_DebugPrintf("%z", (uint64_t)s);
		xhci_dev_t *d = c->slots[s];
		if(!d){continue;}
		bool claimed = false;
		for(uint32_t i = 0; i < g_nkbd; ++i){if(g_kbd[i].pipe.dev == d){claimed = true;	break;}}
		if(!claimed){_DebugPrintf("\tAttaching Keyboard");	kbd_attach(c, d);}
	}
	return KeyboardCount()? USBStatusSuccess: USBStatusUnsupported;
}

uint32_t KeyboardCount(void){uint32_t n = 0;	for(uint32_t i = 0; i < g_nkbd; ++i){if(g_kbd[i].alive){n++;}}	return n;}

/* ================================================================== */
/* Polling                                                             */
/* ================================================================== */

void KeyboardPoll(void){
	if(!g_ctrl || g_polling){return;}
	g_polling = true;
	xhci_poll_events(g_ctrl);
	for(uint32_t i = 0; i < g_nkbd; ++i){
		kbd_t *k = &g_kbd[i];
		xhci_completion_t done;
		if(!k->alive || !xhci_take_completion(k->pipe.dev, k->pipe.ep_addr, &done)){continue;}

		if((done.code == XHCI_CC_SUCCESS) || (done.code == XHCI_CC_SHORT_PACKET)){
			uint8_t report[KBD_REPORT_LEN];
			memcpy(report, k->pipe.buf, KBD_REPORT_LEN);
			const uint32_t got = (done.residual < k->pipe.report_len)? (k->pipe.report_len - done.residual): 0;
			for(uint32_t j = got; j < KBD_REPORT_LEN; ++j){report[j] = 0;}
			k->errors = 0;
			if(kbd_submit(k) != USBStatusSuccess){kbd_drop(k);}		//	re-arm before processing so no report is missed
			kbd_process(k, report, kbd_plat_time_us());
		}else{														//	halted endpoint: reset it and carry on, up to a limit
			if((++k->errors > KBD_MAX_ERRORS) || (xhci_recover_endpoint(g_ctrl, k->pipe.dev, k->pipe.ep_addr) != USBStatusSuccess) || (kbd_submit(k) != USBStatusSuccess)){
				kbd_drop(k);
			}
		}
	}
	if(g_leds_dirty){
		g_leds_dirty = false;
		for(uint32_t i = 0; i < g_nkbd; ++i){if(g_kbd[i].alive){kbd_send_leds(&g_kbd[i]);}}
	}
	g_polling = false;
}

void KeyboardFlush(void){
	KeyboardPoll();
	g_qhead = g_qcount = 0;
}

/* ================================================================== */
/* Query API                                                           */
/* ================================================================== */

bool GetPressedKey(KeyPress_t *out){
	KeyboardPoll();
	if(!g_qcount){return false;}
	const kbd_event_t e = g_queue[g_qhead];
	g_qhead = (g_qhead + 1) % KBD_QUEUE_LEN;
	g_qcount--;
	if(out){
		const uint64_t now = kbd_plat_time_us();
		out->Keycode = e.keycode;	out->Ascii = e.ascii;	out->Modifiers = e.mods;
		out->Held = (e.release_us == 0);
		out->PressedAtUs = e.press_us;
		out->HoldTimeUs = (e.release_us? e.release_us: now) - e.press_us;
	}
	return true;
}

bool IsKeyPressed(uint8_t Keycode){
	KeyboardPoll();
	return (Keycode == KEY_ANY)? (g_down_count > 0): g_down[Keycode];
}

uint64_t GetKeyHoldTime(uint8_t Keycode){
	KeyboardPoll();
	return (Keycode != KEY_ANY && g_down[Keycode])? (kbd_plat_time_us() - g_since[Keycode]): 0;
}

bool WaitTillKeyPress(KeyPress_t *out, uint64_t TimeoutUs){
	const uint64_t start = kbd_plat_time_us();
	while(true){
		if(GetPressedKey(out)){return true;}
		if(!KeyboardCount()){return false;}					//	nothing to wait on
		if(TimeoutUs && ((kbd_plat_time_us() - start) >= TimeoutUs)){return false;}
		xhci_plat_delay_us(200);
	}
}