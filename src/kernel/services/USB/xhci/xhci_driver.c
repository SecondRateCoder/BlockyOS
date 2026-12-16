#include "xhci_driver.h"

#define CMD_RING_TRBS		256
#define EVT_RING_TRBS		256
#define XFER_RING_TRBS		256
#define CMD_TIMEOUT_MS		1000
#define XFER_TIMEOUT_MS		5000
#define MAX_TD_TRBS			64
#define TRB_MAX_LEN			0x10000u	/* a TD buffer must not cross a 64 KiB boundary */

/* ================================================================== */
/* MMIO + small helpers                                                */
/* ================================================================== */

static inline uint32_t rd32(const volatile void *p){ return *(const volatile uint32_t *)p; }
static inline void wr32(volatile void *p, uint32_t v){ *(volatile uint32_t *)p = v; }
/* Low dword first, then high: valid whether or not the HC does 64-bit MMIO. */
static inline void wr64(volatile void *p, uint64_t v){
	wr32(p, (uint32_t)v);
	wr32((volatile uint8_t *)p + 4, (uint32_t)(v >> 32));
}

static bool wait_for(const volatile void *reg, uint32_t mask, uint32_t val, uint32_t timeout_ms){
	for(uint32_t i = 0; i < timeout_ms * 10; i++){
		if((rd32(reg) & mask) == val){return true;}
		xhci_plat_delay_us(100);
	}
	return (rd32(reg) & mask) == val;
}

static void *dma_alloc(xhci_ctrl_t *c, size_t size, size_t align, uint64_t *phys){
	void *v = xhci_plat_dma_alloc(size, align, phys);
	if(!v){return NULL;}
	if(!c->ac64 && (*phys >> 32)){_DebugPrintf("\nXHCI: DMA block above 4GB but AC64=0");	xhci_plat_dma_free(v, size); return NULL;}
	/* The xHC silently ignores the low bits of base addresses, so a block that
	 * is not aligned as requested corrupts the rings instead of failing. */
	if(align && (((uint64_t)(size_t)v & (align - 1)) || (*phys & (align - 1)))){
		_DebugPrintf("\nXHCI: misaligned DMA block v=0x%0z p=0x%0z align=0x%0z", (uint64_t)(size_t)v, *phys, (uint64_t)align);
		c->init_stage = 0xFE;
		xhci_plat_dma_free(v, size);
		return NULL;
	}
	return v;
}

static USBStatus_e cc_to_status(uint8_t cc){
	switch(cc){
		case XHCI_CC_SUCCESS:
		case XHCI_CC_SHORT_PACKET:		return USBStatusSuccess;
		case XHCI_CC_STALL:				return USBStatusStall;
		case XHCI_CC_DATA_BUFFER:
		case XHCI_CC_BABBLE:			return USBStatusBufferError;
		case XHCI_CC_USB_TRANSACTION:	return USBStatusCRCError;
		case XHCI_CC_TRB_ERROR:			return USBStatusInvalidArgument;
		case XHCI_CC_RESOURCE:
		case XHCI_CC_BANDWIDTH:
		case XHCI_CC_NO_SLOTS:			return USBStatusNoMemory;
		default:						return USBStatusControllerError;
	}
}

/* ================================================================== */
/* LAYER 1: PACKET TRANSFER - rings, commands, events                  */
/* ================================================================== */

static USBStatus_e ring_alloc(xhci_ctrl_t *c, xhci_ring_t *r, uint32_t trbs, bool producer){
	r->trbs = dma_alloc(c, trbs * sizeof(xhci_trb_t), 4096, &r->phys);
	if(!r->trbs){return USBStatusNoMemory;}
	r->size = trbs; r->idx = 0; r->cycle = 1;
	if(producer){	/* last slot is a Link TRB back to slot 0 */
		xhci_trb_t link = {.param = r->phys, .status = 0, .control = XHCI_TRB_TYPE(XHCI_TRB_LINK) | XHCI_TRB_TC};
		r->trbs[trbs - 1] = link;
	}
	return USBStatusSuccess;
}

static void ring_free(xhci_ring_t *r){
	if(r->trbs){xhci_plat_dma_free((void *)r->trbs, r->size * sizeof(xhci_trb_t));}
	r->trbs = NULL;
}

/* Producer side. Returns the bus address of the TRB just written. The cycle
 * bit is written LAST so the controller never sees a half-built TRB. */
uint64_t xhci_ring_enqueue(xhci_ring_t *r, uint64_t param, uint32_t status, uint32_t control){
	uint64_t addr = r->phys + (uint64_t)r->idx * sizeof(xhci_trb_t);
	volatile xhci_trb_t *t = &r->trbs[r->idx];
	t->param = param;
	t->status = status;
	xhci_mb();
	t->control = (control & ~XHCI_TRB_C) | r->cycle;

	if(++r->idx == r->size - 1){	/* reached the Link TRB: hand it over and wrap */
		volatile xhci_trb_t *l = &r->trbs[r->idx];
		l->param = r->phys;
		l->status = 0;
		xhci_mb();
		/* Keep the chain bit if the TD continues past the wrap point. */
		l->control = XHCI_TRB_TYPE(XHCI_TRB_LINK) | XHCI_TRB_TC | (control & XHCI_TRB_CH) | r->cycle;
		r->idx = 0;
		r->cycle ^= 1;
	}
	return addr;
}

