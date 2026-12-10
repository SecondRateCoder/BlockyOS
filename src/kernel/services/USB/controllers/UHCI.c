#include "UHCI.h"

#define UHCI_FRAME_COUNT 1024
#define UHCI_REG_COMMAND 0x00
#define UHCI_REG_STATUS 0x02
#define UHCI_REG_INTERRUPT 0x04
#define UHCI_REG_FRAME_NUMBER 0x06
#define UHCI_REG_FRAME_LIST 0x08
#define UHCI_REG_SOF 0x0C
#define UHCI_REG_PORT_BASE 0x10
#define UHCI_LINK_TERMINATE 0x01
#define UHCI_LINK_QUEUE_HEAD 0x02
#define UHCI_TD_ACTIVE (1U << 23)
#define UHCI_TD_IOC (1U << 24)
#define UHCI_TD_LOW_SPEED (1U << 26)
#define UHCI_TD_CERR_3 (3U << 27)
#define UHCI_TD_STALLED (1U << 22)
#define UHCI_TD_BABBLE (1U << 20)
#define UHCI_TD_BUFFER_ERROR (1U << 21)
#define UHCI_TD_CRC_TIMEOUT (1U << 18)
#define UHCI_TD_BITSTUFF (1U << 17)

typedef struct __packed{
	volatile uint32_t horizontal;
	volatile uint32_t element;
}UHCIQueueHead;

typedef struct __packed{
	volatile uint32_t link;
	volatile uint32_t status;
	volatile uint32_t token;
	volatile uint32_t buffer;
}UHCITD;

typedef struct{
	uint16_t ioBase;
	uint32_t *frameList;
	uint64_t frameListPhysical;
	UHCIQueueHead *anchor;
	uint64_t anchorPhysical;
	uint32_t frameNumber;
}UHCIDevice;

typedef struct{
	UHCIQueueHead *queue;
	uint64_t queuePhysical;
	UHCITD *td;
	uint64_t tdPhysical;
	void *buffer;
	uint64_t bufferPhysical;
	uint32_t bufferCapacity;
}UHCIPipe;

static CommonMutex_t UHCIMutex = MutexEnableFlag;

static void UHCISetCommand(UHCIDevice *device, uint16_t value){__outw(device->ioBase + UHCI_REG_COMMAND, value);}

static bool UHCIWaitBits(UHCIDevice *device, uint16_t mask, bool set){
	for(uint32_t spin = 0; spin < 1000000; ++spin){
		bool current = (__inw(device->ioBase + UHCI_REG_STATUS) & mask) != 0;
		if(current == set){return true;}
	}
	return false;
}

static USBStatus_e UHCIPipeSetup(USBHostController *controller, USBPipe *pipe){
	UHCIDevice *device = controller->controllerData;
	if(pipe->endpoint.speed == USBDeviceHighSpeed ||
		(pipe->endpoint.transferType != USBTransferBulk && pipe->endpoint.transferType != USBTransferInterrupt) ||
		(pipe->endpoint.transferType == USBTransferInterrupt && pipe->endpoint.interval != 1) ||
		pipe->endpoint.maxPacketSize > 64){
		return USBStatusUnsupported;
	}
	if(pipe->endpoint.speed == USBDeviceLowSpeed && pipe->endpoint.transferType == USBTransferBulk){return USBStatusUnsupported;}
	UHCIPipe *state = (UHCIPipe *)mcalloc(1, sizeof(UHCIPipe));
	if(!state){return USBStatusNoMemory;}
	state->queue = USBAllocateDMA(sizeof(UHCIQueueHead), &state->queuePhysical);
	state->td = USBAllocateDMA(sizeof(UHCITD), &state->tdPhysical);
	state->bufferCapacity = pipe->endpoint.maxPacketSize;
	state->buffer = USBAllocateDMA(state->bufferCapacity, &state->bufferPhysical);
	if(!state->queue || !state->td || !state->buffer){
		USBFreeDMA(state->queue); USBFreeDMA(state->td); USBFreeDMA(state->buffer); mfree(state);
		return USBStatusNoMemory;
	}
	state->queue->horizontal = UHCI_LINK_TERMINATE;
	state->queue->element = UHCI_LINK_TERMINATE;
	pipe->controllerData = state;
	MutexPoll(UHCIMutex);
	UHCIQueueHead *cursor = device->anchor;
	while(!(cursor->horizontal & UHCI_LINK_TERMINATE)){
		cursor = (UHCIQueueHead *)MapVirtual((void *)(uint64_t)(cursor->horizontal & ~0x0FU));
		if(!cursor || cursor == InvalidPointer){UnlockMutex(UHCIMutex); return USBStatusControllerError;}
	}
	state->queue->horizontal = cursor->horizontal;
	cursor->horizontal = (uint32_t)state->queuePhysical | UHCI_LINK_QUEUE_HEAD;
	UnlockMutex(UHCIMutex);
	return USBStatusSuccess;
}

