#pragma once
/*
 * xhci_hw.h - memory layouts the xHC defines that xhci.h does not cover:
 * register block structs, TRBs, device/endpoint contexts and their constants.
 * Field-level register bitfields stay in xhci.h.
 */
#include "xhci.h"

#define xhci_mb() __sync_synchronize()

/* ------------------------------------------------------------------ */
/* Register blocks                                                     */
/* ------------------------------------------------------------------ */

/* Capability registers, at BAR0 + 0x00 */
typedef struct __packed {
	uint8_t  caplength;			/* offset to operational regs */
	uint8_t  rsvd;
	uint16_t hciversion;
	xhci_hcsparams1_t hcsparams1;	/* 0x04 */
	xhci_hcsparams2_t hcsparams2;	/* 0x08 */
	xhci_hcsparams3_t hcsparams3;	/* 0x0C */
	xhci_hccparams1_t hccparams1;	/* 0x10 */
	xhci_dboff_t      dboff;		/* 0x14 */
	xhci_rtsoff_t     rtsoff;		/* 0x18 */
	xhci_hccparams2_t hccparams2;	/* 0x1C */
} xhci_cap_regs_t;

/* Operational registers, at BAR0 + caplength */
typedef struct __packed {
	xhci_usbcmd_t   usbcmd;			/* 0x00 */
	xhci_usbsts_t   usbsts;			/* 0x04 */
	xhci_pagesize_t pagesize;		/* 0x08 */
	uint32_t        rsvd0[2];		/* 0x0C */
	xhci_dnctrl_t   dnctrl;			/* 0x14 */
	xhci_crcr_t     crcr;			/* 0x18 (64-bit) */
	uint32_t        rsvd1[4];		/* 0x20 */
	uint64_t        dcbaap;			/* 0x30 */
	xhci_config_t   config;			/* 0x38 */
} xhci_op_regs_t;

/* One per root-hub port, at op + 0x400 + 0x10 * n */
typedef struct __packed {
	xhci_portsc_t portsc;
	uint32_t      portpmsc;
	uint32_t      portli;
	uint32_t      porthlpmc;
} xhci_port_regs_t;

/* Interrupter register set (0x20 bytes) */
typedef struct __packed {
	xhci_iman_t   iman;
	xhci_imod_t   imod;
	xhci_erstsz_t erstsz;
	uint32_t      rsvd;
	uint64_t      erstba;
	uint64_t      erdp;
} xhci_interrupter_t;

/* Runtime registers, at BAR0 + (rtsoff & ~0x1F) */
typedef struct __packed {
	xhci_mfindex_t     mfindex;
	uint32_t           rsvd[7];
	xhci_interrupter_t ir[1024];
} xhci_runtime_t;

/* Raw-bit masks. MMIO is only ever touched as whole dwords; the bitfield
 * unions in xhci.h are used on *local copies* only. */
#define XHCI_USBCMD_RS			(1u << 0)
#define XHCI_USBCMD_HCRST		(1u << 1)
#define XHCI_USBSTS_HCH			(1u << 0)
#define XHCI_USBSTS_HSE			(1u << 2)
#define XHCI_USBSTS_EINT		(1u << 3)
#define XHCI_USBSTS_PCD			(1u << 4)
#define XHCI_USBSTS_SRE			(1u << 10)
#define XHCI_USBSTS_CNR			(1u << 11)
#define XHCI_USBSTS_HCE			(1u << 12)
#define XHCI_USBSTS_RW1C		(XHCI_USBSTS_HSE | XHCI_USBSTS_EINT | XHCI_USBSTS_PCD | XHCI_USBSTS_SRE)

#define XHCI_ERDP_EHB			(1ull << 3)

#define XHCI_PORTSC_CCS			(1u << 0)
#define XHCI_PORTSC_PED			(1u << 1)
#define XHCI_PORTSC_PR			(1u << 4)
#define XHCI_PORTSC_PP			(1u << 9)
#define XHCI_PORTSC_SPEED(sc)	(((sc) >> 10) & 0xFu)
#define XHCI_PORTSC_LWS			(1u << 16)
#define XHCI_PORTSC_CSC			(1u << 17)
#define XHCI_PORTSC_PEC			(1u << 18)
#define XHCI_PORTSC_WRC			(1u << 19)
#define XHCI_PORTSC_OCC			(1u << 20)
#define XHCI_PORTSC_PRC			(1u << 21)
#define XHCI_PORTSC_PLC			(1u << 22)
#define XHCI_PORTSC_CEC			(1u << 23)
#define XHCI_PORTSC_WPR			(1u << 31)
/* Bits that are write-1-to-clear / write-1-to-act. Writing back a value
 * read from PORTSC without masking these would disable the port or
 * silently ack status changes. */
#define XHCI_PORTSC_CHANGE_BITS	(XHCI_PORTSC_CSC | XHCI_PORTSC_PEC | XHCI_PORTSC_WRC | XHCI_PORTSC_OCC | \
								 XHCI_PORTSC_PRC | XHCI_PORTSC_PLC | XHCI_PORTSC_CEC)
#define XHCI_PORTSC_PRESERVE(sc) ((sc) & ~(XHCI_PORTSC_PED | XHCI_PORTSC_CHANGE_BITS | \
								 XHCI_PORTSC_PR | XHCI_PORTSC_LWS | XHCI_PORTSC_WPR))

/* PORTSC.port_speed default Protocol Speed IDs */
enum {
	XHCI_SPEED_FULL  = 1,
	XHCI_SPEED_LOW   = 2,
	XHCI_SPEED_HIGH  = 3,
	XHCI_SPEED_SUPER = 4,
	XHCI_SPEED_SUPER_PLUS = 5
};