void xhci_ring_doorbell(xhci_ctrl_t *c, uint8_t slot, uint8_t target){
	xhci_mb();
	wr32(&c->db[slot], target);
}

/* Consumer side. Non-blocking: returns false if the ring is empty. */
bool xhci_event_poll(xhci_ctrl_t *c, xhci_event_t *ev){
	xhci_ring_t *r = &c->evt_ring;
	volatile xhci_trb_t *t = &r->trbs[r->idx];
	uint32_t ctl = t->control;
	if((ctl & XHCI_TRB_C) != r->cycle){return false;}
	xhci_mb();									/* read the rest only after seeing the cycle bit */
	uint64_t param = t->param;
	uint32_t status = t->status;

	ev->type = (ctl >> 10) & 0x3F;
	ev->code = status >> 24;
	ev->residual = status & 0xFFFFFF;
	ev->slot = ctl >> 24;
	ev->ep = (ctl >> 16) & 0x1F;
	ev->port = (param >> 24) & UINT8_MAX;
	ev->trb_phys = param;

	if(++r->idx == r->size){r->idx = 0; r->cycle ^= 1;}
	/* Tell the HC how far we've consumed, and clear Event Handler Busy. */
	wr64(&c->rt->ir[0].erdp, (r->phys + (uint64_t)r->idx * sizeof(xhci_trb_t)) | XHCI_ERDP_EHB);
	return true;
}

typedef struct {
	uint8_t  type;		/* XHCI_EVT_CMD_COMPLETION or XHCI_EVT_TRANSFER */
	uint8_t  slot, ep;
	uint64_t trb;		/* command: exact TRB. control transfer: status-stage TRB. bulk: 0 */
} wait_t;

static bool event_matches(const wait_t *w, const xhci_event_t *e){
	if(e->type != w->type){return false;}
	if(w->type == XHCI_EVT_CMD_COMPLETION){return e->trb_phys == w->trb;}
	if(e->slot != w->slot || e->ep != w->ep){return false;}
	if(!w->trb){return true;}	/* bulk/interrupt: one TD in flight per endpoint */
	/* Control: finished at the Status stage, or at the first hard error.
	 * (A Short Packet report on the Data stage is not the end of the TD.) */
	return e->trb_phys == w->trb || (e->code != XHCI_CC_SUCCESS && e->code != XHCI_CC_SHORT_PACKET);
}

/* Events nobody is waiting for right now: latch port changes, and remember transfer
 * completions per endpoint so non-blocking users (see xhci_submit) can pick them up. */
static void stash_event(xhci_ctrl_t *c, const xhci_event_t *e){
	if(e->type == XHCI_EVT_PORT_STATUS){
		if(e->port){c->port_changed[e->port - 1] = true;}
	}else if(e->type == XHCI_EVT_TRANSFER && e->slot && c->slots[e->slot] && e->ep < 32){
		c->slots[e->slot]->ep_done[e->ep] = (xhci_completion_t){
			.valid = true, .code = e->code, .residual = e->residual, .trb_phys = e->trb_phys};
	}
}

/* Poll the event ring until `w` matches. Events that don't match are stashed, not lost. */
static USBStatus_e wait_event(xhci_ctrl_t *c, const wait_t *w, xhci_event_t *out, uint32_t timeout_ms){
	xhci_event_t e;
	for(uint32_t waited_us = 0; waited_us < timeout_ms * 1000; ){
		if(!xhci_event_poll(c, &e)){xhci_plat_delay_us(50); waited_us += 50; continue;}
		if(event_matches(w, &e)){*out = e; return USBStatusSuccess;}
		stash_event(c, &e);
	}
	return USBStatusTimeout;
}

USBStatus_e xhci_command(xhci_ctrl_t *c, uint64_t param, uint32_t status, uint32_t control, xhci_event_t *ev){
	xhci_event_t local;
	uint64_t trb = xhci_ring_enqueue(&c->cmd_ring, param, status, control);
	xhci_ring_doorbell(c, 0, 0);
	wait_t w = {.type = XHCI_EVT_CMD_COMPLETION, .trb = trb};
	USBStatus_e st = wait_event(c, &w, &local, CMD_TIMEOUT_MS);
	if(st != USBStatusSuccess){return st;}
	if(ev){*ev = local;}
	return cc_to_status(local.code);
}

/* ================================================================== */
/* LAYER 0: controller bring-up                                        */
/* ================================================================== */

