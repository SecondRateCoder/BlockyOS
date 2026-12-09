#include "ACPI.h"

#include "RSDP/RSDT.h"
#include "RSDP/DSDT.h"
#include "RSDP/MADT.h"
#include "RSDP/SRAT.H"
#include "RSDP/SSDT.h"
#include "RSDP/FADT.h"
#include "RSDP/FACP.h"

#include "XSDP/XSDT.h"
#include "XSDP/BGRT.h"
#include "XSDP/DSDT.h"
#include "XSDP/MADT.h"
#include "XSDP/SRAT.H"
#include "XSDP/SSDT.h"
#include "XSDP/FADT.h"
#include "XSDP/FACP.h"

#include "kernel/libcrt/hardware/IO/IO.h"
#include "kernel/libcrt/hardware/PCIe/PCIe.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"


bool ValidateHeader(ACPIStdHeader_t *Header){
	//	Real tables are a few KiB to a few hundred KiB. A Length far beyond that means Header is not a table (wrong
	//	address): summing e.g. 4GiB byte by byte is what looks like a hang under Bochs. 16MiB is a generous upper bound.
	if(!Header || Header->Length < sizeof(ACPIStdHeader_t) || Header->Length > (16U << 20)){return false;}
	uint8_t checksum = 0, *buffer = (uint8_t *)Header;
	for(uint32_t cc = 0; cc < Header->Length; ++cc){checksum += buffer[cc];}
	//	Overflow into 0
	return (checksum == 0);
}

uint8_t __noinline GetACPIRevision(void *ACPIBase){return *(uint8_t *)(ACPIBase + __offsetof(RSDP_t, Version0.Revision));}

//	ACPIBase is the PHYSICAL address of the RSDT/XSDT, and every table below it is read at its physical address through
//	the identity map. MapVirtual must NOT be used here: it returns an allocator coordinate, not the table's address
//	(and it was being applied twice: once in SearchACPITable and again here).
static void *_SearchTable(char Signature[4], void *ACPIBase, uint8_t Revision){
	bool supported = true;
	ACPIStdHeader_t *RootTable = (ACPIStdHeader_t *)ACPIBase;
	if(!RootTable || !ValidateHeader(RootTable)){return NULL;}
	if(Revision >= XSDPRevision){
		XSDT_t *Table = (XSDT_t *)RootTable;
		// for(uint32_t cc = 0; cc < XSDT_NSupported; ++cc){
		// 	if(!memcmp(Signature, (void *)XSDT_SupportedTables[cc], sizeof(uint32_t))){supported = true;	break;}}
		if(!supported){return NULL;}
		
		uint32_t entryCount = (Table->Header.Length - sizeof(ACPIStdHeader_t)) / sizeof(Table->Pointers[0]);
		for(uint32_t cc = 0; cc < entryCount; ++cc){
			ACPIStdHeader_t *Entry = (ACPIStdHeader_t *)(uint64_t)(Table->Pointers[cc]);
			//	Compare the signature first: only the table we want needs its checksum summed.
			if(Entry && !memcmp(Entry->Signature, Signature, sizeof(uint32_t)) && ValidateHeader(Entry)){return Entry;}
		}
	}else{
		RSDT_t *Table = (RSDT_t *)RootTable;
		// for(uint32_t cc = 0; cc < RSDT_NSupported; ++cc){
		// 	if(!memcmp(Signature, (void *)RSDT_SupportedTables[cc], sizeof(uint32_t))){supported = true;	break;}}
		if(!supported){return NULL;}
		uint32_t entryCount = (Table->Header.Length - sizeof(ACPIStdHeader_t)) / sizeof(Table->Pointers[0]);
		for(uint32_t cc = 0; cc < entryCount; ++cc){
			ACPIStdHeader_t *Entry = (ACPIStdHeader_t *)(uint64_t)(Table->Pointers[cc]);
			if(Entry && !memcmp(Entry->Signature, Signature, sizeof(uint32_t)) && ValidateHeader(Entry)){return Entry;}
		}
	}
	return NULL;
}

