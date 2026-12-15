#pragma once
/*
 * xhci_driver.h - public API.
 *
 *   Layer 0  MMIO / controller bring-up       xhci_init, xhci_shutdown
 *   Layer 1  PACKET transfer  (TRB level)     rings, commands, events
 *   Layer 2  DATA transfer    (USB level)     control / bulk / interrupt
 *   Layer 3  Device management                ports, slots, enumeration
 */
#include "xhci_hw.h"
#include "xhci_platform.h"

#define USB_DT_DEVICE		1
#define USB_DT_CONFIG		2
#define USB_REQTYPE_DEV_IN	0x80
#define USB_REQTYPE_DEV_OUT	0x00

enumdef(uint8_t,USBPacketID_e){
	//*	Token PIDs
	//	Host-Function Packet.
	PIDTokenOUT = 0b0001, 
	//	Function-Host Packet.
	PIDTokenIN = 0b1001, 
	//	Start-of-Frame Packet, Informs of the Frame Number.
	PIDTokenSOF = 0b0101, 
	//	Function-Host Setup Transaction, sent via a Control Pipe.
	PIDTokenSETUP = 0b1101, 

	//*	Data PIDs
	//	Even Data Packet.
	PIDDataDATA0 = 0b0011, 
	//	Odd Data Packet.
	PIDDataDATA1 = 0b1011, 
	//	High-speed, High-Bandwidth, Isochronuous Data Packet.
	PIDDataDATA2 = 0b0111, 
	//	High-speed, High-Bandwidth, Isochronuous or SPLIT Transaction Data Packet.
	PIDDataMDATA = 0b1111, 

	//*	Handshake PIDs
	//	Acknowledge the Reciept of a Data Packet.
	PIDHandshakeACK = 0b0010, 
	//	Indicate Data not Ready to be Transferred.
	PIDHandshakeNAK = 0b1010, 
	//	Indicate a Halted Endpoint, or an Unsupported Control Pipe Request.
	PIDHandshakeSTALL = 0b1110, 
	//	Indicate the Reciever has not yet responded, 
	//		The Host may need to start sending PING Packets.
	PIDHandshakeNYET = 0b0110, 

	//*	Special PIDs
	//	Precursor to a SPLIT Transaction
	PIDSpecialPRE = 0b1100, 
	//	Error Response Packet for a SPLIT Transaction
	PIDSpecialERR = 0b1100, 
	//	This Packet supports SPLIT Transactions
	PIDSpecialSPLIT = 0b1000, 
	//	High-speed control, bulk transfer Flow control.
	PIDSpecialPING = 0b0100
};

enumdef(uint8_t, USBSetupPacketDataRecipient_e){
	USBSetupPacketDeviceRecipient = 0b00000, 
	USBSetupPacketInterfaceRecipient = 0b00001, 
	USBSetupPacketEndpointRecipient = 0b00010, 
	USBSetupPacketOtherRecipient = 0b00011
};
enumdef(uint8_t, USBSetupPacketDataRequestType_e){
	USBSetupPacketStandardRequest = 0b00, 
	USBSetupPacketClassRequest = 0b01, 
	USBSetupPacketVendorRequest = 0b10
};

enumdef(uint8_t, USBSetupPacketRequest_e){
	//*	SETUP Requests
	GetStatusRequest = 0x00, 
	ClearFeatureRequest = 0x01, 
	SetFeatureRequest = 0x03, 
	//	Sets the AddressNumber for a Device.
	//!	No DATA Stage
	//*	Default-State Device:
	//*		Non-0 Value:	Transition to Address State.
	//*			A Value of 0 has no effect
	//*	Address-State Device:
	//*		Non-0 Value:	The Device responds to the New Address
	//*			A Value of 0 transisitons the Device to a Default State.
	//*	Configured-State Device:
	//*		Any-Value:		UNDEFINED Behaviour
	SetAddressRequest = 0x05, 
	GetDescriptorRequest = 0x06, 
	SetDescriptorRequest = 0x07, 
	GetConfigurationRequest = 0x08, 
	SetConfigurationRequest = 0x09, 
	GetInterfaceRequest = 0x0A, 
	SetInterfaceRequest = 0x0B, 
	SyncFrameRequest = 0x0C
};

enumdef(uint8_t, USBTransferType_e){
	USBTransferControl = 0,
	USBTransferIsochronous = 1,
	USBTransferBulk = 2,
	USBTransferInterrupt = 3
};

enumdef(uint8_t, USBDeviceSpeed_e){
	USBDeviceLowSpeed = 0,
	USBDeviceFullSpeed = 1,
	USBDeviceHighSpeed = 2
};

enumdef(uint8_t, USBDirection_e){
	USBDirectionOut = 0,
	USBDirectionIn = 1
};

