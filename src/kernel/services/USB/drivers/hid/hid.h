#pragma once
/*
 * hid.h - shared setup for HID boot-protocol devices (keyboard, mouse) on top of xHCI.
 * hid_attach() finds the matching interface, configures its interrupt-IN endpoint, puts the
 * device in boot protocol and arms the first transfer. The class drivers then only
 * xhci_take_completion() + hid_arm() in a loop.
 */
#include "src/kernel/services/USB/xhci/xhci_driver.h"

#define HID_CLASS			3
#define HID_SUBCLASS_BOOT	1
#define HID_PROTOCOL_KBD	1
#define HID_PROTOCOL_MOUSE	2

typedef struct {
	xhci_dev_t *dev;
	uint8_t   iface, ep_addr;
	uint16_t  mps;
	uint32_t  report_len;			/* bytes requested per transfer */
	uint8_t  *buf;	uint64_t buf_phys;	/* DMA buffer the controller writes reports into */
} hid_pipe_t;

/* `protocol` = HID_PROTOCOL_KBD / HID_PROTOCOL_MOUSE. Each transfer asks for min(mps, max_report_len) bytes. */
bool        hid_attach(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t protocol, uint32_t max_report_len, hid_pipe_t *out);
USBStatus_e hid_arm(xhci_ctrl_t *c, hid_pipe_t *p);		/* queue the next report transfer */
void        hid_release(hid_pipe_t *p);					/* free the DMA buffer */