void *SearchACPITable(char Signature[4], void *ACPIBase){
	static __linkersection(.bss) void *HDRS[32];
	static __linkersection(.bss) uint8_t CurrentCacheCtr;
	static __linkersection(.bss) char SECTIONS[4][32];
	for(uint64_t cc = 0; cc < 32; ++cc){if(!memcmp(Signature, SECTIONS[cc], 4) && HDRS[cc]){
		/*_DebugPrintf("\nCached ACPI Entry: %c%c%c%c", SECTIONS[cc][0], SECTIONS[cc][1], SECTIONS[cc][2], SECTIONS[cc][3]);*/	return HDRS[cc];}}
	if(!Signature || !ACPIBase){_DebugPrintf("\nSearchACPITable: null signature or RSDP");	return NULL;}
	RSDP_t *RSDP = (RSDP_t *)ACPIBase;
	if(memcmp(RSDP->Version0.Signature, RSDPMagic, 7)){
		_DebugPrintf("\nSearchACPITable: invalid RSDP signature at 0x%0z", ACPIBase);
		return NULL;
	}
	uint8_t Checksum = 0;
	for(uint32_t cc = 0; cc < sizeof(RSDP->Version0); ++cc){Checksum += ((uint8_t *)RSDP)[cc];}
	if(Checksum){_DebugPrintf("\nSearchACPITable: invalid RSDP checksum");	return NULL;}
	uint8_t Revision = RSDP->Version0.Revision;
	void *Root = NULL;
	if(Revision >= XSDPRevision){
		XSDP_t *XSDP = (XSDP_t *)RSDP;
		if((XSDP->Version1.Length >= sizeof(*XSDP)) && (XSDP->Version1.Length <= 4096)){
			Checksum = 0;
			for(uint32_t cc = 0; cc < XSDP->Version1.Length; ++cc){Checksum += ((uint8_t *)XSDP)[cc];}
			if(!Checksum){Root = (void *)(uint64_t)XSDP->Version1.XsdtAddress;}
			else{_DebugPrintf("\nSearchACPITable: invalid extended RSDP checksum or XSDT address");}
		}else{_DebugPrintf("\nSearchACPITable: invalid extended RSDP length=%z", (uint64_t)XSDP->Version1.Length);}
	}
	if(Root){
		_DebugPrintf("\nSearchACPITable: checking XSDT at 0x%0z for %c%c%c%c", Root, Signature[0], Signature[1], Signature[2], Signature[3]);
		void *Found = _SearchTable(Signature, Root, Revision);
		if(Found){_DebugPrintf("\nSearchACPITable: found %c%c%c%c at 0x%0z", Signature[0], Signature[1], Signature[2], Signature[3], Found); 
			HDRS[CurrentCacheCtr] = Found;	memcpy(SECTIONS[CurrentCacheCtr], Signature, sizeof(char) * 4);	CurrentCacheCtr++;	return Found;}
		_DebugPrintf("\nSearchACPITable: table %c%c%c%c not found in XSDT", Signature[0], Signature[1], Signature[2], Signature[3]);
	}
	// if(!RSDP->Version0.RsdtAddress){_DebugPrintf("\nSearchACPITable: no usable XSDT or RSDT address");	return NULL;}
	Root = (void *)(uint64_t)RSDP->Version0.RsdtAddress;
	_DebugPrintf("\nSearchACPITable: checking RSDT at 0x%0z for %c%c%c%c", Root, Signature[0], Signature[1], Signature[2], Signature[3]);
	void *Found = _SearchTable(Signature, Root, 0);
	if(!Found){_DebugPrintf("\nSearchACPITable: table %c%c%c%c not found in RSDT", Signature[0], Signature[1], Signature[2], Signature[3]);}
	else{_DebugPrintf("\nSearchACPITable: found %c%c%c%c at 0x%0z", Signature[0], Signature[1], Signature[2], Signature[3], Found);}
	if(Found){HDRS[CurrentCacheCtr] = Found;	memcpy(SECTIONS[CurrentCacheCtr], Signature, sizeof(char) * 4);	CurrentCacheCtr++;}	return Found;
}

//	Every table is decoded from raw byte offsets taken from the ACPI specification, not from the RSDT_/XSDT_ structs. 
//	Several of those structs have layout errors (see the notes in the reply), and the raw reads are alignment-safe on packed data.
//	Assumes the tables are identity mapped (as PrintACPI already did).

#define ACPIHeaderSize		36U
#define ACPIMaxTableLength	0x1000000U
#define ACPIMaxRootEntries	256U

_Static_assert(sizeof(ACPIStdHeader_t) == ACPIHeaderSize, "ACPIStdHeader_t must be exactly 36 bytes (is it __packed?)");