enumdef(uint32_t, USBStatus_e){
	USBStatusSuccess = 0,
	USBStatusInvalidArgument,
	USBStatusUnsupported,
	USBStatusNoMemory,
	USBStatusTimeout,
	USBStatusStall,
	USBStatusNAK,
	USBStatusCRCError,
	USBStatusBufferError,
	USBStatusControllerError
};

enumdef(uint32_t, USBControllerType_e){
	USBControllerUHCI = 0,
	USBControllerOHCI,
	USBControllerEHCI
};


/* ------------------------------------------------------------------ */
/* USB wire structures                                                 */
/* ------------------------------------------------------------------ */

typedef struct __packed {
	uint8_t  bmRequestType;		/* bit7 = 1: device->host */
	uint8_t  bRequest;
	uint16_t wValue;
	uint16_t wIndex;
	uint16_t wLength;
} usb_setup_packet_t;

//	DEVICE 1 
//	CONFIGURATION 2 
//	STRING 3 
//	INTERFACE 4 
//	ENDPOINT 5 
//	Reserved 6 
//	Reserved  7 
//	INTERFACE_POWER 8 
//	OTG 9 
//	DEBUG 10 
//	INTERFACE_ASSOCIATION 11 
//	BOS 15 
//	DEVICE CAPABILITY 16 
//	SUPERSPEED_USB_ENDPOINT_COMPANION  48 
//	SUPERSPEEDPLUS_ISOCHRONOUS_ENDPOINT_COMPANION 49
enumdef(uint8_t, usb_descriptor_e){
	device_descriptor = 0x01, configuration_descriptor = 0x02, string_descriptor = 0x03, 
	interface_descriptor = 0x04, endpoint_descriptor = 0x05, interface_power_descriptor = 0x08, 
	otg_descriptor = 0x09, debug_descriptor = 0x0A, interface_association_descriptor = 0x0b, 
	device_capability_descriptor = 0x0c, 
	superspeed_endpoint_companion_descriptor = 0x30, superspeed_iso_endpoint_companion_descriptor = 0x31
};

typedef struct __packed {
	uint8_t  bLength, bDescriptorType;
	uint16_t bcdUSB;
	uint8_t  bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
	uint16_t idVendor, idProduct, bcdDevice;
	uint8_t  iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
} usb_device_descriptor_t;

typedef struct __packed {
	uint8_t  bLength;
	uint8_t  bType;
	uint16_t wTotalLength;
	uint8_t  bNumInterfaces;
	uint8_t  iConfiguration;
	uint8_t  bmAttributes;
	uint8_t  bMaxPower;
} usb_device_configuration_t;

typedef struct __packed {
	uint8_t  bLength;
	uint8_t  bType;
	uint8_t  bNInterfaces;
	uint8_t  bAlternateSetting;
	uint8_t  bClass, bSubClass, bProtocol;
	uint8_t  iInterfaceString;
} usb_device_interface_t;

typedef struct __packed {
	uint8_t  bSizeMin2;
	uint8_t  bType;
	char16_t string[];
} usb_device_string_t;


/* ------------------------------------------------------------------ */
/* Layer 1 types                                                       */
/* ------------------------------------------------------------------ */

/* Used for producer rings (idx = enqueue, cycle = PCS) and for the
 * consumer event ring (idx = dequeue, cycle = CCS). */
typedef struct {
	volatile xhci_trb_t *trbs;
	uint64_t phys;
	uint32_t size;		/* TRBs, including the Link TRB on producer rings */
	uint32_t idx;
	uint8_t  cycle;
} xhci_ring_t;

typedef struct {
	uint8_t  type;		/* XHCI_EVT_* */
	uint8_t  code;		/* XHCI_CC_*  */
	uint8_t  slot;
	uint8_t  ep;		/* DCI */
	uint8_t  port;		/* port status change events, 1-based */
	uint32_t residual;	/* transfer events: bytes NOT transferred */
	uint64_t trb_phys;	/* TRB that generated the event */
} xhci_event_t;

/* ------------------------------------------------------------------ */
/* Device / controller state                                           */
/* ------------------------------------------------------------------ */
/* Latest transfer completion seen for an endpoint (filled by event polling). */
typedef struct {
	bool     valid;
	uint8_t  code;			/* XHCI_CC_* */
	uint32_t residual;		/* bytes NOT transferred */
	uint64_t trb_phys;
} xhci_completion_t;

typedef struct xhci_dev {
	uint8_t  slot_id;
	uint8_t  port;			/* 0-based root-hub port */
	uint8_t  speed;			/* XHCI_SPEED_* */
	uint16_t ep0_mps;
	void    *in_ctx;  uint64_t in_phys;
	void    *out_ctx; uint64_t out_phys;
	xhci_ring_t *ring[32];	/* indexed by DCI; [1] = EP0 */
	uint16_t ep_mps[32];
	usb_device_descriptor_t desc;
	xhci_completion_t ep_done[32];	/* indexed by DCI */
} xhci_dev_t;

