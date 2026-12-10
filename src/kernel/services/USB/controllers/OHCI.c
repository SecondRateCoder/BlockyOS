#include "OHCI.h"

#define OHCI_PCI_BASE_CLASS 0x0C
#define OHCI_PCI_SUBCLASS 0x03
#define OHCI_PCI_PROGIF 0x10
#define OHCI_HC_REVISION 0x00
#define OHCI_HC_CONTROL 0x04
#define OHCI_HC_COMMAND_STATUS 0x08
#define OHCI_HC_INTERRUPT_DISABLE 0x14
#define OHCI_HC_HCCA 0x18
#define OHCI_HC_BULK_HEAD_ED 0x28
#define OHCI_HC_FRAME_INTERVAL 0x34
#define OHCI_HC_PERIODIC_START 0x40
#define OHCI_CONTROL_BULK_ENABLE (1U << 5)
#define OHCI_CONTROL_OPERATIONAL (2U << 6)
#define OHCI_COMMAND_RESET 1U
#define OHCI_COMMAND_BULK_FILLED (1U << 2)
#define OHCI_TD_CC_NOT_ACCESSED (0xFU << 28)
#define OHCI_TD_ROUNDING (1U << 18)
#define OHCI_TD_DIR_OUT (1U << 19)
#define OHCI_TD_DIR_IN (2U << 19)
#define OHCI_TD_TOGGLE_CARRY (0U << 24)
#define OHCI_TD_TOGGLE_DATA0 (2U << 24)
#define OHCI_TD_TOGGLE_DATA1 (3U << 24)

typedef struct __packed{
	volatile uint32_t control;
	volatile uint32_t tailPointer;
	volatile uint32_t headPointer;
	volatile uint32_t nextED;
}OHCIED;

typedef struct __packed{
	volatile uint32_t control;
	volatile uint32_t bufferPointer;
	volatile uint32_t nextTD;
	volatile uint32_t bufferEnd;
}OHCITD;

typedef struct{
	volatile uint32_t *registers;
	uint32_t *hcca;
	uint64_t hccaPhysical;
	OHCIED *bulkHead;
	uint64_t bulkHeadPhysical;
}OHCIDevice;

typedef struct{
	OHCIED *ed;
	uint64_t edPhysical;
	OHCITD *td;
	uint64_t tdPhysical;
	OHCITD *dummy;
	uint64_t dummyPhysical;
	void *buffer;
	uint64_t bufferPhysical;
	uint32_t bufferCapacity;
}OHCIPipe;

static CommonMutex_t OHCIMutex = MutexEnableFlag;

static USBStatus_e OHCIPipeSetup(USBHostController *controller, USBPipe *pipe){
	OHCIDevice *device = controller->controllerData;
	if(pipe->endpoint.transferType != USBTransferBulk || pipe->endpoint.speed == USBDeviceHighSpeed ||
		pipe->endpoint.speed == USBDeviceLowSpeed ||
		pipe->endpoint.maxPacketSize > 64){return USBStatusUnsupported;}
	OHCIPipe *state = (OHCIPipe *)mcalloc(1, sizeof(OHCIPipe));
	if(!state){return USBStatusNoMemory;}
	state->ed = USBAllocateDMA(sizeof(OHCIED), &state->edPhysical);
	state->td = USBAllocateDMA(sizeof(OHCITD), &state->tdPhysical);
	state->dummy = USBAllocateDMA(sizeof(OHCITD), &state->dummyPhysical);
	state->bufferCapacity = pipe->endpoint.maxPacketSize;
	state->buffer = USBAllocateDMA(state->bufferCapacity, &state->bufferPhysical);
	if(!state->ed || !state->td || !state->dummy || !state->buffer){
		USBFreeDMA(state->ed); USBFreeDMA(state->td); USBFreeDMA(state->dummy); USBFreeDMA(state->buffer); mfree(state);
		return USBStatusNoMemory;
	}
	state->ed->control = (pipe->endpoint.deviceAddress & 0x7F) |
		((uint32_t)(pipe->endpoint.endpointAddress & 0x0F) << 7) |
		((pipe->endpoint.endpointAddress & 0x80) ? (2U << 11) : (1U << 11)) |
		(pipe->endpoint.speed == USBDeviceLowSpeed ? (1U << 13) : 0) |
		((uint32_t)pipe->endpoint.maxPacketSize << 16);
	state->ed->tailPointer = (uint32_t)state->dummyPhysical;
	state->ed->headPointer = (uint32_t)state->dummyPhysical;
	pipe->controllerData = state;
	MutexPoll(OHCIMutex);
	state->ed->nextED = device->bulkHead->nextED;
	device->bulkHead->nextED = (uint32_t)state->edPhysical;
	UnlockMutex(OHCIMutex);
	return USBStatusSuccess;
}

