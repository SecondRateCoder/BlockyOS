#include "hid.h"

USBStatus_e hid_arm(xhci_ctrl_t *c, hid_pipe_t *p){
	return xhci_submit(c, p->dev, p->ep_addr, p->buf_phys, p->report_len);
}

void hid_release(hid_pipe_t *p){
	if(p->buf){xhci_plat_dma_free(p->buf, 64);}
	p->buf = NULL;
}

bool hid_attach(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t protocol, uint32_t max_report_len, hid_pipe_t *out){
	uint8_t hdr[9];
	if(xhci_get_descriptor(c, d, USB_DT_CONFIG, 0, hdr, sizeof(hdr)) != USBStatusSuccess){return false;}
	const uint16_t total = hdr[2] | (hdr[3] << 8);
	if(total < 9 || total > 4096){return false;}
	uint8_t *cfg = xhci_plat_alloc(total);
	if(!cfg){return false;}
	if(xhci_get_descriptor(c, d, USB_DT_CONFIG, 0, cfg, total) != USBStatusSuccess){xhci_plat_free(cfg);	return false;}

	//	Walk the descriptors: interface (type 4), then its endpoints (type 5).
	uint8_t iface = 0, ep_addr = 0, interval = 0, cur_iface = 0, cfg_value = cfg[5];
	uint16_t mps = 0;
	bool in_iface = false, found = false;
	for(uint32_t off = 0; (off + 2) <= total && !found; ){
		const uint8_t len = cfg[off], type = cfg[off + 1];
		if(len < 2 || (off + len) > total){break;}
		if(type == 4 && len >= 9){
			in_iface = (cfg[off + 3] == 0) && (cfg[off + 5] == HID_CLASS) && (cfg[off + 6] == HID_SUBCLASS_BOOT) && (cfg[off + 7] == protocol);
			cur_iface = cfg[off + 2];
		}else if(type == 5 && len >= 7 && in_iface){
			const uint8_t addr = cfg[off + 2], attr = cfg[off + 3];
			if((addr & 0x80) && ((attr & 3) == 3)){			//	interrupt IN
				ep_addr = addr;	mps = (cfg[off + 4] | (cfg[off + 5] << 8)) & 0x7FF;	interval = cfg[off + 6];
				iface = cur_iface;	found = true;
			}
		}
		off += len;
	}
	xhci_plat_free(cfg);
	if(!found || mps < 3){return false;}

	//	Controller side first (as Linux does), then tell the device.
	if(xhci_configure_endpoint(c, d, ep_addr, USBTransferInterrupt, mps, interval, 0) != USBStatusSuccess){return false;}
	if(xhci_set_configuration(c, d, cfg_value) != USBStatusSuccess){return false;}
	usb_setup_packet_t proto = {0x21, 0x0B /* SET_PROTOCOL */, 0 /* boot */, iface, 0};
	usb_setup_packet_t idle = {0x21, 0x0A /* SET_IDLE */, 0 /* report only on change */, iface, 0};
	xhci_control_transfer(c, d, &proto, NULL);				//	both are optional for a boot device
	xhci_control_transfer(c, d, &idle, NULL);

	hid_pipe_t p = {.dev = d, .iface = iface, .ep_addr = ep_addr, .mps = mps, .report_len = (mps < max_report_len)? mps: max_report_len};
	p.buf = xhci_plat_dma_alloc(64, 64, &p.buf_phys);
	if(!p.buf){return false;}
	if(hid_arm(c, &p) != USBStatusSuccess){hid_release(&p);	return false;}
	*out = p;
	_DebugPrintf("\nHID %z: slot %z  interface %z  endpoint 0x%0z  mps %z  interval %z", (uint64_t)protocol, (uint64_t)d->slot_id, (uint64_t)iface, (uint64_t)ep_addr, (uint64_t)mps, (uint64_t)interval);
	return true;
}