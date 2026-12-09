#pragma once

//  The ACPI SSDT (Secondary System Descriptor Table) It contains additional AML to interact with devices. 
#define RSDT_DSDTCode    "DSDT"

#pragma message "DSDT contains AML Code, The Length Property details the Length of both the DSDT Hdr and AML Code"

typedef ACPIStdHeader_t DSDT_t;