static inline uint8_t ACPIRd8(const void *B, uint32_t O){return ((const uint8_t *)B)[O];}
static inline uint16_t ACPIRd16(const void *B, uint32_t O){return (uint16_t)(ACPIRd8(B, O) | ((uint16_t)ACPIRd8(B, O + 1) << 8));}
static inline uint32_t ACPIRd32(const void *B, uint32_t O){return (uint32_t)ACPIRd16(B, O) | ((uint32_t)ACPIRd16(B, O + 2) << 16);}
static inline uint64_t ACPIRd64(const void *B, uint32_t O){return (uint64_t)ACPIRd32(B, O) | ((uint64_t)ACPIRd32(B, O + 4) << 32);}
//	A character widened to 64 bits, because %c / %z read 8 bytes from the argument list.
static inline uint64_t ACPIC(const void *B, uint32_t O){return (uint64_t)ACPIRd8(B, O);}

static bool ACPIChecksumOK(const void *T, uint32_t Length){
	uint8_t Sum = 0;
	for(uint32_t cc = 0; cc < Length; ++cc){Sum = (uint8_t)(Sum + ACPIRd8(T, cc));}
	return Sum == 0;
}
static bool ACPISigIs(const void *H, const char S[4]){
	return (ACPIRd8(H, 0) == (uint8_t)S[0]) && (ACPIRd8(H, 1) == (uint8_t)S[1]) && 
		(ACPIRd8(H, 2) == (uint8_t)S[2]) && (ACPIRd8(H, 3) == (uint8_t)S[3]);
}

static const char *ACPIPolarity(uint16_t F){
	switch(F & 0x3){case 0x1: return "active-high";	case 0x3: return "active-low";	default: return "bus-default";}}
static const char *ACPITrigger(uint16_t F){
	switch((F >> 2) & 0x3){case 0x1: return "edge";	case 0x3: return "level";	default: return "bus-default";}}

static void ACPIPrintHeader(const void *H, uint32_t Length){
	_DebugPrintf("{%c%c%c%c, Length: %z, Rev: %z, Checksum: %s, OEM: [%c%c%c%c%c%c], Table: [%c%c%c%c%c%c%c%c], OEMRev: %z, Creator: [%c%c%c%c], CreatorRev: %z}", 
		ACPIC(H, 0), ACPIC(H, 1), ACPIC(H, 2), ACPIC(H, 3), (uint64_t)Length, (uint64_t)ACPIRd8(H, 8), ACPIChecksumOK(H, Length)? "ok": "BAD", 
		ACPIC(H, 10), ACPIC(H, 11), ACPIC(H, 12), ACPIC(H, 13), ACPIC(H, 14), ACPIC(H, 15), 
		ACPIC(H, 16), ACPIC(H, 17), ACPIC(H, 18), ACPIC(H, 19), ACPIC(H, 20), ACPIC(H, 21), ACPIC(H, 22), ACPIC(H, 23), 
		(uint64_t)ACPIRd32(H, 24), ACPIC(H, 28), ACPIC(H, 29), ACPIC(H, 30), ACPIC(H, 31), (uint64_t)ACPIRd32(H, 32));
}