static void UHCIPipeDestroy(USBHostController *controller, USBPipe *pipe){
	UHCIDevice *device = controller->controllerData;
	UHCIPipe *state = pipe->controllerData;
	if(!state){return;}
	MutexPoll(UHCIMutex);
	UHCIQueueHead *cursor = device->anchor;
	while(!(cursor->horizontal & UHCI_LINK_TERMINATE)){
		UHCIQueueHead *next = (UHCIQueueHead *)MapVirtual((void *)(uint64_t)(cursor->horizontal & ~0x0FU));
		if(!next || next == InvalidPointer){break;}
		if(next == state->queue){cursor->horizontal = state->queue->horizontal; break;}
		cursor = next;
	}
	UnlockMutex(UHCIMutex);
	USBFreeDMA(state->queue); USBFreeDMA(state->td); USBFreeDMA(state->buffer); mfree(state);
	pipe->controllerData = NULL;
}

static USBStatus_e UHCISubmitPacket(USBHostController *controller, USBPipe *pipe, USBPacket *packet){
	UHCIDevice *device = controller->controllerData;
	UHCIPipe *state = pipe->controllerData;
	if(!state || !packet || packet->hasSetup || packet->length > state->bufferCapacity){return USBStatusUnsupported;}
	if(packet->length && !(pipe->endpoint.endpointAddress & 0x80)){
		memcpy(state->buffer, packet->buffer, packet->length);
	}
	MutexPoll(UHCIMutex);
	uint8_t pid = (pipe->endpoint.endpointAddress & 0x80) ? 0x69 : 0xE1;
	uint32_t maxLength = packet->length ? packet->length - 1 : 0x7FF;
	state->td->link = UHCI_LINK_TERMINATE;
	state->td->buffer = (uint32_t)state->bufferPhysical;
	state->td->token = pid | ((uint32_t)pipe->endpoint.deviceAddress << 8) |
		((uint32_t)(pipe->endpoint.endpointAddress & 0x0F) << 15) |
		((uint32_t)(pipe->dataToggle & 1) << 19) | (maxLength << 21);
	state->td->status = UHCI_TD_ACTIVE | UHCI_TD_IOC | UHCI_TD_CERR_3 |
		(pipe->endpoint.speed == USBDeviceLowSpeed ? UHCI_TD_LOW_SPEED : 0);
	state->queue->element = (uint32_t)state->tdPhysical;
	uint32_t spins = packet->timeoutMs ? packet->timeoutMs * 100000U : 1000000U;
	while((state->td->status & UHCI_TD_ACTIVE) && spins--){__asm__ volatile("pause");}
	state->queue->element = UHCI_LINK_TERMINATE;
	UnlockMutex(UHCIMutex);
	if(state->td->status & UHCI_TD_ACTIVE){return USBStatusTimeout;}
	if(state->td->status & UHCI_TD_STALLED){return USBStatusStall;}
	if(state->td->status & UHCI_TD_BABBLE){return USBStatusBufferError;}
	if(state->td->status & (UHCI_TD_BUFFER_ERROR | UHCI_TD_CRC_TIMEOUT | UHCI_TD_BITSTUFF)){return USBStatusCRCError;}
	uint32_t encodedLength = state->td->status & 0x7FF;
	packet->actualLength = encodedLength == 0x7FF ? 0 : encodedLength + 1;
	if(packet->actualLength > packet->length){return USBStatusControllerError;}
	if((pipe->endpoint.endpointAddress & 0x80) && packet->actualLength){memcpy(packet->buffer, state->buffer, packet->actualLength);}
	return USBStatusSuccess;
}

