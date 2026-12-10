#include "service.h"

void *USBAllocateDMA(uint64_t bytes, uint64_t *physicalAddress){
	if(!bytes || !physicalAddress){return NULL;}
	void *buffer = AllocatePages(InvalidPointer, bytes, ReadWritable | SupervisorMode | PageLevelCacheEnable | ContiguousPhysicalPages,
		0, TypeMask1, sizeof(TypeMask1));
	if(!buffer || buffer == InvalidPointer){return NULL;}
	uint64_t physical = (uint64_t)MapPhysical(buffer);
	if(physical == InvalidPointer64 || physical > UINT32_MAX || bytes - 1 > UINT32_MAX - physical){FreePages(buffer);	return NULL;}
	*physicalAddress = physical;
	return buffer;
}
void USBFreeDMA(void *buffer){if(buffer && buffer != InvalidPointer){FreePages(buffer);}}

static bool USBValidPipe(const USBPipe *pipe){return pipe && pipe->initialized && pipe->controller && pipe->controller->ops.SubmitPacket;}

static USBStatus_e USBSubmit(USBPipe *pipe, USBPacket *packet){
	if(!USBValidPipe(pipe) || !packet){return USBStatusInvalidArgument;}
	packet->actualLength = 0;
	USBStatus_e status = pipe->controller->ops.SubmitPacket(pipe->controller, pipe, packet);
	if(status == USBStatusSuccess && packet->actualLength > packet->length){
		_DebugPrintf("\tSts: %z, ACCLen: %z", status, packet->actualLength);	return USBStatusControllerError;}
	return status;
}

USBStatus_e USBSetupPipe(USBHostController *controller, USBPipe *pipe, const USBEndpointConfig *endpoint){
	if(!controller || !pipe || !endpoint || !controller->ops.SetupPipe || !controller->ops.SubmitPacket ||
		!endpoint->maxPacketSize || endpoint->deviceAddress > 127 || (endpoint->endpointAddress & 0x70) ||
		endpoint->transferType > USBTransferInterrupt || endpoint->speed > USBDeviceHighSpeed){
		return USBStatusInvalidArgument;
	}
	memset(pipe, 0, sizeof(*pipe));
	pipe->controller = controller;
	pipe->endpoint = *endpoint;
	USBStatus_e status = controller->ops.SetupPipe(controller, pipe);
	if(status != USBStatusSuccess){
		_DebugPrintf("\nController Port Setup Failure");
		memset(pipe, 0, sizeof(*pipe));
		return status;
	}
	pipe->initialized = true;
	return USBStatusSuccess;
}

void USBClosePipe(USBPipe *pipe){
	if(!pipe){return;}
	if(pipe->initialized && pipe->controller && pipe->controller->ops.DestroyPipe){
		pipe->controller->ops.DestroyPipe(pipe->controller, pipe);
	}
	memset(pipe, 0, sizeof(*pipe));
}

USBStatus_e PassPacket(USBPipe *pipe, const void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength){
	if(actualLength){*actualLength = 0;}
	if(!USBValidPipe(pipe) || pipe->endpoint.transferType == USBTransferControl ||
		pipe->endpoint.transferType == USBTransferIsochronous ||
		(pipe->endpoint.endpointAddress & 0x80) || length > pipe->endpoint.maxPacketSize ||
		(length && !data)){
		return USBStatusInvalidArgument;
	}
	USBPacket packet = {.buffer = (void *)data, .length = length, .timeoutMs = timeoutMs};
	USBStatus_e status = USBSubmit(pipe, &packet);
	if(status == USBStatusSuccess){
		if(packet.actualLength != length){return USBStatusControllerError;}
		pipe->dataToggle ^= 1;
	}
	if(actualLength){*actualLength = packet.actualLength;}
	return status;
}

USBStatus_e ReceivePacket(USBPipe *pipe, void *data, uint32_t capacity, uint32_t timeoutMs, uint32_t *actualLength){
	if(actualLength){*actualLength = 0;}
	if(!USBValidPipe(pipe) || pipe->endpoint.transferType == USBTransferControl ||
		pipe->endpoint.transferType == USBTransferIsochronous ||
		!(pipe->endpoint.endpointAddress & 0x80) || capacity > pipe->endpoint.maxPacketSize ||
		(capacity && !data)){
		return USBStatusInvalidArgument;
	}
	USBPacket packet = {.buffer = data, .length = capacity, .timeoutMs = timeoutMs};
	USBStatus_e status = USBSubmit(pipe, &packet);
	if(status == USBStatusSuccess){pipe->dataToggle ^= 1;}
	if(actualLength){*actualLength = packet.actualLength;}
	return status;
}

USBStatus_e USBControlTransfer(USBPipe *pipe, const USBSetupPacketData_t *setup, void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength){
	if(actualLength){*actualLength = 0;}
	if(!USBValidPipe(pipe) || !setup || pipe->endpoint.transferType != USBTransferControl ||
		(pipe->endpoint.endpointAddress & 0x0F) != 0 || length != setup->DataStageLength ||
		(length && !data)){
		// _DebugPrintf("\nFAIL:\t{V:%z STP:%z TTP:%z EPA:%z L:%z DSL:%z D:%z}", 
		// 	USBValidPipe(pipe), setup, pipe->endpoint.transferType == USBTransferControl, 
		// 	pipe->endpoint.endpointAddress & 0x0F, length == setup->DataStageLength, length && data);
		return USBStatusInvalidArgument;
	}
	USBPacket packet = {
		.buffer = data,
		.length = length,
		.timeoutMs = timeoutMs,
		.setup = *setup,
		.hasSetup = true
	};
	USBStatus_e status = USBSubmit(pipe, &packet);
	if(actualLength){*actualLength = packet.actualLength;}
	return status;
}