static void OHCIPipeDestroy(USBHostController *controller, USBPipe *pipe){
	OHCIDevice *device = controller->controllerData;
	OHCIPipe *state = pipe->controllerData;
	if(!state){return;}
	MutexPoll(OHCIMutex);
	OHCIED *cursor = device->bulkHead;
	while(cursor->nextED){
		OHCIED *next = (OHCIED *)MapVirtual((void *)(uint64_t)(cursor->nextED & ~0x0FU));
		if(!next || next == InvalidPointer){break;}
		if(next == state->ed){cursor->nextED = state->ed->nextED; break;}
		cursor = next;
	}
	UnlockMutex(OHCIMutex);
	USBFreeDMA(state->ed); USBFreeDMA(state->td); USBFreeDMA(state->dummy); USBFreeDMA(state->buffer); mfree(state);
	pipe->controllerData = NULL;
}

static USBStatus_e OHCISubmitPacket(USBHostController *controller, USBPipe *pipe, USBPacket *packet){
	OHCIDevice *device = controller->controllerData;
	OHCIPipe *state = pipe->controllerData;
	if(!state || !packet || packet->hasSetup || packet->length > state->bufferCapacity){return USBStatusUnsupported;}
	if(packet->length && !(pipe->endpoint.endpointAddress & 0x80)){memcpy(state->buffer, packet->buffer, packet->length);}
	MutexPoll(OHCIMutex);
	memset(state->td, 0, sizeof(OHCITD));
	state->td->control = OHCI_TD_CC_NOT_ACCESSED | OHCI_TD_ROUNDING |
		((pipe->endpoint.endpointAddress & 0x80) ? OHCI_TD_DIR_IN : OHCI_TD_DIR_OUT) |
		((pipe->dataToggle & 1) ? OHCI_TD_TOGGLE_DATA1 : OHCI_TD_TOGGLE_DATA0);
	state->td->bufferPointer = (uint32_t)state->bufferPhysical;
	state->td->nextTD = (uint32_t)state->dummyPhysical;
	state->td->bufferEnd = packet->length ? (uint32_t)(state->bufferPhysical + packet->length - 1) : (uint32_t)state->bufferPhysical;
	state->dummy->control = OHCI_TD_CC_NOT_ACCESSED;
	state->dummy->nextTD = 0;
	state->ed->tailPointer = (uint32_t)state->dummyPhysical;
	state->ed->headPointer = (uint32_t)state->tdPhysical;
	device->registers[OHCI_HC_COMMAND_STATUS / 4] = OHCI_COMMAND_BULK_FILLED;
	uint32_t spins = packet->timeoutMs ? packet->timeoutMs * 100000U : 1000000U;
	uint32_t condition = 0xF;
	while(spins--){
		condition = state->td->control >> 28;
		if(condition != 0xF){break;}
		__asm__ volatile("pause");
	}
	UnlockMutex(OHCIMutex);
	if(condition == 0xF){return USBStatusTimeout;}
	if(condition == 0){
		uint32_t actual = packet->length;
		if(packet->length && state->td->bufferPointer >= state->bufferPhysical &&
			state->td->bufferPointer <= state->bufferPhysical + packet->length){
			actual = (uint32_t)(state->td->bufferPointer - state->bufferPhysical);
		}
		packet->actualLength = actual;
		if((pipe->endpoint.endpointAddress & 0x80) && actual){memcpy(packet->buffer, state->buffer, actual);}
		return USBStatusSuccess;
	}
	if(condition == 4){return USBStatusStall;}
	if(condition == 8 || condition == 9){return USBStatusBufferError;}
	if(condition == 5){return USBStatusTimeout;}
	return USBStatusControllerError;
}