static void parse_ext_caps(xhci_ctrl_t *c){
	uint32_t xecp = rd32(&c->cap->hccparams1) >> 16;
	if(!xecp){return;}
	volatile uint32_t *p = (volatile uint32_t *)((volatile uint8_t *)c->cap + xecp * 4);
	for(int guard = 0; guard < 256; guard++){
		xhci_ext_cap_hdr_t h = {.raw = rd32(p)};
		_DebugPrintf("\nCap(0x%0z):\t{.CAPID: %z, .SPEC: %z, .NEXT: %z}", (uint64_t)h.cap_id, (uint64_t)h.cap_spec, (uint64_t)h.next_ptr);
		if(h.cap_id == 1){			/* USB Legacy Support: take the controller from the BIOS */
			uint32_t sup = rd32(p);
			if(sup & (1u << 16)){
				wr32(p, sup | (1u << 24));
				wait_for(p, 1u << 16, 0, 1000);
			}
			uint32_t ctl = rd32(p + 1);
			ctl &= ~((1u << 0) | (1u << 4) | (1u << 13) | (1u << 14) | (1u << 15));	/* SMI enables off */
			ctl |= (1u << 20) | (1u << 29) | (1u << 30) | (1u << 31);				/* ack RW1C status */
			wr32(p + 1, ctl);
		}else if(h.cap_id == 2){	/* Supported Protocol: which ports are USB2 vs USB3 */
			uint32_t d0 = rd32(p), d2 = rd32(p + 2), d3 = rd32(p + 3);
			uint8_t major = d0 >> 24, first = d2 & UINT8_MAX, count = (d2 >> 8) & UINT8_MAX, stype = d3 & 0x1F;
			for(uint32_t i = 0; first && i < count; i++){
				uint32_t idx = (uint32_t)first - 1 + i;
				if(idx < c->max_ports){c->port_major[idx] = major; c->port_slot_type[idx] = stype;}
			}
		}
		if(!h.next_ptr){break;}
		p += h.next_ptr;
	}
}

USBStatus_e xhci_init(xhci_ctrl_t *c, void *mmio){
	if(!c || !mmio){return USBStatusInvalidArgument;}
	memset(c, 0, sizeof(*c));

	c->cap = (volatile xhci_cap_regs_t *)mmio;
	uint8_t *base = (uint8_t *)mmio;
	c->op    = (volatile xhci_op_regs_t *)(base + (rd32(c->cap) & 0xFFu));
	c->ports = (volatile xhci_port_regs_t *)((uint8_t *)c->op + 0x400);
	c->rt    = (volatile xhci_runtime_t *)(base + (rd32(&c->cap->rtsoff) & ~0x1Fu));
	c->db    = (volatile uint32_t *)(base + (rd32(&c->cap->dboff) & ~0x3u));
	_DebugPrintf("\nCAP:\t{.Len: %z, .Ver: 0x%0z, .HCSPARAM1: 0b%2z, .HCSPARAM2: 0b%2z, .HCSPARAM3: 0b%2z, .HCCPARAM1: 0b%2z, .DBOFF: 0b%2z, .RTSOFF: 0b%2z, .HCCPARAM2: 0b%2z}", 
		(uint64_t)c->cap->caplength, (uint64_t)c->cap->hciversion, 
		(uint64_t)*(uint32_t *)&c->cap->hcsparams1, (uint64_t)*(uint32_t *)&c->cap->hcsparams2, 
		(uint64_t)*(uint32_t *)&c->cap->hcsparams3, (uint64_t)*(uint32_t *)&c->cap->hccparams1, 
		(uint64_t)*(uint32_t *)&c->cap->dboff, (uint64_t)*(uint32_t *)&c->cap->rtsoff, 
		(uint64_t)*(uint32_t *)&c->cap->hccparams2);

	uint32_t hcs1 = rd32(&c->cap->hcsparams1), hcs2 = rd32(&c->cap->hcsparams2), hcc1 = rd32(&c->cap->hccparams1);
	c->max_slots = hcs1 & UINT8_MAX;
	c->max_ports = (hcs1 >> 24) & UINT8_MAX;
	c->ac64 = hcc1 & 1;
	c->ctx_size = (hcc1 & (1u << 2)) ? 64 : 32;
	uint32_t scratch = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
	parse_ext_caps(c);
	/* Pre-flight: a wrong/unmapped/decode-disabled BAR typically reads as
	 * all-ones (or zeros). Reject it here with Unsupported. */
	{
		uint32_t cap0 = rd32(c->cap);
		uint8_t  caplen = cap0 & UINT8_MAX;
		uint16_t hciver = cap0 >> 16;
		if(cap0 == UINT32_MAX || cap0 == 0 || caplen < 0x20 || hciver < 0x0090 || hciver > 0x01FF ||
			!c->max_slots || !c->max_ports){return USBStatusUnsupported;}
	}


	/* Stop, then reset. */
	c->init_stage = 1;
	uint32_t cmd = rd32(&c->op->usbcmd);
	if(cmd & XHCI_USBCMD_RS){
		wr32(&c->op->usbcmd, cmd & ~XHCI_USBCMD_RS);
		if(!wait_for(&c->op->usbsts, XHCI_USBSTS_HCH, XHCI_USBSTS_HCH, 100)){return USBStatusTimeout;}
	}
	c->init_stage = 2;
	wr32(&c->op->usbcmd, XHCI_USBCMD_HCRST);
	if(!wait_for(&c->op->usbcmd, XHCI_USBCMD_HCRST, 0, 1000)){return USBStatusTimeout;}
	c->init_stage = 3;
	if(!wait_for(&c->op->usbsts, XHCI_USBSTS_CNR, 0, 1000)){return USBStatusTimeout;}

	c->init_stage = 4;
	/* Page size: lowest set bit n means 2^(n+12). */
	uint32_t _ps = rd32(&c->op->pagesize), ps = _ps & UINT16_MAX;
	if(!ps){return USBStatusControllerError;}
	c->page_size = 1u << (12 + __builtin_ctz(ps));

	wr32(&c->op->config, (rd32(&c->op->config) & ~0xFFu) | c->max_slots);

	/* DCBAA: entry 0 = scratchpad array, entry n = device context of slot n. */
	c->dcbaa = dma_alloc(c, 4096, 4096, &c->dcbaa_phys);
	if(!c->dcbaa){return USBStatusNoMemory;}
	if(scratch){
		size_t sz = (scratch * sizeof(uint64_t) + 63) & ~(size_t)63;
		c->sp_array = dma_alloc(c, sz, 4096, &c->sp_phys);
		if(!c->sp_array){return USBStatusNoMemory;}
		for(uint32_t i = 0; i < scratch; i++){
			uint64_t pp;
			if(!dma_alloc(c, c->page_size, c->page_size, &pp)){return USBStatusNoMemory;}
			c->sp_array[i] = pp;
		}
		c->dcbaa[0] = c->sp_phys;
	}
	wr64(&c->op->dcbaap, c->dcbaa_phys);

	/* Command ring. RCS (bit 0) must match the ring's initial cycle state. */
	USBStatus_e st = ring_alloc(c, &c->cmd_ring, CMD_RING_TRBS, true);
	if(st != USBStatusSuccess){return st;}
	wr64(&c->op->crcr, c->cmd_ring.phys | 1);

	/* Event ring: one segment, interrupter 0. ERSTBA is written last because
	 * that write is what arms the interrupter. */
	st = ring_alloc(c, &c->evt_ring, EVT_RING_TRBS, false);
	if(st != USBStatusSuccess){return st;}
	c->erst = dma_alloc(c, 64, 64, &c->erst_phys);
	if(!c->erst){return USBStatusNoMemory;}
	c->erst[0].base = c->evt_ring.phys;
	c->erst[0].size = EVT_RING_TRBS;
	wr32(&c->rt->ir[0].erstsz, 1);
	wr64(&c->rt->ir[0].erdp, c->evt_ring.phys);
	wr64(&c->rt->ir[0].erstba, c->erst_phys);
	/* IMAN.IE / USBCMD.INTE stay 0: this driver polls the event ring. */

	c->init_stage = 5;
	wr32(&c->op->usbsts, XHCI_USBSTS_RW1C);
	wr32(&c->op->usbcmd, rd32(&c->op->usbcmd) | XHCI_USBCMD_RS);
	if(!wait_for(&c->op->usbsts, XHCI_USBSTS_HCH, 0, 100)){return USBStatusTimeout;}
	if(rd32(&c->op->usbsts) & XHCI_USBSTS_HCE){return USBStatusControllerError;}

	c->init_stage = 6;
	/* Sanity check the whole command/event path. */
	_DebugPrintf("\tTest Cmd");
	return xhci_command(c, 0, 0, XHCI_TRB_TYPE(XHCI_CMD_NOOP), NULL);
}

