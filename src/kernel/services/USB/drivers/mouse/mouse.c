#include "mouse.h"
#include "src/kernel/services/USB/drivers/hid/hid.h"

#define MOUSE_MAX_DEVICES	4
#define MOUSE_QUEUE_LEN		64
#define MOUSE_REPORT_MAX	8		/* boot report: buttons, dx, dy, (wheel) - we never need more */
#define MOUSE_MAX_ERRORS	3		/* consecutive failed completions before a mouse is dropped */

/* ================================================================== */
/* State                                                               */
/* ================================================================== */

typedef struct {
	hid_pipe_t pipe;
	uint8_t  buttons;				/* buttons this device holds */
	uint8_t  errors;
	bool     alive;
} mouse_t;

static xhci_ctrl_t *g_ctrl;
static mouse_t      g_mouse[MOUSE_MAX_DEVICES];
static uint32_t     g_nmouse;

static int32_t      g_x, g_y, g_maxx = 1279, g_maxy = 799;
static uint8_t      g_buttons;		/* union over all mice */
static uint64_t     g_since[MOUSE_BUTTON_COUNT];

static MouseEvent_t g_queue[MOUSE_QUEUE_LEN];
static uint32_t     g_qhead, g_qcount;
static MouseEvent_t g_last, g_last_click;
static bool         g_have_last, g_have_click;

static bool         g_polling;

/* ================================================================== */
/* Event generation                                                    */
/* ================================================================== */

static int32_t clamp32(int32_t v, int32_t lo, int32_t hi){return (v < lo)? lo: ((v > hi)? hi: v);}

static bool move_only(const MouseEvent_t *e){return !e->Pressed && !e->Released && !e->Wheel;}

static void queue_push(const MouseEvent_t *e){
	if(g_qcount && move_only(e)){							//	coalesce runs of pure motion so a fast mouse can't flood the queue
		MouseEvent_t *t = &g_queue[(g_qhead + g_qcount - 1) % MOUSE_QUEUE_LEN];
		if(move_only(t)){
			t->DeltaX += e->DeltaX;	t->DeltaY += e->DeltaY;
			t->X = e->X;	t->Y = e->Y;	t->Moved = true;	t->TimestampUs = e->TimestampUs;
			return;
		}
	}
	if(g_qcount == MOUSE_QUEUE_LEN){g_qhead = (g_qhead + 1) % MOUSE_QUEUE_LEN;	g_qcount--;}	//	full: drop the oldest
	g_queue[(g_qhead + g_qcount) % MOUSE_QUEUE_LEN] = *e;
	g_qcount++;
}

/* Fold one device's new state into the global cursor/button state and emit an event if anything changed. */
static void mouse_apply(mouse_t *m, uint8_t buttons, int32_t dx, int32_t dy, int32_t wheel, uint64_t now){
	m->buttons = buttons & ((1u << MOUSE_BUTTON_COUNT) - 1);
	uint8_t all = 0;
	for(uint32_t i = 0; i < g_nmouse; ++i){if(g_mouse[i].alive){all |= g_mouse[i].buttons;}}
	const uint8_t pressed = all & ~g_buttons, released = g_buttons & ~all;
	g_buttons = all;
	if(!dx && !dy && !wheel && !pressed && !released){return;}

	g_x = clamp32(g_x + dx, 0, g_maxx);
	g_y = clamp32(g_y + dy, 0, g_maxy);
	MouseEvent_t e = {
		.X = g_x, .Y = g_y, .DeltaX = dx, .DeltaY = dy, .Wheel = wheel,
		.Buttons = all, .Pressed = pressed, .Released = released,
		.Moved = (dx || dy), .ClickHappened = (released != 0), .TimestampUs = now
	};
	bool first = true;
	for(uint32_t b = 0; b < MOUSE_BUTTON_COUNT; ++b){
		const uint8_t bit = 1u << b;
		if(pressed & bit){g_since[b] = now;}
		if(released & bit){
			e.ButtonHoldUs[b] = now - g_since[b];
			if(first){e.HoldTimeUs = e.ButtonHoldUs[b];	first = false;}
		}
	}
	queue_push(&e);
	g_last = e;	g_have_last = true;
	if(e.ClickHappened){g_last_click = e;	g_have_click = true;}
}

/* ================================================================== */
/* Device side                                                         */
/* ================================================================== */

static void mouse_drop(mouse_t *m){
	m->alive = false;
	mouse_apply(m, 0, 0, 0, 0, kbd_plat_time_us());			//	releases anything this mouse was holding
	_DebugPrintf("\nMouse on slot %z dropped", (uint64_t)m->pipe.dev->slot_id);
}

static bool mouse_attach(xhci_ctrl_t *c, xhci_dev_t *d){
	mouse_t *m = &g_mouse[g_nmouse];
	memset(m, 0, sizeof(*m));
	if(!hid_attach(c, d, HID_PROTOCOL_MOUSE, MOUSE_REPORT_MAX, &m->pipe)){return false;}
	m->alive = true;
	g_nmouse++;
	return true;
}

