#pragma once

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/memory/string.h"
#include "kernel/libcrt/hardware/paging/paging.h"
#include "kernel/libcrt/hardware/PCIe/PCIe.h"
#include "kernel/libcrt/hardware/PCIe/Devices.h"
#include "kernel/libcrt/memory/allocator/malloc.h"

#include "kernel/libcrt/hardware/HPET/HPET.h"
#include "kernel/libcrt/hardware/PIT/PIT.h"

#define USBDriverPathFormat "%s/%c.%z.%z.%z.dll"

/* 1.1 HCSPARAMS1 (Offset 0x04) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t max_slots : 8;  // Bits 7:0   - Number of Device Slots
        uint32_t max_intrs : 11; // Bits 18:8  - Number of Interrupters (1..1024)
        uint32_t rsvd      : 5;  // Bits 23:19 - Reserved
        uint32_t max_ports : 8;  // Bits 31:24 - Number of Ports (1..255)
    };
} xhci_hcsparams1_t;

/* 1.2 HCSPARAMS2 (Offset 0x08) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t ist               : 4;  // Bits 3:0   - Isochronous Scheduling Threshold
        uint32_t erst_max          : 4;  // Bits 7:4   - Event Ring Segment Table Max (2^erst_max entries)
        uint32_t rsvd              : 13; // Bits 20:8  - Reserved
        uint32_t max_scratchpad_hi : 5;  // Bits 25:21 - Max Scratchpad Buffers High [9:5]
        uint32_t spr               : 1;  // Bit 26     - Scratchpad Restore
        uint32_t max_scratchpad_lo : 5;  // Bits 31:27 - Max Scratchpad Buffers Low [4:0]
    };
} xhci_hcsparams2_t;

/* 1.3 HCSPARAMS3 (Offset 0x0C) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t u1_dev_exit_lat : 8;  // Bits 7:0   - U1 Device Exit Latency (us)
        uint32_t rsvd            : 8;  // Bits 15:8  - Reserved
        uint32_t u2_dev_exit_lat : 16; // Bits 31:16 - U2 Device Exit Latency (us)
    };
} xhci_hcsparams3_t;

/* 1.4 HCCPARAMS1 (Offset 0x10) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t ac64         : 1;  // Bit 0      - 64-bit Addressing Capability
        uint32_t bnc          : 1;  // Bit 1      - BW Negotiation Capability
        uint32_t csz          : 1;  // Bit 2      - Context Size (0 = 32-byte, 1 = 64-byte)
        uint32_t ppc          : 1;  // Bit 3      - Port Power Control
        uint32_t pind         : 1;  // Bit 4      - Port Indicators
        uint32_t lhrc         : 1;  // Bit 5      - Light HC Reset Capability
        uint32_t ltc          : 1;  // Bit 6      - Latency Tolerance Messaging Capability
        uint32_t nss          : 1;  // Bit 7      - No Secondary SID Support
        uint32_t pae          : 1;  // Bit 8      - Parse All Event Data
        uint32_t spc          : 1;  // Bit 9      - Stopped - Short Packet Capability
        uint32_t sec          : 1;  // Bit 10     - Stopped EDTLA Capability
        uint32_t cfc          : 1;  // Bit 11     - Contiguous Frame ID Capability
        uint32_t max_psa_size : 4;  // Bits 15:12 - Maximum Primary Stream Array Size
        uint32_t xecp         : 16; // Bits 31:16 - xHCI Extended Capabilities Pointer (in DWORDs)
    };
} xhci_hccparams1_t;

/* 1.5 DBOFF (Offset 0x14) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t rsvd   : 2;  // Bits 1:0  - Reserved (4-byte aligned)
        uint32_t offset : 30; // Bits 31:2 - Doorbell Array Offset
    };
} xhci_dboff_t;

/* 1.6 RTSOFF (Offset 0x18) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t rsvd   : 5;  // Bits 4:0  - Reserved (32-byte aligned)
        uint32_t offset : 27; // Bits 31:5 - Runtime Register Space Offset
    };
} xhci_rtsoff_t;

/* 1.7 HCCPARAMS2 (Offset 0x1C) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t u3c     : 1;  // Bit 0     - U3 Entry Capability
        uint32_t cmc     : 1;  // Bit 1     - Configure Endpoint Command Max Exit Latency Too Large Cap
        uint32_t fsc     : 1;  // Bit 2     - Force Save Context Capability
        uint32_t ctc     : 1;  // Bit 3     - Compliance Transition Capability
        uint32_t lec     : 1;  // Bit 4     - Large ESIT Payload Capability
        uint32_t cic     : 1;  // Bit 5     - Configuration Information Capability
        uint32_t etc     : 1;  // Bit 6     - Extended TBC Capability
        uint32_t etc_tsc : 1;  // Bit 7     - Extended TBC TRB Status Capability
        uint32_t gsc     : 1;  // Bit 8     - Get/Set Extended Property Capability
        uint32_t vtc     : 1;  // Bit 9     - Virtualization Based Trusted I/O Capability
        uint32_t rsvd    : 22; // Bits 31:10
    };
} xhci_hccparams2_t;

/* 2.1 USBCMD (Offset 0x00) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t rs     : 1;  // Bit 0      - Run/Stop (1 = Run, 0 = Stop)
        uint32_t hcrst  : 1;  // Bit 1      - Host Controller Reset (self-clearing)
        uint32_t inte   : 1;  // Bit 2      - Interrupter Enable
        uint32_t hsee   : 1;  // Bit 3      - Host System Error Enable
        uint32_t rsvd0  : 3;  // Bits 6:4   - Reserved
        uint32_t lhcrst : 1;  // Bit 7      - Light Host Controller Reset
        uint32_t css    : 1;  // Bit 8      - Controller Save State
        uint32_t crs    : 1;  // Bit 9      - Controller Restore State
        uint32_t ewe    : 1;  // Bit 10     - Enable Wrap Event
        uint32_t eu3s   : 1;  // Bit 11     - Enable U3 MFINDEX Stop
        uint32_t rsvd1  : 1;  // Bit 12     - Reserved
        uint32_t cem    : 1;  // Bit 13     - CEM Enable
        uint32_t ete    : 1;  // Bit 14     - Extended TBC Enable
        uint32_t tsc_en : 1;  // Bit 15     - Extended TBC TRB Status Enable
        uint32_t vtioe  : 1;  // Bit 16     - VTIO Enable
        uint32_t rsvd2  : 15; // Bits 31:17 - Reserved
    };
} xhci_usbcmd_t;

/* 2.2 USBSTS (Offset 0x04) - Note: EINT, PCD, HSE, SRE are RW1C */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t hch   : 1;  // Bit 0      - HC Halted (RO)
        uint32_t rsvd0 : 1;  // Bit 1      - Reserved
        uint32_t hse   : 1;  // Bit 2      - Host System Error (RW1C)
        uint32_t eint  : 1;  // Bit 3      - Event Interrupt (RW1C)
        uint32_t pcd   : 1;  // Bit 4      - Port Change Detect (RW1C)
        uint32_t rsvd1 : 3;  // Bits 7:5   - Reserved
        uint32_t sss   : 1;  // Bit 8      - Save State Status (RO)
        uint32_t rss   : 1;  // Bit 9      - Restore State Status (RO)
        uint32_t sre   : 1;  // Bit 10     - Save/Restore Error (RW1C)
        uint32_t cnr   : 1;  // Bit 11     - Controller Not Ready (RO - wait for 0 before init)
        uint32_t hce   : 1;  // Bit 12     - Host Controller Error (RO)
        uint32_t rsvd2 : 19; // Bits 31:13 - Reserved
    };
} xhci_usbsts_t;