//	MADT ("APIC"): +36 LocalAPICAddress(4), +40 Flags(4), +44 records[]
static void ACPIPrintMADT(const void *H, uint32_t Length){
	if(Length < 44){return;}
	const uint32_t Flags = ACPIRd32(H, 40);
	_DebugPrintf("\n\t\tLocalAPIC: 0x%0z, Flags: 0x%0z%s", (uint64_t)ACPIRd32(H, 36), (uint64_t)Flags, (Flags & 0x1)? " (dual 8259 present)": "");
	uint32_t Off = 44;
	while((Off + 2) <= Length){
		const uint8_t Type = ACPIRd8(H, Off), Len = ACPIRd8(H, Off + 1);
		if((Len < 2) || ((Off + Len) > Length)){_DebugPrintf("\n\t\t\t[malformed record at +%z]", (uint64_t)Off);	break;}
		switch(Type){
			case 0x0:	{	//	Processor Local APIC: UID(+2), APIC ID(+3), Flags(+4,u32)
				if(Len >= 8){_DebugPrintf("\n\t\t\tProcessorLocalAPIC\t{UID: %z, APICID: %z, Flags: 0x%0z%s}", (uint64_t)ACPIRd8(H, Off + 2), (uint64_t)ACPIRd8(H, Off + 3), 
					(uint64_t)ACPIRd32(H, Off + 4), (ACPIRd32(H, Off + 4) & 0x1)? " enabled": ((ACPIRd32(H, Off + 4) & 0x2)? " online-capable": " disabled"));}
				break;
			}
			case 0x1:	{	//	IOAPIC: ID(+2), Address(+4,u32), GSI Base(+8,u32)
				if(Len >= 12){_DebugPrintf("\n\t\t\tIOAPIC\t\t\t{ID: %z, Address: 0x%0z, GSIBase: %z}", (uint64_t)ACPIRd8(H, Off + 2), (uint64_t)ACPIRd32(H, Off + 4), (uint64_t)ACPIRd32(H, Off + 8));}
				break;
			}
			case 0x2:	{	//	Interrupt Source Override: Bus(+2), Source IRQ(+3), GSI(+4,u32), Flags(+8,u16)
				if(Len >= 10){const uint16_t F = ACPIRd16(H, Off + 8);
					_DebugPrintf("\n\t\t\tIntSourceOverride\t{Bus: %z, IRQ: %z -> GSI: %z, %s, %s}", (uint64_t)ACPIRd8(H, Off + 2), (uint64_t)ACPIRd8(H, Off + 3), 
						(uint64_t)ACPIRd32(H, Off + 4), ACPIPolarity(F), ACPITrigger(F));}
				break;
			}
			case 0x3:	{	//	NMI Source: Flags(+2,u16), GSI(+4,u32)
				if(Len >= 8){_DebugPrintf("\n\t\t\tNMISource\t\t{GSI: %z, Flags: 0x%0z}", (uint64_t)ACPIRd32(H, Off + 4), (uint64_t)ACPIRd16(H, Off + 2));}
				break;
			}
			case 0x4:	{	//	Local APIC NMI: UID(+2), Flags(+3,u16), LINT(+5)
				if(Len >= 6){_DebugPrintf("\n\t\t\tLocalAPICNMI\t\t{UID: 0x%0z, LINT: %z, Flags: 0x%0z}", (uint64_t)ACPIRd8(H, Off + 2), (uint64_t)ACPIRd8(H, Off + 5), (uint64_t)ACPIRd16(H, Off + 3));}
				break;
			}
			case 0x5:	{	//	Local APIC Address Override: Address(+4,u64)
				if(Len >= 12){_DebugPrintf("\n\t\t\tLocalAPICAddrOverride\t{Address: 0x%0z}", ACPIRd64(H, Off + 4));}
				break;
			}
			case 0x9:	{	//	Processor Local x2APIC: x2APIC ID(+4), Flags(+8), UID(+12)
				if(Len >= 16){_DebugPrintf("\n\t\t\tProcessorLocalx2APIC\t{x2APICID: %z, UID: %z, Flags: 0x%0z}", (uint64_t)ACPIRd32(H, Off + 4), (uint64_t)ACPIRd32(H, Off + 12), (uint64_t)ACPIRd32(H, Off + 8));}
				break;
			}
			default:	{_DebugPrintf("\n\t\t\t[Type: %z, Length: %z]", (uint64_t)Type, (uint64_t)Len);	break;}
		}
		Off += Len;
	}
}

//	MCFG: +36 Reserved(8), +44 allocations[16 bytes each]: Base(u64), Segment(u16), StartBus(u8), EndBus(u8), Reserved(4)
//	ECAM address of a function = Base + (((Bus - StartBus) << 20) | (Device << 15) | (Function << 12))
static void ACPIPrintMCFG(const void *H, uint32_t Length){
	if(Length < 44){return;}
	const uint32_t N = (Length - 44) / 16;
	_DebugPrintf("\n\t\t%z ECAM region(s)", (uint64_t)N);
	for(uint32_t cc = 0; cc < N; ++cc){
		const uint32_t O = 44 + (cc * 16);
		_DebugPrintf("\n\t\t\t[%z]\t{Base: 0x%0z, Segment: %z, Buses: %z-%z}", (uint64_t)cc, ACPIRd64(H, O), (uint64_t)ACPIRd16(H, O + 8), (uint64_t)ACPIRd8(H, O + 10), (uint64_t)ACPIRd8(H, O + 11));
	}
}

//	HPET: +36 EventTimerBlockID(4), +40 GAS{space(1), width(1), offset(1), access(1), address(8)}, +52 HPETNumber(1), +53 MinClockTick(2), +55 PageProtection(1)
static void ACPIPrintHPET(const void *H, uint32_t Length){
	if(Length < 56){return;}
	const uint32_t ID = ACPIRd32(H, 36);
	_DebugPrintf("\n\t\t{Address: 0x%0z (space %z), Number: %z, Comparators: %z, 64-bit counter: %z, LegacyReplacement: %z, MinTick: %z, PageProtection: %z}", 
		ACPIRd64(H, 44), (uint64_t)ACPIRd8(H, 40), (uint64_t)ACPIRd8(H, 52), (uint64_t)(((ID >> 8) & 0x1F) + 1), (uint64_t)((ID >> 13) & 0x1), (uint64_t)((ID >> 15) & 0x1), 
		(uint64_t)ACPIRd16(H, 53), (uint64_t)ACPIRd8(H, 55));
}