/* ------------------------------------------------------------------ */
/* TRBs                                                                */
/* ------------------------------------------------------------------ */

typedef struct __packed {
	uint64_t param;
	uint32_t status;
	uint32_t control;
} xhci_trb_t;

enum {
	/* transfer TRBs */
	XHCI_TRB_NORMAL = 1, XHCI_TRB_SETUP = 2, XHCI_TRB_DATA = 3, XHCI_TRB_STATUS = 4,
	XHCI_TRB_ISOCH = 5, XHCI_TRB_LINK = 6, XHCI_TRB_EVENT_DATA = 7, XHCI_TRB_NOOP = 8,
	/* command TRBs */
	XHCI_CMD_ENABLE_SLOT = 9, XHCI_CMD_DISABLE_SLOT = 10, XHCI_CMD_ADDRESS_DEVICE = 11,
	XHCI_CMD_CONFIGURE_EP = 12, XHCI_CMD_EVALUATE_CTX = 13, XHCI_CMD_RESET_EP = 14,
	XHCI_CMD_STOP_EP = 15, XHCI_CMD_SET_TR_DEQ = 16, XHCI_CMD_RESET_DEVICE = 17,
	XHCI_CMD_NOOP = 23,
	/* event TRBs */
	XHCI_EVT_TRANSFER = 32, XHCI_EVT_CMD_COMPLETION = 33, XHCI_EVT_PORT_STATUS = 34
};

#define XHCI_TRB_C		(1u << 0)	/* cycle bit */
#define XHCI_TRB_TC		(1u << 1)	/* toggle cycle (Link TRB) */
#define XHCI_TRB_ISP	(1u << 2)	/* interrupt on short packet */
#define XHCI_TRB_CH		(1u << 4)	/* chain */
#define XHCI_TRB_IOC	(1u << 5)	/* interrupt on completion */
#define XHCI_TRB_IDT	(1u << 6)	/* immediate data */
#define XHCI_TRB_BSR	(1u << 9)	/* Address Device: block set address */
#define XHCI_TRB_DIR_IN	(1u << 16)	/* data/status stage direction */

#define XHCI_TRB_TYPE(t)		((uint32_t)(t) << 10)
#define XHCI_TRB_SLOT(s)		((uint32_t)(s) << 24)
#define XHCI_TRB_EPID(e)		((uint32_t)(e) << 16)
#define XHCI_TRB_TRT(t)			((uint32_t)(t) << 16)	/* Setup stage transfer type */

/* Completion codes */
enum {
	XHCI_CC_SUCCESS = 1, XHCI_CC_DATA_BUFFER = 2, XHCI_CC_BABBLE = 3,
	XHCI_CC_USB_TRANSACTION = 4, XHCI_CC_TRB_ERROR = 5, XHCI_CC_STALL = 6,
	XHCI_CC_RESOURCE = 7, XHCI_CC_BANDWIDTH = 8, XHCI_CC_NO_SLOTS = 9,
	XHCI_CC_SHORT_PACKET = 13
};

/* Event Ring Segment Table entry */
typedef struct __packed {
	uint64_t base;
	uint32_t size;		/* in TRBs, low 16 bits */
	uint32_t rsvd;
} xhci_erst_entry_t;

/* ------------------------------------------------------------------ */
/* Contexts (each is 32 bytes; stride in memory is 32 or 64 per CSZ)    */
/* ------------------------------------------------------------------ */

typedef struct __packed {
	uint32_t drop_flags;
	uint32_t add_flags;
	uint32_t rsvd[5];
	uint32_t config_value : 8, interface_number : 8, alternate : 8, rsvd1 : 8;
} xhci_input_ctrl_ctx_t;

typedef struct __packed {
	/* dword 0 */
	uint32_t route_string : 20, speed : 4, rsvd0 : 1, mtt : 1, hub : 1, ctx_entries : 5;
	/* dword 1 */
	uint32_t max_exit_latency : 16, root_hub_port : 8, num_ports : 8;
	/* dword 2 */
	uint32_t tt_hub_slot : 8, tt_port : 8, ttt : 2, rsvd1 : 4, intr_target : 10;
	/* dword 3 */
	uint32_t dev_addr : 8, rsvd2 : 19, slot_state : 5;
	uint32_t rsvd3[4];
} xhci_slot_ctx_t;

typedef struct __packed {
	/* dword 0 */
	uint32_t ep_state : 3, rsvd0 : 5, mult : 2, max_pstreams : 5, lsa : 1, interval : 8, max_esit_hi : 8;
	/* dword 1 */
	uint32_t rsvd1 : 1, cerr : 2, ep_type : 3, rsvd2 : 1, hid : 1, max_burst : 8, max_packet : 16;
	/* dword 2-3: TR Dequeue Pointer, bit 0 = Dequeue Cycle State */
	uint64_t tr_deq;
	/* dword 4 */
	uint32_t avg_trb_len : 16, max_esit_lo : 16;
	uint32_t rsvd3[3];
} xhci_ep_ctx_t;

enum {
	XHCI_EP_ISOCH_OUT = 1, XHCI_EP_BULK_OUT = 2, XHCI_EP_INT_OUT = 3, XHCI_EP_CONTROL = 4,
	XHCI_EP_ISOCH_IN = 5, XHCI_EP_BULK_IN = 6, XHCI_EP_INT_IN = 7
};

/* Index (in context-sized units) of a device-context entry inside an
 * input context: [0]=input control, [1]=slot, [1+DCI]=endpoint. */
static inline void *xhci_ctx_at(void *base, uint8_t csz, uint32_t idx){
	return (uint8_t *)base + (size_t)idx * csz;
}