USBStatus_e USBInitializeUHCI(uint32_t index, USBHostController *controller){
	if(!controller){return USBStatusInvalidArgument;}
	PCIDeviceID_t uhci = GetPCIstruct(SerialBus_USB_UHCI);
	uint16_t bus = 0, slot = 0, function = 0;
	PCIHeader0x0_t headerStorage = {0};
	void *header = &headerStorage;
	if(!PCIePCIGetDevice(&uhci, index, &bus, &slot, &function, &header) || !header){return USBStatusUnsupported;}
	bool prefetchable = false, memorySpace = false;
	uint64_t bar = PCIReadBAR(&uhci, &prefetchable, &memorySpace, index, bus, slot, function, __offsetof(PCIHeader0x0_t, BAR[4]));
	if(memorySpace || !bar || bar > UINT16_MAX - 0x20){return USBStatusUnsupported;}
	UHCIDevice *device = (UHCIDevice *)mcalloc(1, sizeof(UHCIDevice));
	if(!device){return USBStatusNoMemory;}
	device->ioBase = (uint16_t)bar;
	device->frameList = USBAllocateDMA(UHCI_FRAME_COUNT * sizeof(uint32_t), &device->frameListPhysical);
	device->anchor = USBAllocateDMA(sizeof(UHCIQueueHead), &device->anchorPhysical);
	if(!device->frameList || !device->anchor){
		USBFreeDMA(device->frameList); USBFreeDMA(device->anchor); mfree(device); return USBStatusNoMemory;
	}
	device->anchor->horizontal = UHCI_LINK_TERMINATE;
	device->anchor->element = UHCI_LINK_TERMINATE;
	for(uint32_t i = 0; i < UHCI_FRAME_COUNT; ++i){device->frameList[i] = (uint32_t)device->anchorPhysical | UHCI_LINK_QUEUE_HEAD;}
	PCIHeader0x0_t *pci = (PCIHeader0x0_t *)header;
	pci->This.Command.IOSpace = true;
	pci->This.Command.BusMaster = true;
	uint32_t commandStatus = (uint32_t)pci->This.Command.IOSpace | ((uint32_t)pci->This.Command.BusMaster << 2);
	PCIWriteVOIDPTR(&uhci, index, bus, slot, function, __offsetof(PCIHeader0x0_t, This.Command), &commandStatus, 1);
	__outw(device->ioBase + UHCI_REG_COMMAND, 0x0000);
	__outw(device->ioBase + UHCI_REG_COMMAND, 0x0004);
	for(uint32_t spin = 0; spin < 1000000; ++spin){__asm__ volatile("pause");}
	__outw(device->ioBase + UHCI_REG_COMMAND, 0x0000);
	__outw(device->ioBase + UHCI_REG_COMMAND, 0x0002);
	for(uint32_t spin = 0; spin < 1000000 && (__inw(device->ioBase + UHCI_REG_COMMAND) & 0x0002); ++spin){__asm__ volatile("pause");}
	if(__inw(device->ioBase + UHCI_REG_COMMAND) & 0x0002){
		USBFreeDMA(device->frameList); USBFreeDMA(device->anchor); mfree(device); return USBStatusControllerError;
	}
	__outw(device->ioBase + UHCI_REG_COMMAND, 0x0000);
	__outw(device->ioBase + UHCI_REG_STATUS, 0x003F);
	__outw(device->ioBase + UHCI_REG_INTERRUPT, 0x0000);
	__outw(device->ioBase + UHCI_REG_FRAME_NUMBER, 0x0000);
	__outl(device->ioBase + UHCI_REG_FRAME_LIST, (uint32_t)device->frameListPhysical);
	__outb(device->ioBase + UHCI_REG_SOF, 0x40);
	UHCISetCommand(device, 0x0041);
	if(!UHCIWaitBits(device, 0x0020, false)){
		USBFreeDMA(device->frameList); USBFreeDMA(device->anchor); mfree(device); return USBStatusControllerError;
	}
	*controller = (USBHostController){
		.ops = {.SetupPipe = UHCIPipeSetup, .SubmitPacket = UHCISubmitPacket, .DestroyPipe = UHCIPipeDestroy},
		.controllerData = device,
		.controllerType = USBControllerUHCI
	};
	return USBStatusSuccess;
}