USBStatus_e MouseInit(xhci_ctrl_t *c){
	if(!c){return USBStatusInvalidArgument;}
	g_ctrl = c;
	xhci_scan_ports(c);										//	enumerate anything newly connected
	for(uint32_t s = 1; (s <= c->max_slots) && (g_nmouse < MOUSE_MAX_DEVICES); ++s){
		xhci_dev_t *d = c->slots[s];
		if(!d){continue;}
		bool claimed = false;
		for(uint32_t i = 0; i < g_nmouse; ++i){if(g_mouse[i].pipe.dev == d){claimed = true;}}
		if(!claimed){mouse_attach(c, d);}
	}
	return MouseCount()? USBStatusSuccess: USBStatusUnsupported;
}

uint32_t MouseCount(void){
	uint32_t n = 0;
	for(uint32_t i = 0; i < g_nmouse; ++i){if(g_mouse[i].alive){n++;}}
	return n;
}

/* ================================================================== */
/* Polling                                                             */
/* ================================================================== */

void MousePoll(void){
	if(!g_ctrl || g_polling){return;}
	g_polling = true;
	xhci_poll_events(g_ctrl);
	for(uint32_t i = 0; i < g_nmouse; ++i){
		mouse_t *m = &g_mouse[i];
		xhci_completion_t done;
		if(!m->alive || !xhci_take_completion(m->pipe.dev, m->pipe.ep_addr, &done)){continue;}

		if((done.code == XHCI_CC_SUCCESS) || (done.code == XHCI_CC_SHORT_PACKET)){
			const uint32_t want = m->pipe.report_len, got = (done.residual < want)? (want - done.residual): 0;
			uint8_t r[MOUSE_REPORT_MAX] = {0};
			memcpy(r, m->pipe.buf, (got < MOUSE_REPORT_MAX)? got: MOUSE_REPORT_MAX);
			m->errors = 0;
			if(hid_arm(g_ctrl, &m->pipe) != USBStatusSuccess){mouse_drop(m);}	//	re-arm before processing so no report is missed
			if(got >= 3){													//	buttons, dx, dy; the wheel byte is optional
				mouse_apply(m, r[0], (int8_t)r[1], (int8_t)r[2], (got >= 4)? (int8_t)r[3]: 0, kbd_plat_time_us());
			}
		}else{																//	halted endpoint: reset it and carry on, up to a limit
			if((++m->errors > MOUSE_MAX_ERRORS) || (xhci_recover_endpoint(g_ctrl, m->pipe.dev, m->pipe.ep_addr) != USBStatusSuccess) || (hid_arm(g_ctrl, &m->pipe) != USBStatusSuccess)){
				mouse_drop(m);
			}
		}
	}
	g_polling = false;
}

void MouseFlush(void){
	MousePoll();
	g_qhead = g_qcount = 0;
}

/* ================================================================== */
/* Query API                                                           */
/* ================================================================== */

void MouseSetBounds(uint32_t Width, uint32_t Height){
	if(!Width || !Height){return;}
	g_maxx = (Width > (uint32_t)INT32_MAX)? INT32_MAX: (int32_t)Width - 1;
	g_maxy = (Height > (uint32_t)INT32_MAX)? INT32_MAX: (int32_t)Height - 1;
	g_x = clamp32(g_x, 0, g_maxx);
	g_y = clamp32(g_y, 0, g_maxy);
}

void MouseSetPosition(int32_t X, int32_t Y){
	g_x = clamp32(X, 0, g_maxx);
	g_y = clamp32(Y, 0, g_maxy);
}

int32_t GetMouseX(void){MousePoll();	return g_x;}
int32_t GetMouseY(void){MousePoll();	return g_y;}

bool GetLastMouseEvent(MouseEvent_t *out){
	MousePoll();
	if(!g_have_last){return false;}
	if(out){*out = g_last;}
	return true;
}

bool GetLastMouseClick(MouseEvent_t *out){
	MousePoll();
	if(!g_have_click){return false;}
	if(out){*out = g_last_click;}
	return true;
}

uint64_t GetMouseHoldTime(uint8_t Button){
	MousePoll();
	for(uint32_t b = 0; b < MOUSE_BUTTON_COUNT; ++b){
		if(Button & (1u << b)){return (g_buttons & (1u << b))? (kbd_plat_time_us() - g_since[b]): 0;}
	}
	return 0;
}

bool WaitMouseEvent(MouseEvent_t *out, uint64_t TimeoutUs){
	const uint64_t start = kbd_plat_time_us();
	while(true){
		MousePoll();
		if(g_qcount){
			if(out){*out = g_queue[g_qhead];}
			g_qhead = (g_qhead + 1) % MOUSE_QUEUE_LEN;
			g_qcount--;
			return true;
		}
		if(!MouseCount()){return false;}						//	nothing to wait on
		if(TimeoutUs && ((kbd_plat_time_us() - start) >= TimeoutUs)){return false;}
		xhci_plat_delay_us(200);
	}
}