void xhci_shutdown(xhci_ctrl_t *c){
	for(int i = 1; i <= c->max_slots; i++){if(c->slots[i]){xhci_dev_destroy(c, c->slots[i]);}}
	wr32(&c->op->usbcmd, rd32(&c->op->usbcmd) & ~XHCI_USBCMD_RS);
	wait_for(&c->op->usbsts, XHCI_USBSTS_HCH, XHCI_USBSTS_HCH, 100);
}

/* ================================================================== */
/* LAYER 3 (part 1): slots, contexts, endpoint recovery                */
/* ================================================================== */

static uint16_t default_ep0_mps(uint8_t speed){
	switch(speed){
		case XHCI_SPEED_HIGH:	return 64;
		case XHCI_SPEED_SUPER:
		case XHCI_SPEED_SUPER_PLUS:	return 512;
		default:				return 8;		/* LS/FS: corrected after the first 8 descriptor bytes */
	}
}

static xhci_ring_t *new_xfer_ring(xhci_ctrl_t *c){
	xhci_ring_t *r = xhci_plat_alloc(sizeof(*r));
	if(!r){return NULL;}
	if(ring_alloc(c, r, XFER_RING_TRBS, true) != USBStatusSuccess){xhci_plat_free(r); return NULL;}
	return r;
}

static void free_xfer_ring(xhci_ring_t *r){
	if(!r){return;}
	ring_free(r);
	xhci_plat_free(r);
}

/* Reset Endpoint (clears Halted) + Set TR Dequeue Pointer (skip the dead TD). */
static USBStatus_e recover_endpoint(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t dci){
	xhci_ring_t *r = d->ring[dci];
	if(!r){return USBStatusInvalidArgument;}
	/* May legitimately fail with Context State Error if the EP wasn't halted. */
	xhci_command(c, 0, 0, XHCI_TRB_TYPE(XHCI_CMD_RESET_EP) | XHCI_TRB_SLOT(d->slot_id) | XHCI_TRB_EPID(dci), NULL);
	uint64_t deq = (r->phys + (uint64_t)r->idx * sizeof(xhci_trb_t)) | r->cycle;
	return xhci_command(c, deq, 0, XHCI_TRB_TYPE(XHCI_CMD_SET_TR_DEQ) | XHCI_TRB_SLOT(d->slot_id) | XHCI_TRB_EPID(dci), NULL);
}

