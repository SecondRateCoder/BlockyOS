#include "EHCI.h"

static __linkersection(.bss) uint64_t EHCICache[UINT8_MAX];
void *GetEHCIBase(uint32_t n){
	if(n >= UINT8_MAX){return NULL;}
	if(EHCICache[n]){return (void *)EHCICache[n];}
	const PCIDeviceID_t EHCI = GetPCIstruct(SerialBus_USB_EHCI);
	bool Prefetchable = false, MS = false;
	uint16_t bus = 0, slot = 0, func = 0;
	PCIHeader0x0_t headerStorage = {0};
	void *D = &headerStorage;
	if(PCIePCIGetDevice(&EHCI, n, &bus, &slot, &func, &D)){
		if(!D){_DebugPrintf("\nCould not find Device");	return NULL;}
		void *phys = (void *)PCIReadBAR(&EHCI, &Prefetchable, &MS, n, bus, slot, func, __offsetof(PCIHeader0x0_t, BAR[0]));
		_DebugPrintf("\nBAR:\t0x%0z", phys);
		if(!MS || !phys){return NULL;}
		void *virt = AllocNonMapped(phys, PAGE_SIZE, ReadWritable | SupervisorMode, 0x00);
		EHCICache[n] = (uint64_t)virt;
	}
	// _DebugPrintf("\nEHCI Base Address: 0x%0z", EHCICache[n]);
	EHCICapabilities_t *Cap = (EHCICapabilities_t *)EHCICache[n];
	_DebugPrintf("\nCap:\t{.L = %z, .Ver: 0x%0z, .StrucParam: 0b%2z, .CapParam: 0b%2z}", 
		(uint64_t)Cap->CapabilityRegisterLength, (uint64_t)Cap->InterfaceVersionNumber, 
		(uint64_t)Cap->StructuralParameters, (uint64_t)Cap->CapabilityParameters);
	for(uint64_t cc = 0; cc < ((Cap->CapabilityRegisterLength - sizeof(EHCICapabilities_t)) / 4); ++cc){
		_DebugPrintf(", [%z]: 0b%2z", cc, (uint64_t)Cap->CompanionPortRouteDescription[cc]);}
	EHCIOperation_t *Op = (EHCIOperation_t *)(EHCICache[n] + Cap->CapabilityRegisterLength);
	_DebugPrintf("\nOp:\t{.Cmd: 0b%2z, .Sts: 0b%2z, .IE: 0b%2z, .FI: 0x%0z, .SS: 0x%0z, FL: 0x%0z, .CF: 0b%2z}", 
		*(uint64_t *)&Op->Command, *(uint64_t *)&Op->Status, *(uint64_t *)&Op->InterruptEnable, 
		Op->FrameIndex, Op->_4GbSegmentSelector, Op->FrameListBaseAddress, Op->ConfiguredFlags);
	for(uint64_t cc = 1; cc < ((Cap->CapabilityRegisterLength - sizeof(EHCICapabilities_t)) / 4); ++cc){
		_DebugPrintf("\n\t[%z]:\t{.Cnc: %z, .CnChg: %z, .En: %z, .EnChg: %z, .OC: %z, .OCChg: %z, .FPR: %z, .Spnd: %z, "
			"\n\t\t.Rst: %z, .LineSts: %0z, .Pwr: %z, .CmpCtrl: %z, .IndCtrl: %z, .TstCtrl: %z, WakeCnct: %z, WakeDisCnct: %z, WakeOC: %z}", 
			cc, (uint64_t)Op->Ports[cc].Connected, (uint64_t)Op->Ports[cc].ConnectChange, (uint64_t)Op->Ports[cc].PortEnabled, 
			(uint64_t)Op->Ports[cc].PortEnabledChange, (uint64_t)Op->Ports[cc].Overcurrent, (uint64_t)Op->Ports[cc].OvercurrentChange, 
			(uint64_t)Op->Ports[cc].ForcePortResume, (uint64_t)Op->Ports[cc].Suspend, (uint64_t)Op->Ports[cc].PortReset, (uint64_t)Op->Ports[cc].LineStatus, 
			(uint64_t)Op->Ports[cc].PortPower, (uint64_t)Op->Ports[cc].CompanionPortControl, (uint64_t)Op->Ports[cc].PortIndicatorControl, 
			(uint64_t)Op->Ports[cc].PortTestControl, (uint64_t)Op->Ports[cc].WakeOnConnectEnable, (uint64_t)Op->Ports[cc].WakeOnDisconnectEnable, (uint64_t)Op->Ports[cc].WakeOnOvercurrentEnable);
	}
	return (void *)EHCICache[n];
}

