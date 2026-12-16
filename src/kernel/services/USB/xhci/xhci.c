#include "xhci_hw.h"
#include "xhci_driver.h"
#include "kernel/libcrt/hardware/RNG/RNG.h"

static __linkersection(.bss) void *xhcicache[UINT8_MAX];
void *getxhci(uint32_t n){
	uint16_t bus = 0, slot = 0, func = 0;
	if(n > UINT8_MAX){return NULL;}
	if(xhcicache[n]){return xhcicache[n];}
	const PCIDeviceID_t XHCI = GetPCIeStruct(SerialBus_USB_XHCI);
	if(PCIePCIGetDevice(&XHCI, n, &bus, &slot, &func, xhcicache + n)){
		bool Prftch = false, MSpace = false;
		uint64_t phys = PCIReadBAR(&XHCI, &Prftch, &MSpace, n, bus, slot, func, __offsetof(PCIHeader0x0_t, BAR[0]));
		if((xhcicache[n] = MapPTVirtual((void *)phys)) != InvalidPointer){return xhcicache[n];}
		xhcicache[n] = AllocNonMapped((void *)phys, PAGE_SIZE * 16, ReadWritable | GlobalEnable | PageLevelWriteThroughEnable, 0x00);
	}
	return xhcicache[n];
}


#define xhci_readi(idx, prfx)	{\
	sts = xhci_get_descriptor(io, dv, string_descriptor, desc.idx, usbstr, sizeof(*usbstr));	\
	if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);continue;}	\
	sts = xhci_get_descriptor(io, dv, string_descriptor, desc.idx, usbstr, sizeof(*usbstr) + usbstr->bSizeMin2);	\
	if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);continue;}	\
	uint64_t l = usbstr->bSizeMin2 + 1;	char *tmp = (char *)mcalloc(l + 1, sizeof(char));	while(l--){((char *)tmp)[l] = (char)usbstr->string[l];}	\
	_DebugPrintf("\n\t\t\tSTR:\t{.l: %z, .t: %z, .s: %s}", (uint64_t)usbstr->bSizeMin2, (uint64_t)usbstr->bType, tmp);	mfree(tmp);}