static USBStatus_e enable_slot(xhci_ctrl_t *c, uint8_t port, uint8_t *slot){
	xhci_event_t ev;
	USBStatus_e st = xhci_command(c, 0, 0, XHCI_TRB_TYPE(XHCI_CMD_ENABLE_SLOT) | ((uint32_t)c->port_slot_type[port] << 16), &ev);
	if(st == USBStatusSuccess){*slot = ev.slot;}
	return st;
}

static USBStatus_e address_device(xhci_ctrl_t *c, xhci_dev_t *d){
	const uint8_t csz = c->ctx_size;
	d->in_ctx  = dma_alloc(c, csz * 33, 4096, &d->in_phys);
	d->out_ctx = dma_alloc(c, csz * 32, 4096, &d->out_phys);
	d->ring[1] = new_xfer_ring(c);
	if(!d->in_ctx || !d->out_ctx || !d->ring[1]){return USBStatusNoMemory;}
	d->ep0_mps = default_ep0_mps(d->speed);
	d->ep_mps[1] = d->ep0_mps;

	xhci_input_ctrl_ctx_t *icc = xhci_ctx_at(d->in_ctx, csz, 0);
	xhci_slot_ctx_t *sc = xhci_ctx_at(d->in_ctx, csz, 1);
	xhci_ep_ctx_t *ep0 = xhci_ctx_at(d->in_ctx, csz, 2);
	icc->add_flags = (1u << 0) | (1u << 1);			/* slot + EP0 */
	sc->speed = d->speed;
	sc->ctx_entries = 1;
	sc->root_hub_port = d->port + 1;
	ep0->ep_type = XHCI_EP_CONTROL;
	ep0->cerr = 3;
	ep0->max_packet = d->ep0_mps;
	ep0->avg_trb_len = 8;
	ep0->tr_deq = d->ring[1]->phys | d->ring[1]->cycle;

	c->dcbaa[d->slot_id] = d->out_phys;
	return xhci_command(c, d->in_phys, 0, XHCI_TRB_TYPE(XHCI_CMD_ADDRESS_DEVICE) | XHCI_TRB_SLOT(d->slot_id), NULL);
}

static USBStatus_e update_ep0_mps(xhci_ctrl_t *c, xhci_dev_t *d, uint16_t mps){
	const uint8_t csz = c->ctx_size;
	memset(d->in_ctx, 0, csz * 33);
	xhci_input_ctrl_ctx_t *icc = xhci_ctx_at(d->in_ctx, csz, 0);
	xhci_ep_ctx_t *ep0 = xhci_ctx_at(d->in_ctx, csz, 2);
	icc->add_flags = 1u << 1;
	ep0->max_packet = mps;
	USBStatus_e st = xhci_command(c, d->in_phys, 0, XHCI_TRB_TYPE(XHCI_CMD_EVALUATE_CTX) | XHCI_TRB_SLOT(d->slot_id), NULL);
	if(st == USBStatusSuccess){d->ep0_mps = d->ep_mps[1] = mps;}
	return st;
}

void xhci_dev_destroy(xhci_ctrl_t *c, xhci_dev_t *d){
	if(!d){return;}
	if(d->slot_id){
		xhci_command(c, 0, 0, XHCI_TRB_TYPE(XHCI_CMD_DISABLE_SLOT) | XHCI_TRB_SLOT(d->slot_id), NULL);
		c->dcbaa[d->slot_id] = 0;
		c->slots[d->slot_id] = NULL;
	}
	for(int i = 0; i < 32; i++){free_xfer_ring(d->ring[i]);}
	if(d->in_ctx){xhci_plat_dma_free(d->in_ctx, c->ctx_size * 33);}
	if(d->out_ctx){xhci_plat_dma_free(d->out_ctx, c->ctx_size * 32);}
	xhci_plat_free(d);
}

/* ================================================================== */
/* LAYER 2: DATA TRANSFER                                              */
/* ================================================================== */

/* ---- non-blocking transfers --------------------------------------- */

void xhci_poll_events(xhci_ctrl_t *c){
	xhci_event_t e;
	while(xhci_event_poll(c, &e)){stash_event(c, &e);}
}

USBStatus_e xhci_submit(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr, uint64_t buf_phys, uint32_t len){
	if(!c || !d || !d->slot_id || len > UINT16_MAX){return USBStatusInvalidArgument;}
	const uint8_t dci = (ep_addr & 0xF) * 2 + ((ep_addr & 0x80) ? 1 : 0);
	if(dci < 2){return USBStatusInvalidArgument;}
	xhci_ring_t *ring = d->ring[dci];
	if(!ring){return USBStatusUnsupported;}
	d->ep_done[dci].valid = false;
	xhci_ring_enqueue(ring, buf_phys, len, XHCI_TRB_TYPE(XHCI_TRB_NORMAL) | XHCI_TRB_IOC);
	xhci_ring_doorbell(c, d->slot_id, dci);
	return USBStatusSuccess;
}

bool xhci_take_completion(xhci_dev_t *d, uint8_t ep_addr, xhci_completion_t *out){
	const uint8_t dci = (ep_addr & 0xF) * 2 + ((ep_addr & 0x80) ? 1 : 0);
	if(!d || dci >= 32 || !d->ep_done[dci].valid){return false;}
	if(out){*out = d->ep_done[dci];}
	d->ep_done[dci].valid = false;
	return true;
}