#define EHCI_USBCMD 0x00
#define EHCI_USBSTS 0x04
#define EHCI_USBINTR 0x08
#define EHCI_CTRLDSSEGMENT 0x10
#define EHCI_PERIODICLISTBASE 0x14
#define EHCI_ASYNCLISTADDR 0x18
#define EHCI_CONFIGFLAG 0x40
#define EHCI_USBCMD_RUN 1U
#define EHCI_USBCMD_RESET (1U << 1)
#define EHCI_USBCMD_ASYNC_ENABLE (1U << 5)
#define EHCI_USBSTS_HALTED (1U << 12)
#define EHCI_LINK_TERMINATE 1U
#define EHCI_LINK_QH 2U
#define EHCI_QTD_ACTIVE (1U << 7)
#define EHCI_QTD_HALTED (1U << 6)
#define EHCI_QTD_BUFFER_ERROR (1U << 5)
#define EHCI_QTD_BABBLE (1U << 4)
#define EHCI_QTD_TRANSACTION_ERROR (1U << 3)
#define EHCI_QTD_CERR_3 (3U << 10)
#define EHCI_QTD_PID_IN (1U << 8)
#define EHCI_QTD_IOC (1U << 15)

typedef struct __packed __align(32){
	volatile uint32_t horizontal;
	volatile uint32_t endpointCharacteristics;
	volatile uint32_t endpointCapabilities;
	volatile uint32_t currentTD;
	volatile uint32_t nextTD;
	volatile uint32_t alternateTD;
	volatile uint32_t token;
	volatile uint32_t buffer[5];
}EHCIQueueHeadHW;

typedef struct __packed __align(32){
	volatile uint32_t nextTD;
	volatile uint32_t alternateTD;
	volatile uint32_t token;
	volatile uint32_t buffer[5];
}EHCITransferDescriptorHW;

typedef struct{
	volatile uint32_t *operational;
	EHCIQueueHeadHW *asyncHead;
	uint64_t asyncHeadPhysical;
}EHCIDevice;

typedef struct{
	EHCIQueueHeadHW *queue;
	uint64_t queuePhysical;
	EHCITransferDescriptorHW *td;
	uint64_t tdPhysical;
	void *buffer;
	uint64_t bufferPhysical;
	uint32_t bufferCapacity;
}EHCIPipe;

static CommonMutex_t EHCIMutex = MutexEnableFlag;