/* 2.3 PAGESIZE (Offset 0x08) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t page_size : 16; // Bits 15:0  - Bit n set = 2^(n+12) byte page size
        uint32_t rsvd      : 16; // Bits 31:16 - Reserved
    };
} xhci_pagesize_t;

/* 2.4 DNCTRL (Offset 0x14) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t n0_n15 : 16; // Bits 15:0  - Notification Enable
        uint32_t rsvd   : 16; // Bits 31:16 - Reserved
    };
} xhci_dnctrl_t;

/* 2.5 CRCR (Offset 0x18, 64-bit) */
typedef union {
    uint64_t raw;
    struct __packed {
        uint64_t rcs          : 1;  // Bit 0     - Ring Cycle State
        uint64_t cs           : 1;  // Bit 1     - Command Stop
        uint64_t ca           : 1;  // Bit 2     - Command Abort
        uint64_t crr          : 1;  // Bit 3     - Command Ring Running (RO)
        uint64_t rsvd         : 2;  // Bits 5:4  - Reserved
        uint64_t cmd_ring_ptr : 58; // Bits 63:6 - Command Ring Pointer (64-byte aligned, shift << 6)
    };
} xhci_crcr_t;

/* 2.6 CONFIG (Offset 0x38) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t max_slots_en : 8;  // Bits 7:0   - Max Device Slots Enabled
        uint32_t u3e          : 1;  // Bit 8      - U3 Entry Enable
        uint32_t cie          : 1;  // Bit 9      - Configuration Information Enable
        uint32_t rsvd         : 22; // Bits 31:10 - Reserved
    };
} xhci_config_t;

/* 3.1 PORTSC (Offset 0x00) */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t ccs        : 1;  // Bit 0      - Current Connect Status (RO)
        uint32_t ped        : 1;  // Bit 1      - Port Enabled/Disabled (RW1CS)
        uint32_t rsvd0      : 1;  // Bit 2      - Reserved
        uint32_t oca        : 1;  // Bit 3      - Over-current Active (RO)
        uint32_t pr         : 1;  // Bit 4      - Port Reset (RW1S)
        uint32_t pls        : 4;  // Bits 8:5   - Port Link State (RWS)
        uint32_t pp         : 1;  // Bit 9      - Port Power (RWS)
        uint32_t port_speed : 4;  // Bits 13:10 - Port Speed (RO)
        uint32_t pic        : 2;  // Bits 15:14 - Port Indicator Control (RWS)
        uint32_t lws        : 1;  // Bit 16     - Port Link State Write Strobe (RW)
        uint32_t csc        : 1;  // Bit 17     - Connect Status Change (RW1CS)
        uint32_t pec        : 1;  // Bit 18     - Port Enabled/Disabled Change (RW1CS)
        uint32_t wrc        : 1;  // Bit 19     - Warm Port Reset Change (RW1CS)
        uint32_t occ        : 1;  // Bit 20     - Over-current Change (RW1CS)
        uint32_t prc        : 1;  // Bit 21     - Port Reset Change (RW1CS)
        uint32_t plc        : 1;  // Bit 22     - Port Link State Change (RW1CS)
        uint32_t cec        : 1;  // Bit 23     - Port Config Error Change (RW1CS)
        uint32_t cas        : 1;  // Bit 24     - Cold Attach Status (RO)
        uint32_t wce        : 1;  // Bit 25     - Wake on Connect Enable (RWS)
        uint32_t wde        : 1;  // Bit 26     - Wake on Disconnect Enable (RWS)
        uint32_t woe        : 1;  // Bit 27     - Wake on Over-current Enable (RWS)
        uint32_t rsvd1      : 2;  // Bits 29:28 - Reserved
        uint32_t dr         : 1;  // Bit 30     - Device Removable (RO)
        uint32_t wpr        : 1;  // Bit 31     - Warm Port Reset (RW1S)
    };
} xhci_portsc_t;