USBStatus_e xhci_recover_endpoint(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr){
	return recover_endpoint(c, d, (ep_addr & 0xF) * 2 + ((ep_addr & 0x80) ? 1 : 0));
}

USBStatus_e xhci_control_transfer(xhci_ctrl_t *c, xhci_dev_t *d, const usb_setup_packet_t *setup, void *data){
	if(!c || !d || !setup || !d->slot_id || !d->ring[1]){return USBStatusInvalidArgument;}
	uint16_t len = setup->wLength;
	bool in = setup->bmRequestType & 0x80;
	xhci_ring_t *ring = d->ring[1];
	void *bounce = NULL; uint64_t bphys = 0;

	if(len){
		if(!data){return USBStatusInvalidArgument;}
		/* Bounce buffer: guarantees physical contiguity and no 64 KiB crossing. */
		bounce = dma_alloc(c, len, len <= 4096 ? 4096 : 65536, &bphys);
		if(!bounce){return USBStatusNoMemory;}
		if(!in){memcpy(bounce, data, len);}
	}

	/* Setup stage: the 8-byte request rides inside the TRB (IDT). */
	uint64_t sp; memcpy(&sp, setup, sizeof(sp));
	uint32_t trt = len ? (in ? 3 : 2) : 0;
	xhci_ring_enqueue(ring, sp, 8, XHCI_TRB_TYPE(XHCI_TRB_SETUP) | XHCI_TRB_IDT | XHCI_TRB_TRT(trt));
	/* Data stage */
	if(len){xhci_ring_enqueue(ring, bphys, len, XHCI_TRB_TYPE(XHCI_TRB_DATA) | (in ? XHCI_TRB_DIR_IN : 0));}
	/* Status stage: opposite direction of data; IN when there is no data. */
	uint64_t status_trb = xhci_ring_enqueue(ring, 0, 0,
		XHCI_TRB_TYPE(XHCI_TRB_STATUS) | XHCI_TRB_IOC | ((len && in) ? 0 : XHCI_TRB_DIR_IN));

	xhci_ring_doorbell(c, d->slot_id, 1);
	wait_t w = {.type = XHCI_EVT_TRANSFER, .slot = d->slot_id, .ep = 1, .trb = status_trb};
	xhci_event_t ev;
	USBStatus_e st = wait_event(c, &w, &ev, XFER_TIMEOUT_MS);
	if(st == USBStatusSuccess){
		st = cc_to_status(ev.code);
		if(st == USBStatusSuccess && in && len){memcpy(data, bounce, len);}
		else if(st == USBStatusStall || st == USBStatusCRCError || st == USBStatusBufferError){recover_endpoint(c, d, 1);}
	}
	if(bounce){xhci_plat_dma_free(bounce, len);}
	return st;
}

USBStatus_e xhci_transfer(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr, void *data, uint32_t len, uint32_t *transferred){
	bool in = ep_addr & 0x80;
	uint8_t dci = (ep_addr & 0xF) * 2 + (in ? 1 : 0);
	if(transferred){*transferred = 0;}
	if(!c || !d || !d->slot_id){return USBStatusInvalidArgument;}
	if(dci < 2 || len > MAX_TD_TRBS * TRB_MAX_LEN || (len && !data)){return USBStatusInvalidArgument;}
	xhci_ring_t *ring = d->ring[dci];
	if(!ring){return USBStatusUnsupported;}
	uint32_t mps = d->ep_mps[dci] ? d->ep_mps[dci] : 64;

	// void *bounce = dma_alloc(c, len ? len : 1, len > 4096 ? 65536 : 4096, &(uint64_t){0});
	// /* (re-do with a real variable: compound-literal address would be discarded) */
	// if(bounce){xhci_plat_dma_free(bounce, len ? len : 1);}
	uint64_t bphys;
	void *bounce = dma_alloc(c, len ? len : 1, len > 4096 ? 65536 : 4096, &bphys);
	if(!bounce){return USBStatusNoMemory;}
	if(!in && len){memcpy(bounce, data, len);}

	/* Split into TRBs that never cross a 64 KiB boundary; chain all but the last. */
	uint64_t trb_addr[MAX_TD_TRBS]; uint32_t trb_len[MAX_TD_TRBS]; uint32_t n = 0;
	uint32_t rem = len; uint64_t cur = bphys;
	do{
		uint32_t chunk = TRB_MAX_LEN - (uint32_t)(cur & (TRB_MAX_LEN - 1));
		if(chunk > rem){chunk = rem;}
		uint32_t after = rem - chunk;
		uint32_t pk = (after + mps - 1) / mps;			/* TD Size: packets still to come */
		if(pk > 31){pk = 31;}
		uint32_t ctl = XHCI_TRB_TYPE(XHCI_TRB_NORMAL) | (after ? XHCI_TRB_CH : XHCI_TRB_IOC);
		trb_addr[n] = xhci_ring_enqueue(ring, cur, chunk | (pk << 17), ctl);
		trb_len[n++] = chunk;
		cur += chunk; rem = after;
	}while(rem);

	xhci_ring_doorbell(c, d->slot_id, dci);
	wait_t w = {.type = XHCI_EVT_TRANSFER, .slot = d->slot_id, .ep = dci};
	xhci_event_t ev;
	USBStatus_e st = wait_event(c, &w, &ev, XFER_TIMEOUT_MS);
	if(st == USBStatusSuccess){
		st = cc_to_status(ev.code);
		/* Residual is relative to the TRB that raised the event. */
		uint32_t done = (ev.residual <= len) ? len - ev.residual : 0, before = 0;
		for(uint32_t k = 0; k < n; k++){
			if(trb_addr[k] == ev.trb_phys){done = before + (ev.residual <= trb_len[k] ? trb_len[k] - ev.residual : 0); break;}
			before += trb_len[k];
		}
		if(st == USBStatusSuccess){
			if(in && done){memcpy(data, bounce, done);}
			if(transferred){*transferred = done;}
		}else{recover_endpoint(c, d, dci);}
	}
	xhci_plat_dma_free(bounce, len ? len : 1);
	return st;
}