static USBStatus_e EHCIPipeSetup(USBHostController *controller, USBPipe *pipe){
	EHCIDevice *device = controller->controllerData;
	if(pipe->endpoint.speed != USBDeviceHighSpeed ||
		pipe->endpoint.maxPacketSize > 0x7FF){return USBStatusUnsupported;}
	EHCIPipe *state = (EHCIPipe *)mcalloc(1, sizeof(EHCIPipe));
	if(!state){return USBStatusNoMemory;}
	state->queue = USBAllocateDMA(sizeof(EHCIQueueHeadHW), &state->queuePhysical);
	state->td = USBAllocateDMA(sizeof(EHCITransferDescriptorHW), &state->tdPhysical);
	state->bufferCapacity = pipe->endpoint.maxPacketSize;
	state->buffer = USBAllocateDMA(state->bufferCapacity, &state->bufferPhysical);
	if(!state->queue || !state->td || !state->buffer){
		USBFreeDMA(state->queue); USBFreeDMA(state->td); USBFreeDMA(state->buffer); mfree(state);
		return USBStatusNoMemory;
	}
	state->queue->horizontal = device->asyncHead->horizontal;
	state->queue->endpointCharacteristics = (pipe->endpoint.deviceAddress & 0x7F) |
		((uint32_t)(pipe->endpoint.endpointAddress & 0x0F) << 8) | (2U << 12) |
		(1U << 14) | ((uint32_t)pipe->endpoint.maxPacketSize << 16) | (4U << 28);
	state->queue->endpointCapabilities = 0;
	state->queue->nextTD = EHCI_LINK_TERMINATE;
	state->queue->alternateTD = EHCI_LINK_TERMINATE;
	MutexPoll(EHCIMutex);
	state->queue->horizontal = device->asyncHead->horizontal;
	device->asyncHead->horizontal = (uint32_t)state->queuePhysical | EHCI_LINK_QH;
	UnlockMutex(EHCIMutex);
	pipe->controllerData = state;
	return USBStatusSuccess;
}

static void EHCIPipeDestroy(USBHostController *controller, USBPipe *pipe){
	EHCIDevice *device = controller->controllerData;
	EHCIPipe *state = pipe->controllerData;
	if(!state){return;}
	MutexPoll(EHCIMutex);
	EHCIQueueHeadHW *cursor = device->asyncHead;
	while((cursor->horizontal & EHCI_LINK_TERMINATE) == 0){
		EHCIQueueHeadHW *next = (EHCIQueueHeadHW *)MapVirtual((void *)(uint64_t)(cursor->horizontal & ~0x1FU));
		if(!next || next == InvalidPointer){break;}
		if(next == state->queue){cursor->horizontal = state->queue->horizontal; break;}
		cursor = next;
	}
	UnlockMutex(EHCIMutex);
	USBFreeDMA(state->queue); USBFreeDMA(state->td); USBFreeDMA(state->buffer); mfree(state);
	pipe->controllerData = NULL;
}

static USBStatus_e EHCISubmitPacket(USBHostController *controller, USBPipe *pipe, USBPacket *packet){
	EHCIPipe *state = pipe->controllerData;
	if(!state || !packet || !packet->hasSetup || (packet->length > state->bufferCapacity) || packet->length > 0x7FFF){return USBStatusUnsupported;}
	if(packet->length && !(pipe->endpoint.endpointAddress & 0x80)){memcpy(state->buffer, packet->buffer, packet->length);}
	MutexPoll(EHCIMutex);
	state->td->nextTD = EHCI_LINK_TERMINATE;
	state->td->alternateTD = EHCI_LINK_TERMINATE;
	state->td->token = EHCI_QTD_ACTIVE | EHCI_QTD_CERR_3 | EHCI_QTD_IOC |
		((pipe->endpoint.endpointAddress & 0x80) ? EHCI_QTD_PID_IN : 0) |
		(packet->length << 16) | ((uint32_t)(pipe->dataToggle & 1) << 31);
	state->td->buffer[0] = (uint32_t)state->bufferPhysical;
	for(uint32_t i = 1; i < 5; ++i){state->td->buffer[i] = 0;}
	state->queue->currentTD = 0;
	state->queue->alternateTD = EHCI_LINK_TERMINATE;
	state->queue->token = 0;
	state->queue->nextTD = (uint32_t)state->tdPhysical;
	uint32_t spins = packet->timeoutMs? packet->timeoutMs * 100000U: 1000000U;
	_DebugPrintf("\tSPIN");
	while((state->td->token & EHCI_QTD_ACTIVE) && spins--){Sleep(MS, 1);}
	if(!spins){_DebugPrintf("\tSPINOUT");}
	state->queue->nextTD = EHCI_LINK_TERMINATE;
	uint32_t token = state->td->token;
	UnlockMutex(EHCIMutex);
	if(token & EHCI_QTD_ACTIVE){return USBStatusTimeout;}
	if(token & EHCI_QTD_HALTED){return USBStatusStall;}
	if(token & EHCI_QTD_BABBLE){return USBStatusBufferError;}
	if(token & (EHCI_QTD_BUFFER_ERROR | EHCI_QTD_TRANSACTION_ERROR)){return USBStatusCRCError;}
	packet->actualLength = packet->length - ((token >> 16) & 0x7FFF);
	if((pipe->endpoint.endpointAddress & 0x80) && packet->actualLength){memcpy(packet->buffer, state->buffer, packet->actualLength);}
	return USBStatusSuccess;
}

