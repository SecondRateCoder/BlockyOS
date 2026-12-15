#pragma once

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

#include "kernel/libcrt/scheduler/kscheduler.h"

#include "kernel/services/USB/xhci/xhci.h"
#include "kernel/services/USB/service.h"
#undef FORCE_LOCAL_EXEC
#include "kernel/services/Exec/pe.h"
#include "kernel/services/Media/service.h"

#include "kernel/services/IO/service.h"
#include "kernel/services/IO/hostfs/controllers/frat/frat.h"

#define KernelUSBDriversFolder		"SYSD/USB"