static __linkersection(.bss) uint8_t strbuffer[PAGE_SIZE] = {0};
static __linkersection(.bss) void *kbd_cfgspace;
char *xhci_get_driver(char *folder, uint8_t class, uint8_t subclass, uint8_t protocol, uint8_t n, xhci_ctrl_t *io){
	if(!io){_DebugPrintf("\nCtrl NULL");	return NULL;}
	void *xhci = getxhci(0);
	_DebugPrintf("\nXHCI Virtual:\t0x%0z", xhci);

	if(!io->cap){_DebugPrintf("\nXHCI Init Status:\t%z", (uint64_t)xhci_init(io, xhci));}
	const uint32_t hcsparams1 = (uint64_t)*(uint32_t *)&io->cap->hcsparams1, 
					nports = (hcsparams1 >> 24) & UINT8_MAX;
	_DebugPrintf("\nMAX Ports:\t%z", nports);

	usb_device_descriptor_t desc = {0};
	usb_device_configuration_t usbcfg = {0};
	usb_device_string_t *usbstr = (usb_device_string_t *)strbuffer;

	xhci_dev_t *dv = (xhci_dev_t *)mcalloc(1, sizeof(xhci_dev_t));
	for(uint32_t cc = 0; cc < nports; ++cc){
		USBStatus_e sts = xhci_enumerate_port(io, cc, &dv);
		sts = xhci_get_descriptor(io, dv, device_descriptor, 0, &desc, sizeof(desc));
		if(sts == USBStatusSuccess){
			_DebugPrintf("\n\t{.l: %z, .t: 0x%0z, .usbbcd: %0z, .class: %z, .sclass: %z, .prot: %z, .maxpcksize: %z, .vid: %0z, .pid: %0z, .devbcd: %0z, .manI: %z, .prdctI: %z, .serialI: %z, .cfgn: %z}", 
				(uint64_t)desc.bLength, (uint64_t)desc.bDescriptorType, (uint64_t)desc.bcdUSB, (uint64_t)desc.bDeviceClass, (uint64_t)desc.bDeviceSubClass, 
				(uint64_t)desc.bDeviceProtocol, (uint64_t)desc.bMaxPacketSize0, (uint64_t)desc.idVendor, (uint64_t)desc.idProduct, (uint64_t)desc.bcdDevice, 
				(uint64_t)desc.iManufacturer, (uint64_t)desc.iProduct, (uint64_t)desc.iSerialNumber, (uint64_t)desc.bNumConfigurations);
			xhci_readi(iManufacturer, MAN);
			xhci_readi(iProduct, PRDT);
			xhci_readi(iSerialNumber, SERIAL);
			
			if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
			sts = xhci_get_descriptor(io, dv, configuration_descriptor, 0, &usbcfg, sizeof(usbcfg));
			if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
			_DebugPrintf("\n\t\tCFG:\t{.l: %z, .t: %z, .wt: %z, .nInt: %z, .iCfg: %z, .bmAtr: 0b%2z, .mPwr: 0b%2z}", 
				(uint64_t)usbcfg.bLength, (uint64_t)usbcfg.bType, (uint64_t)usbcfg.wTotalLength, (uint64_t)usbcfg.bNumInterfaces, 
				(uint64_t)usbcfg.iConfiguration, (uint64_t)usbcfg.bmAttributes, (uint64_t)usbcfg.bMaxPower);	{
					sts = xhci_get_descriptor(io, dv, string_descriptor, usbcfg.iConfiguration, usbstr, sizeof(*usbstr));
					if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
					sts = xhci_get_descriptor(io, dv, string_descriptor, usbcfg.iConfiguration, usbstr, sizeof(*usbstr) + usbstr->bSizeMin2);
					if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
					uint64_t l = usbstr->bSizeMin2;	void *tmp = (void *)mcalloc(l + 1, sizeof(char));	while(l--){((char *)tmp)[l] = (char)usbstr->string[l];}
					_DebugPrintf("\n\t\t\tSTR:\t{.l: %z, .t: %z, .s: %s}", (uint64_t)usbstr->bSizeMin2, (uint64_t)usbstr->bType, tmp);	mfree(tmp);
				}

			kbd_cfgspace = (void *)mcalloc(usbcfg.wTotalLength, sizeof(uint8_t));
			sts = xhci_get_descriptor(io, dv, configuration_descriptor, 0, kbd_cfgspace, usbcfg.wTotalLength);
			if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
			usb_device_interface_t *usbint = kbd_cfgspace + usbcfg.bLength;
			_DebugPrintf("\n\t\tINT:\t{.l: %z, .t: %z, .nInt: %z, .alt: %z, .class: %z, .sclass: %z, .prtcl: %z, .iInt: %z}", 
				(uint64_t)usbint->bLength, (uint64_t)usbint->bType, (uint64_t)usbint->bNInterfaces, 
				(uint64_t)usbint->bAlternateSetting, (uint64_t)usbint->bClass, (uint64_t)usbint->bSubClass, (uint64_t)usbint->bProtocol, 
				(uint64_t)usbint->iInterfaceString);	{
					sts = xhci_get_descriptor(io, dv, string_descriptor, usbint->iInterfaceString, usbstr, sizeof(*usbstr));
					if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
					sts = xhci_get_descriptor(io, dv, string_descriptor, usbint->iInterfaceString, usbstr, sizeof(*usbstr) + usbstr->bSizeMin2);
					if(sts != USBStatusSuccess){_DebugPrintf("\nSts Err: %z", (uint64_t)sts);	continue;}
					uint64_t l = usbstr->bSizeMin2;	void *tmp = (void *)mcalloc(l + 1, sizeof(char));	while(l--){((char *)tmp)[l] = (char)usbstr->string[l];}
					_DebugPrintf("\n\t\t\tSTR:\t{.l: %z, .t: %z, .s: %s}", (uint64_t)usbstr->bSizeMin2, (uint64_t)usbstr->bType, tmp);	mfree(tmp);
				}
			bool loadable = false;
			bool isInterface = false;
			if(class || subclass || protocol){
				if((isInterface = (usbint->bClass == class && usbint->bSubClass == subclass && usbint->bProtocol == protocol)) || 
				(desc.bDeviceClass == class && desc.bDeviceSubClass == subclass && desc.bDeviceProtocol == protocol)){loadable = true;}
			}else{loadable = true;}
			if(loadable){
				if(n){n--;}else{
					// _DebugPrintf("\n" USBDriverPathFormat, folder, (isInterface? 'i': 'd'), (uint64_t)class, (uint64_t)subclass, (uint64_t)protocol);
					uint64_t s = strlen(folder) + sizeof(USBDriverPathFormat) + 32;		char *tmp = (char *)mcalloc(s, sizeof(char));
					TextCopyF(tmp, &s, USBDriverPathFormat, folder, (isInterface? 'i': 'd'), (uint64_t)class, (uint64_t)subclass, (uint64_t)protocol);
					mfree(dv);
					return tmp;
				}
			}else{_DebugPrintf("\nNot Loadable");}
		}
	}
	mfree(dv);
	return NULL;
}