USBStatus_e USBInitializeEHCI(uint32_t index, USBHostController *controller){
	if(!controller){return USBStatusInvalidArgument;}
	void *capabilities = GetEHCIBase(index);
	if(!capabilities){return USBStatusUnsupported;}
	uint8_t capLength = *(volatile uint8_t *)capabilities;
	if(capLength < sizeof(EHCICapabilities_t)){return USBStatusControllerError;}
	EHCIDevice *device = (EHCIDevice *)mcalloc(1, sizeof(EHCIDevice));
	if(!device){return USBStatusNoMemory;}
	device->operational = (volatile uint32_t *)((uint8_t *)capabilities + capLength);
	device->asyncHead = USBAllocateDMA(sizeof(EHCIQueueHeadHW), &device->asyncHeadPhysical);
	if(!device->asyncHead){mfree(device); return USBStatusNoMemory;}
	device->asyncHead->horizontal = (uint32_t)device->asyncHeadPhysical | EHCI_LINK_QH;
	device->asyncHead->endpointCharacteristics = (1U << 15) | (64U << 16);
	device->asyncHead->endpointCapabilities = 0;
	device->asyncHead->nextTD = EHCI_LINK_TERMINATE;
	volatile uint32_t *op = device->operational;
	op[EHCI_USBCMD / 4] &= ~EHCI_USBCMD_RUN;
	uint32_t spins = 1000000;	_DebugPrintf("\n");
	for(; spins; --spins){
		if(op[EHCI_USBSTS / 4] & EHCI_USBSTS_HALTED){break;}
		_DebugPrintf("\nSts: 0b%2z", (uint64_t)op[EHCI_USBSTS / 4]);	Sleep(MS, 1);
	}
	if(!spins){USBFreeDMA(device->asyncHead); mfree(device); return USBStatusControllerError;}
	op[EHCI_USBCMD / 4] |= EHCI_USBCMD_RESET;
	spins = 1000000;	_DebugPrintf("\n");
	for(; spins; --spins){
		if(!(op[EHCI_USBCMD / 4] & EHCI_USBCMD_RESET)){break;}
		_DebugPrintf("\nSts: 0b%2z");	Sleep(MS, 1);
	}
	if(!spins){USBFreeDMA(device->asyncHead); mfree(device); return USBStatusControllerError;}
	op[EHCI_CTRLDSSEGMENT / 4] = 0;
	op[EHCI_ASYNCLISTADDR / 4] = (uint32_t)device->asyncHeadPhysical;
	op[EHCI_USBINTR / 4] = 0;
	op[EHCI_CONFIGFLAG / 4] = 1;
	op[EHCI_USBCMD / 4] = EHCI_USBCMD_RUN | EHCI_USBCMD_ASYNC_ENABLE;
	*controller = (USBHostController){
		.ops = {.SetupPipe = EHCIPipeSetup, .SubmitPacket = EHCISubmitPacket, .DestroyPipe = EHCIPipeDestroy},
		.controllerData = device,
		.controllerType = USBControllerEHCI
	};
	return USBStatusSuccess;
}