//	FADT ("FACP"). Offsets from ACPI 6.x. Later fields are only read when the table is long enough.
static void ACPIPrintFADT(const void *H, uint32_t Length){
	if(Length < 116){return;}
	const uint32_t Flags = ACPIRd32(H, 112);
	const uint16_t Boot = ACPIRd16(H, 109);
	_DebugPrintf("\n\t\t{FACS: 0x%0z, DSDT: 0x%0z, SCI IRQ: %z, SMI port: 0x%0z, PM1a CNT: 0x%0z, PM timer: 0x%0z (len %z, %s), Flags: 0x%0z%s}", 
		(uint64_t)ACPIRd32(H, 36), (uint64_t)ACPIRd32(H, 40), (uint64_t)ACPIRd16(H, 46), (uint64_t)ACPIRd32(H, 48), (uint64_t)ACPIRd32(H, 64), 
		(uint64_t)ACPIRd32(H, 76), (uint64_t)ACPIRd8(H, 91), (Flags & (1U << 8))? "32-bit": "24-bit", (uint64_t)Flags, (Flags & (1U << 20))? " HW-reduced": "");
	_DebugPrintf("\n\t\tIAPC_BOOT_ARCH 0x%0z\t{LegacyDevices: %z, 8042: %z, NoVGA: %z, NoMSI: %z, NoPCIeASPM: %z, NoCMOSRTC: %z}", (uint64_t)Boot, 
		(uint64_t)(Boot & 1), (uint64_t)((Boot >> 1) & 1), (uint64_t)((Boot >> 2) & 1), (uint64_t)((Boot >> 3) & 1), (uint64_t)((Boot >> 4) & 1), (uint64_t)((Boot >> 5) & 1));
	if(Length >= 148){_DebugPrintf("\n\t\tX_FACS: 0x%0z, X_DSDT: 0x%0z", ACPIRd64(H, 132), ACPIRd64(H, 140));}
}

//	SRAT: +36 Reserved(4), +40 Reserved(8), +48 affinity structures[]
static void ACPIPrintSRAT(const void *H, uint32_t Length){
	if(Length < 48){return;}
	uint32_t Off = 48;
	while((Off + 2) <= Length){
		const uint8_t Type = ACPIRd8(H, Off), Len = ACPIRd8(H, Off + 1);
		if((Len < 2) || ((Off + Len) > Length)){_DebugPrintf("\n\t\t[malformed record at +%z]", (uint64_t)Off);	break;}
		switch(Type){
			case 0x0:	{	//	Processor Local APIC/SAPIC: Domain[7:0](+2), APIC ID(+3), Flags(+4,u32), Domain[31:8](+9,3 bytes)
				if(Len >= 16){const uint32_t Domain = ACPIRd8(H, Off + 2) | ((uint32_t)ACPIRd8(H, Off + 9) << 8) | ((uint32_t)ACPIRd8(H, Off + 10) << 16) | ((uint32_t)ACPIRd8(H, Off + 11) << 24);
					_DebugPrintf("\n\t\t\tProcessorAffinity\t{APICID: %z, Domain: %z, Flags: 0x%0z}", (uint64_t)ACPIRd8(H, Off + 3), (uint64_t)Domain, (uint64_t)ACPIRd32(H, Off + 4));}
				break;
			}
			case 0x1:	{	//	Memory Affinity: Domain(+2,u32), Base(+8,u64), Length(+16,u64), Flags(+28,u32)
				if(Len >= 40){_DebugPrintf("\n\t\t\tMemoryAffinity\t\t{Domain: %z, Base: 0x%0z, Length: 0x%0z, Flags: 0x%0z}", (uint64_t)ACPIRd32(H, Off + 2), ACPIRd64(H, Off + 8), ACPIRd64(H, Off + 16), (uint64_t)ACPIRd32(H, Off + 28));}
				break;
			}
			case 0x2:	{	//	Processor Local x2APIC: Domain(+4), x2APIC ID(+8), Flags(+12)
				if(Len >= 24){_DebugPrintf("\n\t\t\tx2APICAffinity\t\t{x2APICID: %z, Domain: %z, Flags: 0x%0z}", (uint64_t)ACPIRd32(H, Off + 8), (uint64_t)ACPIRd32(H, Off + 4), (uint64_t)ACPIRd32(H, Off + 12));}
				break;
			}
			default:	{_DebugPrintf("\n\t\t\t[Type: %z, Length: %z]", (uint64_t)Type, (uint64_t)Len);	break;}
		}
		Off += Len;
	}
}