USBStatus_e USBInitializeOHCI(uint32_t index, USBHostController *controller){
	if(!controller){return USBStatusInvalidArgument;}
	PCIDeviceID_t ohci = GetPCIstruct(SerialBus_USB_OHCI);
	uint16_t bus = 0, slot = 0, function = 0;
	PCIHeader0x0_t headerStorage = {0};
	void *header = &headerStorage;
	if(!PCIePCIGetDevice(&ohci, index, &bus, &slot, &function, &header) || !header){return USBStatusUnsupported;}
	bool prefetchable = false, memorySpace = false;
	uint64_t physical = PCIReadBAR(&ohci, &prefetchable, &memorySpace, index, bus, slot, function, __offsetof(PCIHeader0x0_t, BAR[0]));
	if(!memorySpace || !physical){return USBStatusUnsupported;}
	OHCIDevice *device = (OHCIDevice *)mcalloc(1, sizeof(OHCIDevice));
	if(!device){return USBStatusNoMemory;}
	device->registers = AllocNonMapped((void *)physical, 1, ReadWritable | SupervisorMode | PageLevelCacheEnable, 0);
	device->hcca = USBAllocateDMA(PAGE_SIZE, &device->hccaPhysical);
	device->bulkHead = USBAllocateDMA(sizeof(OHCIED), &device->bulkHeadPhysical);
	if(!device->registers || !device->hcca || !device->bulkHead){
		USBFreeDMA(device->hcca); USBFreeDMA(device->bulkHead); mfree(device); return USBStatusNoMemory;
	}
	device->bulkHead->control = 1U << 14;
	PCIHeader0x0_t *pci = (PCIHeader0x0_t *)header;
	pci->This.Command.MemorySpace = true;
	pci->This.Command.BusMaster = true;
	uint32_t command = (uint32_t)pci->This.Command.MemorySpace | ((uint32_t)pci->This.Command.BusMaster << 2);
	PCIWriteVOIDPTR(&ohci, index, bus, slot, function, __offsetof(PCIHeader0x0_t, This.Command), &command, 1);
	device->registers[OHCI_HC_INTERRUPT_DISABLE / 4] = UINT32_MAX;
	device->registers[OHCI_HC_COMMAND_STATUS / 4] = OHCI_COMMAND_RESET;
	uint32_t spins = 1000000;
	for(; spins; --spins){
		if(!(device->registers[OHCI_HC_COMMAND_STATUS / 4] & OHCI_COMMAND_RESET)){break;}
		_DebugPrintf(". ");	Sleep(MS, 1);
	}
	if(!spins){USBFreeDMA(device->hcca); USBFreeDMA(device->bulkHead); mfree(device); return USBStatusControllerError;}
	device->registers[OHCI_HC_HCCA / 4] = (uint32_t)device->hccaPhysical;
	device->registers[OHCI_HC_BULK_HEAD_ED / 4] = (uint32_t)device->bulkHeadPhysical;
	device->registers[OHCI_HC_FRAME_INTERVAL / 4] = 0x2EDF;
	device->registers[OHCI_HC_PERIODIC_START / 4] = 0x2A2F;
	device->registers[OHCI_HC_CONTROL / 4] = OHCI_CONTROL_OPERATIONAL | OHCI_CONTROL_BULK_ENABLE;
	*controller = (USBHostController){
		.ops = {.SetupPipe = OHCIPipeSetup, .SubmitPacket = OHCISubmitPacket, .DestroyPipe = OHCIPipeDestroy},
		.controllerData = device,
		.controllerType = USBControllerOHCI
	};
	return USBStatusSuccess;
}