/* 3.2 PORTPMSC - USB 3.0 */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t u1_timeout : 8;
        uint32_t u2_timeout : 8;
        uint32_t fla        : 1;
        uint32_t rsvd       : 15;
    };
} xhci_portpmsc_usb3_t;

/* 3.2b PORTPMSC - USB 2.0 */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t l1_status      : 3;
        uint32_t rwe            : 1;
        uint32_t besd           : 4;
        uint32_t l1_device_slot : 8;
        uint32_t hle            : 1;
        uint32_t rsvd           : 11;
        uint32_t port_test_ctrl : 4;
    };
} xhci_portpmsc_usb2_t;

/* 3.3 PORTLI - USB 3.0 */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t link_error_count : 16;
        uint32_t rlc              : 4;
        uint32_t tlc              : 4;
        uint32_t rsvd             : 8;
    };
} xhci_portli_usb3_t;

/* 3.4 PORTHLPMC - USB 2.0 */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t hirdm : 2;
        uint32_t l1_to : 8;
        uint32_t besld : 4;
        uint32_t rsvd  : 18;
    };
} xhci_porthlpmc_usb2_t;

/* 4.1 MFINDEX */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t microframe_index : 14;
        uint32_t rsvd             : 18;
    };
} xhci_mfindex_t;

