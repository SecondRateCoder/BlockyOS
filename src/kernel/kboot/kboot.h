#pragma once

#include "src/kernel/services/USB/service.h"

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/IDT/APIC/APIC.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/hardware/IDT/IDT.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/ACPI/ACPI.h"
#include "kernel/libcrt/ACPI/AML/AML.h"
#include "kernel/libcrt/ACPI/AML/AMLHelpers.h"
#include "kernel/libcrt/hardware/SSE/SSE.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPICTimer.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/math/math.h"
#include "kernel/libcrt/memory/memory.h"
#include "kernel/libcrt/memory/string.h"

#include "kernel/libcrt/ACPI/RSDP/RSDT.h"
#include "kernel/libcrt/ACPI/RSDP/DSDT.h"
#include "kernel/libcrt/ACPI/RSDP/MADT.h"
#include "kernel/libcrt/ACPI/RSDP/SRAT.H"
#include "kernel/libcrt/ACPI/RSDP/SSDT.h"
#include "kernel/libcrt/ACPI/RSDP/FADT.h"
#include "kernel/libcrt/ACPI/RSDP/FACP.h"

#include "kernel/libcrt/ACPI/XSDP/XSDT.h"
#include "kernel/libcrt/ACPI/XSDP/BGRT.h"
#include "kernel/libcrt/ACPI/XSDP/DSDT.h"
#include "kernel/libcrt/ACPI/XSDP/MADT.h"
#include "kernel/libcrt/ACPI/XSDP/SRAT.H"
#include "kernel/libcrt/ACPI/XSDP/SSDT.h"
#include "kernel/libcrt/ACPI/XSDP/FADT.h"
#include "kernel/libcrt/ACPI/XSDP/FACP.h"

#include "kernel/services/Media/service.h"
#include "kernel/services/IO/service.h"
#include "kernel/services/IO/hostfs/controllers/frat/frat.h"

#ifdef bochs_breakpoint
	#undef bochs_breakpoint
#endif
#define bochs_breakpoint	__bochs

// typedef LibAPI USBStatus_e (*USBControlTransfer_F)(USBPipe *pipe, const USBSetupPacketData_t *setup, void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength);
// typedef LibAPI USBStatus_e (*ReceivePacket_F)(USBPipe *pipe, void *data, uint32_t capacity, uint32_t timeoutMs, uint32_t *actualLength);
// typedef LibAPI USBStatus_e (*PassPacket_F)(USBPipe *pipe, const void *data, uint32_t length, uint32_t timeoutMs, uint32_t *actualLength);
// typedef LibAPI void (*USBClosePipe_F)(USBPipe *pipe);
// typedef LibAPI USBStatus_e (*USBSetupPipe_F)(USBHostController *controller, USBPipe *pipe, const USBEndpointConfig *endpoint);
// typedef LibAPI void *(*USBAllocateDMA_F)(uint64_t bytes, uint64_t *physicalAddress);
// typedef LibAPI void (*USBFreeDMA_F)(void *buffer);
// typedef LibAPI USBStatus_e (*USBInitializeEHCI_F)(uint32_t index, USBHostController *controller);
// typedef LibAPI USBStatus_e (*USBInitializeOHCI_F)(uint32_t index, USBHostController *controller);
// typedef LibAPI USBStatus_e (*USBInitializeUHCI_F)(uint32_t index, USBHostController *controller);

// static USBInitializeOHCI_F USBInitializeOHCIFPTR;
// static USBInitializeEHCI_F USBInitializeEHCIFPTR;
// static USBInitializeUHCI_F USBInitializeUHCIFPTR;
// static USBFreeDMA_F USBFreeDMAFPTR;
// static USBAllocateDMA_F USBAllocateDMAFPTR;
// static USBSetupPipe_F USBSetupPipeFPTR;
// static USBClosePipe_F USBClosePipeFPTR;
// static PassPacket_F PassPacketFPTR;
// static ReceivePacket_F ReceivePacketFPTR;
// static USBControlTransfer_F USBControlTransferFPTR;

void *ResolveLibUSBDll(rawenv re, conf_fsroot *root, const char *fname);