//	BGRT: +36 Version(2), +38 Status(1), +39 ImageType(1), +40 ImageAddress(8), +48 X(4), +52 Y(4)
static void ACPIPrintBGRT(const void *H, uint32_t Length){
	if(Length < 56){return;}
	_DebugPrintf("\n\t\t{Version: %z, Status: 0x%0z, ImageType: %z, Image: 0x%0z, Offset: (%z, %z)}", (uint64_t)ACPIRd16(H, 36), (uint64_t)ACPIRd8(H, 38), 
		(uint64_t)ACPIRd8(H, 39), ACPIRd64(H, 40), (uint64_t)ACPIRd32(H, 48), (uint64_t)ACPIRd32(H, 52));
}

void PrintACPIEntry(const ACPIStdHeader_t *ASH){
	const void *H = ASH;
	if(!H){_DebugPrintf(" <NULL pointer>");	return;}
	const uint32_t Length = ACPIRd32(H, 4);
	if((Length < ACPIHeaderSize) || (Length > ACPIMaxTableLength)){_DebugPrintf(" <implausible length %z at 0x%0z>", (uint64_t)Length, (uint64_t)(uintptr_t)H);	return;}
	ACPIPrintHeader(H, Length);
	if(ACPISigIs(H, "APIC")){ACPIPrintMADT(H, Length);}
	else if(ACPISigIs(H, "MCFG")){ACPIPrintMCFG(H, Length);}
	else if(ACPISigIs(H, "HPET")){ACPIPrintHPET(H, Length);}
	else if(ACPISigIs(H, "FACP")){ACPIPrintFADT(H, Length);}
	else if(ACPISigIs(H, "SRAT")){ACPIPrintSRAT(H, Length);}
	else if(ACPISigIs(H, "BGRT")){ACPIPrintBGRT(H, Length);}
	else if(ACPISigIs(H, "DSDT") || ACPISigIs(H, "SSDT")){_DebugPrintf("\n\t\tAML: %z bytes (needs an AML interpreter)", (uint64_t)(Length - ACPIHeaderSize));}
}