static uint8_t calc_interval(uint8_t speed, uint8_t binterval, USBTransferType_e type){
	if(type == USBTransferBulk){return 0;}
	if(speed == XHCI_SPEED_FULL || speed == XHCI_SPEED_LOW){
		/* bInterval is in ms; the xHC wants an exponent of 125 us units. */
		uint32_t uf = (uint32_t)(binterval ? binterval : 1) * 8;
		uint8_t e = 31 - __builtin_clz(uf);
		return e < 3 ? 3 : (e > 10 ? 10 : e);
	}
	uint8_t e = binterval ? binterval - 1 : 0;			/* HS/SS: already 2^(n-1) */
	return e > 15 ? 15 : e;
}

USBStatus_e xhci_configure_endpoint(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr,
									USBTransferType_e type, uint16_t max_packet,
									uint8_t binterval, uint8_t max_burst){
	bool in = ep_addr & 0x80;
	uint8_t dci = (ep_addr & 0xF) * 2 + (in ? 1 : 0);
	if(dci < 2){return USBStatusInvalidArgument;}
	uint32_t eptype;
	switch(type){
		case USBTransferBulk:		eptype = in ? XHCI_EP_BULK_IN : XHCI_EP_BULK_OUT; break;
		case USBTransferInterrupt:	eptype = in ? XHCI_EP_INT_IN  : XHCI_EP_INT_OUT;  break;
		default:					return USBStatusUnsupported;	/* isochronous: not implemented */
	}
	if(d->ring[dci]){return USBStatusInvalidArgument;}
	xhci_ring_t *ring = new_xfer_ring(c);
	if(!ring){return USBStatusNoMemory;}

	const uint8_t csz = c->ctx_size;
	memset(d->in_ctx, 0, csz * 33);
	xhci_input_ctrl_ctx_t *icc = xhci_ctx_at(d->in_ctx, csz, 0);
	xhci_slot_ctx_t *sc = xhci_ctx_at(d->in_ctx, csz, 1);
	xhci_ep_ctx_t *ep = xhci_ctx_at(d->in_ctx, csz, 1 + dci);

	/* Slot context is re-sent: start from what the HC has, bump Context Entries. */
	memcpy(sc, xhci_ctx_at(d->out_ctx, csz, 0), sizeof(*sc));
	if(sc->ctx_entries < dci){sc->ctx_entries = dci;}
	icc->add_flags = (1u << 0) | (1u << dci);

	ep->ep_type = eptype;
	ep->cerr = 3;
	ep->max_packet = max_packet;
	ep->max_burst = max_burst;
	ep->interval = calc_interval(d->speed, binterval, type);
	ep->tr_deq = ring->phys | ring->cycle;
	ep->avg_trb_len = (type == USBTransferInterrupt) ? max_packet : 3072;
	if(type == USBTransferInterrupt){
		uint32_t esit = (uint32_t)max_packet * (max_burst + 1u);
		ep->max_esit_lo = esit & UINT16_MAX;
		ep->max_esit_hi = esit >> 16;
	}

	USBStatus_e st = xhci_command(c, d->in_phys, 0, XHCI_TRB_TYPE(XHCI_CMD_CONFIGURE_EP) | XHCI_TRB_SLOT(d->slot_id), NULL);
	if(st != USBStatusSuccess){free_xfer_ring(ring); return st;}
	d->ring[dci] = ring;
	d->ep_mps[dci] = max_packet;
	return USBStatusSuccess;
}

/* ================================================================== */
/* LAYER 3 (part 2): ports + enumeration                               */
/* ================================================================== */

