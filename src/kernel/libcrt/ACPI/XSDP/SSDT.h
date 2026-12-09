#pragma once

//  The ACPI SSDT (Secondary System Descriptor Table) It contains additional AML to interact with devices. 
#define XSDT_SSDTCode    "SSDT"

#pragma message "SSDT contains AML Code, The Length Property details the Length of both the SSDT Hdr and AML Code"

typedef ACPIStdHeader_t SSDT_t;