//	RSDP v0: Signature(+0,8), Checksum(+8), OEMID(+9,6), Revision(+15), RSDT(+16,u32)
//	RSDP v2: Length(+20,u32), XSDT(+24,u64), ExtChecksum(+32), Reserved(+33,3)
void PrintACPI(void *ACPIBase){
	const uint8_t *R = (const uint8_t *)ACPIBase;
	if(!R){_DebugPrintf("\nPrintACPI: NULL RSDP");	return;}
	const uint8_t Revision = ACPIRd8(R, 15);
	const bool HasXSDP = Revision >= 2;
	const uint32_t XSDPLength = HasXSDP? ACPIRd32(R, 20): 0;
	const uint64_t XSDT = HasXSDP? ACPIRd64(R, 24): 0;
	_DebugPrintf("\nRSDP @0x%0z:\t{Signature: [%c%c%c%c%c%c%c%c], Checksum: %s, OEM: [%c%c%c%c%c%c], Revision: %z, RSDT: 0x%0z}", (uint64_t)(uintptr_t)R, 
		ACPIC(R, 0), ACPIC(R, 1), ACPIC(R, 2), ACPIC(R, 3), ACPIC(R, 4), ACPIC(R, 5), ACPIC(R, 6), ACPIC(R, 7), ACPIChecksumOK(R, 20)? "ok": "BAD", 
		ACPIC(R, 9), ACPIC(R, 10), ACPIC(R, 11), ACPIC(R, 12), ACPIC(R, 13), ACPIC(R, 14), (uint64_t)Revision, (uint64_t)ACPIRd32(R, 16));
	if(HasXSDP){_DebugPrintf("\n\tXSDP:\t{Length: %z, XSDT: 0x%0z, ExtChecksum: %s}", (uint64_t)XSDPLength, XSDT, 
		((XSDPLength >= 36) && (XSDPLength <= 4096) && ACPIChecksumOK(R, XSDPLength))? "ok": "BAD");}

	//	The XSDT must be used when present (entries are 64-bit); otherwise the RSDT (entries are 32-bit).
	const bool UseXSDT = HasXSDP && XSDT;
	const uint64_t RootAddress = UseXSDT? XSDT: (uint64_t)ACPIRd32(R, 16);
	const uint32_t EntrySize = UseXSDT? 8: 4;
	const void *Root = (const void *)(uintptr_t)RootAddress;	//	Assumes identity mapping
	if(!Root){_DebugPrintf("\nPrintACPI: no root table");	return;}
	const uint32_t RootLength = ACPIRd32(Root, 4);
	_DebugPrintf("\n%s @0x%0z:\t", UseXSDT? "XSDT": "RSDT", RootAddress);
	if((RootLength < ACPIHeaderSize) || (RootLength > ACPIMaxTableLength) || !(ACPISigIs(Root, UseXSDT? "XSDT": "RSDT"))){
		_DebugPrintf("invalid root table (length %z)", (uint64_t)RootLength);	return;
	}
	ACPIPrintHeader(Root, RootLength);
	uint32_t Count = (RootLength - ACPIHeaderSize) / EntrySize;	//	RSDT: / 4, XSDT: / 8
	if(Count > ACPIMaxRootEntries){Count = ACPIMaxRootEntries;}
	_DebugPrintf("\n\t%z entr%s (%z-byte pointers)", (uint64_t)Count, (Count == 1)? "y": "ies", (uint64_t)EntrySize);

	bool SawMCFG = false;
	for(uint32_t cc = 0; cc < Count; ++cc){
		const uint32_t O = ACPIHeaderSize + (cc * EntrySize);
		const uint64_t Address = UseXSDT? ACPIRd64(Root, O): (uint64_t)ACPIRd32(Root, O);
		_DebugPrintf("\n\t[%z] @0x%0z\t", (uint64_t)cc, Address);
		if(!Address){_DebugPrintf("<NULL entry>");	continue;}
		const ACPIStdHeader_t *Table = (const ACPIStdHeader_t *)(uintptr_t)Address;
		if(ACPISigIs(Table, "MCFG")){SawMCFG = true;}
		PrintACPIEntry(Table);
	}
	if(!SawMCFG){_DebugPrintf("\nNo MCFG table: no PCIe ECAM. Use legacy PCI config access (ports 0xCF8/0xCFC) to enumerate devices.");}
}