USBStatus_e xhci_port_reset(xhci_ctrl_t *c, uint8_t port, uint8_t *speed){
	if(port >= c->max_ports){return USBStatusInvalidArgument;}
	volatile uint32_t *reg = (uint32_t *)&c->ports[port].portsc.raw;
	uint32_t sc = rd32(reg);

	if(!(sc & XHCI_PORTSC_PP)){							/* power the port if the HC leaves that to us */
		wr32(reg, XHCI_PORTSC_PRESERVE(sc) | XHCI_PORTSC_PP);
		xhci_plat_delay_us(100000);
		sc = rd32(reg);
	}
	if(!(sc & XHCI_PORTSC_CCS)){_DebugPrintf("\nXHCI port %z: no device (PORTSC=0x%0z)", (uint64_t)port, (uint64_t)sc); return USBStatusUnsupported;}		/* nothing attached */

	/* Ack stale change bits, then assert reset. */
	wr32(reg, XHCI_PORTSC_PRESERVE(sc) | XHCI_PORTSC_CHANGE_BITS | XHCI_PORTSC_PR);
	if(!wait_for(reg, XHCI_PORTSC_PRC, XHCI_PORTSC_PRC, 500)){_DebugPrintf("\nXHCI port %z: reset timeout (PORTSC=0x%0z)", (uint64_t)port, (uint64_t)rd32(reg)); return USBStatusTimeout;}
	xhci_plat_delay_us(10000);							/* reset recovery time */
	sc = rd32(reg);
	wr32(reg, XHCI_PORTSC_PRESERVE(sc) | XHCI_PORTSC_PRC | XHCI_PORTSC_CSC);	/* ack */
	sc = rd32(reg);
	if(!(sc & XHCI_PORTSC_PED)){_DebugPrintf("\nXHCI port %z: not enabled after reset (PORTSC=0x%0z)", (uint64_t)port, (uint64_t)sc); return USBStatusControllerError;}
	if(speed){*speed = XHCI_PORTSC_SPEED(sc);}
	_DebugPrintf("\nXHCI port %z: Attached Device");
	return USBStatusSuccess;
}

USBStatus_e xhci_get_descriptor(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t type, uint8_t index, void *buf, uint16_t len){
	usb_setup_packet_t s = {USB_REQTYPE_DEV_IN, GetDescriptorRequest, (uint16_t)((type << 8) | index), 0, len};
	return xhci_control_transfer(c, d, &s, buf);
}

USBStatus_e xhci_get_configuration(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t *cvalue){
	usb_setup_packet_t s = {USB_REQTYPE_DEV_IN, GetConfigurationRequest, 0, 0, 1};
	return xhci_control_transfer(c, d, &s, cvalue);
}
USBStatus_e xhci_set_configuration(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t config){
	usb_setup_packet_t s = {USB_REQTYPE_DEV_OUT, SetConfigurationRequest, config, 0, 0};
	return xhci_control_transfer(c, d, &s, NULL);
}

USBStatus_e xhci_enumerate_port(xhci_ctrl_t *c, uint8_t port, xhci_dev_t **out){
	uint8_t speed;
	USBStatus_e st = xhci_port_reset(c, port, &speed);
	if(st != USBStatusSuccess){return st;}

	xhci_dev_t *d = xhci_plat_alloc(sizeof(*d));
	if(!d){return USBStatusNoMemory;}
	d->port = port; d->speed = speed;

	if((st = enable_slot(c, port, &d->slot_id)) != USBStatusSuccess){d->slot_id = 0; goto fail;}
	c->slots[d->slot_id] = d;
	if((st = address_device(c, d)) != USBStatusSuccess){goto fail;}

	/* LS/FS devices may use an 8..64 byte EP0 packet: read bMaxPacketSize0 first. */
	uint8_t head[8];
	if((st = xhci_get_descriptor(c, d, device_descriptor, 0, head, 8)) != USBStatusSuccess){goto fail;}
	uint16_t mps = (speed >= XHCI_SPEED_SUPER) ? (uint16_t)(1u << head[7]) : head[7];	/* SS: 2^n */
	if(mps && mps != d->ep0_mps && (st = update_ep0_mps(c, d, mps)) != USBStatusSuccess){goto fail;}

	if((st = xhci_get_descriptor(c, d, device_descriptor, 0, &d->desc, sizeof(d->desc))) != USBStatusSuccess){goto fail;}
	if(d->desc.bDeviceClass == 0 && d->desc.bDeviceProtocol == 0 && d->desc.bDeviceSubClass == 0){
		usb_device_configuration_t usbcfg = {0};
		st = xhci_get_descriptor(c, *out, configuration_descriptor, 0, &usbcfg, sizeof(usbcfg));
		void *cfgspace = (void *)mcalloc(usbcfg.wTotalLength, sizeof(uint8_t));
		st = xhci_get_descriptor(c, *out, configuration_descriptor, 0, cfgspace, usbcfg.wTotalLength);
		usb_device_interface_t *usbint = cfgspace + usbcfg.bLength;
		d->desc.bDeviceClass = usbint->bClass;	d->desc.bDeviceSubClass = usbint->bSubClass;	d->desc.bDeviceProtocol = usbint->bProtocol;
		mfree(cfgspace);
	}
	*out = d;
	return USBStatusSuccess;
fail:
	xhci_dev_destroy(c, d);
	return st;
}

uint32_t xhci_scan_ports(xhci_ctrl_t *c){
	uint32_t found = 0;
	for(uint8_t p = 0; p < c->max_ports; p++){
		if(!(rd32(&c->ports[p].portsc.raw) & XHCI_PORTSC_CCS)){continue;}
		bool known = false;
		for(int s = 1; s <= c->max_slots; s++){if(c->slots[s] && c->slots[s]->port == p){known = true; break;}}
		xhci_dev_t *d;
		_DebugPrintf(".");
		if(!known && xhci_enumerate_port(c, p, &d) == USBStatusSuccess){found++;}
	}
	return found;
}