/* 4.2 IMAN */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t ip   : 1;
        uint32_t ie   : 1;
        uint32_t rsvd : 30;
    };
} xhci_iman_t;

/* 4.3 IMOD */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t imodi : 16;
        uint32_t imodc : 16;
    };
} xhci_imod_t;

/* 4.4 ERSTSZ */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t erst_size : 16;
        uint32_t rsvd      : 16;
    };
} xhci_erstsz_t;

/* 4.5 ERSTBA */
typedef union {
    uint64_t raw;
    struct __packed {
        uint64_t rsvd          : 6;
        uint64_t erst_base_ptr : 58;
    };
} xhci_erstba_t;

/* 4.6 ERDP */
typedef union {
    uint64_t raw;
    struct __packed {
        uint64_t desi           : 3;
        uint64_t ehb            : 1;
        uint64_t er_dequeue_ptr : 60;
    };
} xhci_erdp_t;

/* 5.1 Doorbell Register */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t db_target : 8;
        uint32_t rsvd      : 8;
        uint32_t db_stream : 16;
    };
} xhci_doorbell_reg_t;

/* 5.2 Extended Capability Header */
typedef union {
    uint32_t raw;
    struct __packed {
        uint32_t cap_id   : 8;
        uint32_t next_ptr : 8;
        uint32_t cap_spec : 16;
    };
} xhci_ext_cap_hdr_t;

/* 5.3 USB Legacy Support Capability (Cap ID = 1) */
typedef struct __packed {
    union {
        uint32_t raw;
        struct __packed {
            uint32_t cap_id        : 8;
            uint32_t next_ptr      : 8;
            uint32_t hc_bios_owned : 1;
            uint32_t rsvd0         : 7;
            uint32_t hc_os_owned   : 1;
            uint32_t rsvd1         : 7;
        };
    } usblegsup;

    union {
        uint32_t raw;
        struct __packed {
            uint32_t usb_smi_en        : 1;
            uint32_t rsvd0             : 3;
            uint32_t smi_on_hse_en     : 1;
            uint32_t rsvd1             : 8;
            uint32_t smi_on_os_own_en  : 1;
            uint32_t smi_on_pci_cmd_en : 1;
            uint32_t smi_on_bar_en     : 1;
            uint32_t smi_on_event_intr : 1;
            uint32_t rsvd2             : 3;
            uint32_t smi_on_hse        : 1;
            uint32_t rsvd3             : 8;
            uint32_t smi_on_os_own_chg : 1;
            uint32_t smi_on_pci_cmd    : 1;
            uint32_t smi_on_bar        : 1;
        };
    } usblegctlsts;
} xhci_usb_legacy_cap_t;

/* 5.4 Supported Protocol Capability (Cap ID = 2) */
typedef struct __packed {
    union {
        uint32_t raw;
        struct __packed {
            uint32_t cap_id    : 8;
            uint32_t next_ptr  : 8;
            uint32_t rev_minor : 8;
            uint32_t rev_major : 8;
        };
    } dword0;

    uint32_t name_string;

    union {
        uint32_t raw;
        struct __packed {
            uint32_t compat_port_offset : 8;
            uint32_t compat_port_count  : 8;
            uint32_t protocol_defined   : 12;
            uint32_t psic               : 4;
        };
    } dword2;

    union {
        uint32_t raw;
        struct __packed {
            uint32_t protocol_slot_type : 5;
            uint32_t rsvd               : 27;
        };
    } dword3;

    union {
        uint32_t raw;
        struct __packed {
            uint32_t psiv : 4;
            uint32_t psie : 2;
            uint32_t plt  : 2;
            uint32_t pfd  : 1;
            uint32_t rsvd : 5;
            uint32_t lp   : 2;
            uint32_t psim : 16;
        };
    } psi[];
} xhci_supported_protocol_cap_t;