uint64_t RSDP_FADT_ReadGenericAddressValue(RSDT_FADT_GenericAddress_t GA){
	switch(GA.AddressSpaceID){
		case RSDT_SystemMemorySpace:	{
			switch(GA.RegisterAccessSize){
				case RSDT_ByteAccess:	{
					volatile uint8_t v = *(volatile uint8_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_WordAccess:	{
					volatile uint16_t v = *(volatile uint16_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_DWordAccess:	{
					volatile uint32_t v = *(volatile uint32_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_QWordAccess:	{
					volatile uint64_t v = *(volatile uint64_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} 
			}
			return InvalidPointer64;
		} case RSDT_SystemIOSpace:	{
			switch(GA.RegisterAccessSize){
				case RSDT_ByteAccess:	{
					volatile uint8_t v = __inb(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_WordAccess:	{
					volatile uint16_t v = __inw(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_DWordAccess:	{
					volatile uint32_t v = __inl(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case RSDT_QWordAccess:	{break;} 
			}
			return InvalidPointer64;
		} case RSDT_PCIConfigurationSpace:	{
			uint32_t v = 0;
			_PCIReadVOIDPTR(NULL, 0, GA.BaseAddress, &v, 1);
			return v;
		}
	}
	return InvalidPointer64;
}
void RSDP_FADT_WriteGenericAddressValue(RSDT_FADT_GenericAddress_t GA, uint64_t val){
	uint64_t v = RSDP_FADT_ReadGenericAddressValue(GA);
	val <<= GA.RegisterBitOffset;
	val &= BitMask(GA.RegisterBitOffset % 8) | (BitMaskH(GA.RegisterBitWidth) << GA.RegisterBitOffset);
	void *Base = (void *)((GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8));
	switch(GA.AddressSpaceID){
		case RSDT_SystemMemorySpace:	{
			switch(GA.RegisterAccessSize){
				case RSDT_ByteAccess:	{((volatile uint8_t *)Base)[0] = (uint8_t)(v | val);	return;} 
				case RSDT_WordAccess:	{((volatile uint16_t *)Base)[0] = (uint16_t)(v | val);	return;} 
				case RSDT_DWordAccess:	{((volatile uint32_t *)Base)[0] = (uint32_t)(v | val);	return;} 
				case RSDT_QWordAccess:	{((volatile uint64_t *)Base)[0] = (uint64_t)(v | val);	return;} 
			}
			return;
		} case RSDT_SystemIOSpace:	{
			switch(GA.RegisterAccessSize){
				case RSDT_ByteAccess:	{__outb(GA.BaseAddress, v | val);	return;} 
				case RSDT_WordAccess:	{__outw(GA.BaseAddress, v | val);	return;} 
				case RSDT_DWordAccess:	{__outl(GA.BaseAddress, v | val);	return;} 
				case RSDT_QWordAccess:	{return;} 
			}
			return;
		} case RSDT_PCIConfigurationSpace:	{
			uint32_t v = 0;
			_PCIReadVOIDPTR(NULL, 0, GA.BaseAddress + (GA.RegisterBitOffset / 8), &v, 1);
			v |= val;	_PCIWriteVOIDPTR(NULL, 0, GA.BaseAddress + (GA.RegisterBitOffset / 8), &v, 1);
			return;
		}
	}
	return;
}

uint64_t XSDP_FADT_ReadGenericAddressValue(XSDT_FADT_GenericAddress_t GA){
	switch(GA.AddressSpaceID){
		case XSDT_SystemMemorySpace:	{
			switch(GA.RegisterAccessSize){
				case XSDT_ByteAccess:	{
					volatile uint8_t v = *(volatile uint8_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_WordAccess:	{
					volatile uint16_t v = *(volatile uint16_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_DWordAccess:	{
					volatile uint32_t v = *(volatile uint32_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_QWordAccess:	{
					volatile uint64_t v = *(volatile uint64_t *)(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} 
			}
			return InvalidPointer64;
		} case XSDT_SystemIOSpace:	{
			switch(GA.RegisterAccessSize){
				case XSDT_ByteAccess:	{
					volatile uint8_t v = __inb(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_WordAccess:	{
					volatile uint16_t v = __inw(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_DWordAccess:	{
					volatile uint32_t v = __inl(GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8);
					return v & BitMask(GA.RegisterBitWidth);
				} case XSDT_QWordAccess:	{break;} 
			}
			return InvalidPointer64;
		} case XSDT_PCIConfigurationSpace:	{
			uint32_t v = 0;
			_PCIReadVOIDPTR(NULL, 0, GA.BaseAddress + (GA.RegisterBitOffset / 8), &v, 1);
			return v;
		}
	}
	return InvalidPointer64;
}
void XSDP_FADT_WriteGenericAddressValue(XSDT_FADT_GenericAddress_t GA, uint64_t val){
	uint64_t v = XSDP_FADT_ReadGenericAddressValue(GA);
	val <<= GA.RegisterBitOffset;
	val &= BitMask(GA.RegisterBitOffset % 8) | (BitMaskH(GA.RegisterBitWidth) << GA.RegisterBitOffset);
	void *Base = (void *)((GA.BaseAddress + (GA.RegisterBitOffset / 8)) >> (GA.RegisterBitOffset % 8));
	switch(GA.AddressSpaceID){
		case XSDT_SystemMemorySpace:	{
			switch(GA.RegisterAccessSize){
				case XSDT_ByteAccess:	{((volatile uint8_t *)Base)[0] = (uint8_t)(v | val);	return;} 
				case XSDT_WordAccess:	{((volatile uint16_t *)Base)[0] = (uint16_t)(v | val);	return;} 
				case XSDT_DWordAccess:	{((volatile uint32_t *)Base)[0] = (uint32_t)(v | val);	return;} 
				case XSDT_QWordAccess:	{((volatile uint64_t *)Base)[0] = (uint64_t)(v | val);	return;} 
			}
			return;
		} case XSDT_SystemIOSpace:	{
			switch(GA.RegisterAccessSize){
				case XSDT_ByteAccess:	{__outb(GA.BaseAddress, v | val);	return;} 
				case XSDT_WordAccess:	{__outw(GA.BaseAddress, v | val);	return;} 
				case XSDT_DWordAccess:	{__outl(GA.BaseAddress, v | val);	return;} 
				case XSDT_QWordAccess:	{return;} 
			}
			return;
		} case XSDT_PCIConfigurationSpace:	{
			uint32_t v = 0;
			_PCIReadVOIDPTR(NULL, 0, GA.BaseAddress + (GA.RegisterBitOffset / 8), &v, 1);
			v |= val;	_PCIWriteVOIDPTR(NULL, 0, GA.BaseAddress + (GA.RegisterBitOffset / 8), &v, 1);
			return;
		}
	}
	return;
}