typedef struct xhci_ctrl {
	volatile xhci_cap_regs_t  *cap;
	volatile xhci_op_regs_t   *op;
	volatile xhci_port_regs_t *ports;
	volatile xhci_runtime_t   *rt;
	volatile uint32_t         *db;

	uint8_t  max_slots, max_ports, ctx_size;
	/* Last init step entered, for diagnosing failures:
	 * 1 halt, 2 reset, 3 wait-CNR, 4 alloc, 5 run, 6 no-op, 0xFE = misaligned DMA block */
	uint8_t  init_stage;
	bool     ac64;
	uint32_t page_size;

	uint64_t *dcbaa;	uint64_t dcbaa_phys;
	uint64_t *sp_array;	uint64_t sp_phys;
	xhci_ring_t cmd_ring;
	xhci_ring_t evt_ring;
	xhci_erst_entry_t *erst; uint64_t erst_phys;

	uint8_t  port_major[256];		/* 2 = USB2, 3 = USB3 */
	uint8_t  port_slot_type[256];
	bool     port_changed[256];		/* latched from Port Status Change events */
	xhci_dev_t *slots[256];
} xhci_ctrl_t;

/* ------------------------------------------------------------------ */
/* Layer 0 - controller                                                */
/* ------------------------------------------------------------------ */
LibAPI void *getxhci(uint32_t n);
LibAPI USBStatus_e xhci_init(xhci_ctrl_t *c, void *mmio_base);
LibAPI void xhci_shutdown(xhci_ctrl_t *c);

/* ------------------------------------------------------------------ */
/* Layer 1 - PACKET transfer (TRB level, no USB semantics)             */
/* ------------------------------------------------------------------ */
LibAPI uint64_t xhci_ring_enqueue(xhci_ring_t *r, uint64_t param, uint32_t status, uint32_t control);
LibAPI void xhci_ring_doorbell(xhci_ctrl_t *c, uint8_t slot, uint8_t target);
LibAPI bool xhci_event_poll(xhci_ctrl_t *c, xhci_event_t *ev);
/* Submit one command TRB, ring doorbell 0, wait for its completion. */
LibAPI USBStatus_e xhci_command(xhci_ctrl_t *c, uint64_t param, uint32_t status, uint32_t control, xhci_event_t *ev);

/* ------------------------------------------------------------------ */
/* Layer 2 - DATA transfer (USB semantics, virtual-address buffers)    */
/* ------------------------------------------------------------------ */
/* Direction comes from setup->bmRequestType, length from setup->wLength. */
LibAPI USBStatus_e xhci_control_transfer(xhci_ctrl_t *c, xhci_dev_t *d, const usb_setup_packet_t *setup, void *data);
/* Bulk / interrupt. ep_addr is the USB endpoint address (bit7 = IN).
 * Max 4 MiB per call. `transferred` may be NULL. */
LibAPI USBStatus_e xhci_transfer(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr, void *data, uint32_t len, uint32_t *transferred);
/* Non-blocking transfers: submit one TD, then poll for its completion.
 * One TD in flight per endpoint; the buffer must be DMA memory that does not cross a 64 KiB boundary. */
LibAPI USBStatus_e xhci_submit(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr, uint64_t buf_phys, uint32_t len);
LibAPI void xhci_poll_events(xhci_ctrl_t *c);												/* drain the event ring into per-endpoint completions */
LibAPI bool xhci_take_completion(xhci_dev_t *d, uint8_t ep_addr, xhci_completion_t *out);	/* true once per completed TD */
LibAPI USBStatus_e xhci_recover_endpoint(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr);	/* Reset Endpoint + Set TR Dequeue */
LibAPI USBStatus_e xhci_configure_endpoint(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t ep_addr, USBTransferType_e type, uint16_t max_packet, uint8_t binterval, uint8_t max_burst);

/* ------------------------------------------------------------------ */
/* Layer 3 - device management                                         */
/* ------------------------------------------------------------------ */
LibAPI char *xhci_get_driver(char *folder, uint8_t class, uint8_t subclass, uint8_t protocol, uint8_t n, xhci_ctrl_t *io);
LibAPI USBStatus_e xhci_port_reset(xhci_ctrl_t *c, uint8_t port, uint8_t *speed);
LibAPI USBStatus_e xhci_enumerate_port(xhci_ctrl_t *c, uint8_t port, xhci_dev_t **out);
LibAPI uint32_t xhci_scan_ports(xhci_ctrl_t *c);		/* enumerate every un-addressed connected port */
LibAPI USBStatus_e xhci_get_descriptor(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t type, uint8_t index, void *buf, uint16_t len);
LibAPI USBStatus_e xhci_get_configuration(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t *cvalue);
LibAPI USBStatus_e xhci_set_configuration(xhci_ctrl_t *c, xhci_dev_t *d, uint8_t config);
LibAPI void xhci_dev_destroy(xhci_ctrl_t *c, xhci_dev_t *d);