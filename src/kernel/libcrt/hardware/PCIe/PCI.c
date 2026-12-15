#include "PCIe.h"
#include "kernel/libcrt/ACPI/ACPI.h"
#include "kernel/libcrt/hardware/IO/IO.h"

#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

static __linkersection(.bss) PCIeAddress_t	eLA;
static __linkersection(.bss) PCILegacyAddress_t LA;
uint64_t __noinline PCIeBSFO(uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset){
	GatedExecution(Mtx, {
		eLA = (PCIeAddress_t){.Bus = bus, .Slot = slot, .Function = func, .Offset = offset};
		LA = (PCILegacyAddress_t){.Bus = bus, .Slot = slot, .Function = func, .Register = offset};
		GatedReturn(Mtx, IsPCIe()? eLA.Address: LA.Address);
	});
}
void *__noinline PCIeU64(uint64_t address){
	GatedExecution(Mtx, {
		eLA = (PCIeAddress_t){.Address = address};	LA = (PCILegacyAddress_t){.Address = address};
		GatedReturn(Mtx, (IsPCIe()? (void *)&eLA: (void *)&LA));
	});
}

uint8_t PCIMSIMessageCount(uint8_t val){
	switch(val){
		case 0b000:	{return 1;}
		case 0b001:	{return 2;}
		case 0b010:	{return 4;}
		case 0b011:	{return 8;}
		case 0b100:	{return 16;}
		case 0b101:	{return 32;}
	}
	return 0;
}
uint8_t PCIMSIMessageVal(uint8_t cnt){
	switch(cnt){
		case 1:	{return 0b000;}
		case 2:	{return 0b001;}
		case 4:	{return 0b010;}
		case 8:	{return 0b011;}
		case 16:{return 0b100;}
		case 32:{return 0b101;}
	}
	return 0;
}

static __linkersection(.bss) uint64_t Count;
static __linkersection(.bss) XSDT_MCFGConfigurationEntry_t Bases[UINT8_MAX + 1];
void MapPCIeTable(void *acpibase){
	void *Table = SearchACPITable("MCFG", acpibase);
	if(Table){
		if(((ACPIStdHeader_t *)Table)->Revision >= XSDPRevision){
			XSDT_MCFG_t *_MCFG = (XSDT_MCFG_t *)Table;
			_DebugPrintf("\nMCFG has %z Entries", (_MCFG->Header.Length - sizeof(XSDT_MCFG_t)) / sizeof(XSDT_MCFGConfigurationEntry_t));
			for(uint64_t cc = 0; cc < ((_MCFG->Header.Length - sizeof(XSDT_MCFG_t)) / sizeof(XSDT_MCFGConfigurationEntry_t)); ++cc){
				XSDT_MCFGConfigurationEntry_t *E = _MCFG->Table + cc;
				_DebugPrintf("\n[%z]:\t{B: 0x%0z, Seg: %z, Bus: [%z-%z]}", cc, (uint64_t)E->ConfigurationBaseAddress, (uint64_t)E->SegmentGroup, (uint64_t)E->StartingBus, (uint64_t)E->EndingBus);
				Bases[Count] = (XSDT_MCFGConfigurationEntry_t){
					.ConfigurationBaseAddress = (uint64_t)AllocNonMapped((void *)E->ConfigurationBaseAddress, PCIMaxFunctions * PCIMaxSlots * ((E->EndingBus - E->StartingBus) + 1), 
						ReadWritable | GlobalEnable | PageLevelWriteThroughEnable, 0x00), .EndingBus = E->EndingBus, .SegmentGroup = E->SegmentGroup, .StartingBus = E->StartingBus};	Count++;}
		}else{
			RSDT_MCFG_t *_MCFG = (RSDT_MCFG_t *)Table;
			_DebugPrintf("\nMCFG has %z Entries", (_MCFG->Header.Length - sizeof(RSDT_MCFG_t)) / sizeof(RSDT_MCFGConfigurationEntry_t));
			for(uint64_t cc = 0; cc < ((_MCFG->Header.Length - sizeof(RSDT_MCFG_t)) / sizeof(RSDT_MCFGConfigurationEntry_t)); ++cc){
				RSDT_MCFGConfigurationEntry_t *E = _MCFG->Table + cc;
				_DebugPrintf("\n[%z]:\t{B: 0x%0z, Seg: %z, Bus: [%z-%z]}", cc, (uint64_t)E->ConfigurationBaseAddress, (uint64_t)E->SegmentGroup, (uint64_t)E->StartingBus, (uint64_t)E->EndingBus);
				Bases[Count] = (XSDT_MCFGConfigurationEntry_t){
					.ConfigurationBaseAddress = (uint64_t)AllocNonMapped((void *)E->ConfigurationBaseAddress, PCIMaxFunctions * PCIMaxSlots * ((E->EndingBus - E->StartingBus) + 1), 
						ReadWritable | GlobalEnable | PageLevelWriteThroughEnable, 0x00), .EndingBus = E->EndingBus, .SegmentGroup = E->SegmentGroup, .StartingBus = E->StartingBus};	Count++;}
		}
	}else{_DebugPrintf("\nNo MCFG");}
}

bool __noinline IsPCIe(void){return (Count != 0);}

bool PCIePCIGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func, void **base){
	bool out = true;
	if(IsPCIe()){*base = PCIeGetDevice(DS, n, bus, slot, func);}
	if(!*base){
		out = PCIGetDevice(DS, n, bus, slot, func);
		PCIReadVOIDPTR(DS, n, *bus, *slot, *func, 0, *base, sizeof(PCIDevice_t) / 4);
	}else{*bus = 0;	*slot = 0;	*func = 0;}
	return out;
}

static __linkersection(.bss) PCIDeviceID_t TypeCache[64];
static __linkersection(.bss) PCIeAddress_t AdrCache[64];
static __linkersection(.bss) void *PtrCache[64];
static __linkersection(.bss) uint32_t CacheCtr;
void *PCIeGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func){
	if(Count == UINT8_MAX || !DS || !IsPCIe()){return NULL;}
	for(uint32_t cc = 0; cc < CacheCtr; ++cc){if(CmpDID(TypeCache[cc], *DS)){
		if(n){n--;}else{*bus = AdrCache[cc].Bus;	*slot = AdrCache[cc].Slot;	*func = AdrCache[cc].Function;	return PtrCache[cc];}}}
	for(uint64_t cc = 0; cc <= Count; ++cc){
		const uint64_t _slot = Bases[cc].SegmentGroup;
		const void *_Base = (void *)Bases[cc].ConfigurationBaseAddress;
		if(!_Base){continue;}else{
			for(*bus = Bases[cc].StartingBus; *bus <= Bases[cc].EndingBus; ++*bus){
				for(*slot = _slot; *slot < PCIMaxSlots; ++(*slot)){
					const uint16_t max = ((PCIDevice_t *)(_Base + PCIeBSFO(*bus, *slot, 0, 0)))->HeaderType.MultipleFunctions? PCIMaxFunctions: 1;
					for(*func = 0; *func < max; ++(*func)){
						const uint64_t _bfso = PCIeBSFO(*bus, *slot, *func, 0);
						const PCIDevice_t ID = *(PCIDevice_t *)(_Base + _bfso);
						const PCIDeviceID_t _DS = ID.DeviceSpec;
						if(ID.VendorID == UINT16_MAX){if(*func == 0){break;}else{continue;}}
						// if(ID.HeaderType.Type != PCIGeneralDevice){_DebugPrintf("\nPCI-%s Bridge", ID.HeaderType.Type == PCItoPCIBridge? "PCI": "Cardbus");}
						if(CmpDID(_DS, *DS)){
							_DebugPrintf("\n{%z:%z:%z:0}:\t{VID: %z, DID: %z, Cmd: 0b%2z, Sts: 0b%2z, DS: {RID: %z, PIF: %z, SC: %z, CC: %z} CLS: %z, LT: %z, HT: {T: %z, MF: %z}, BIST: 0b%2z}\0", 
								(uint64_t)*bus, (uint64_t)*slot, (uint64_t)*func, (uint64_t)ID.VendorID, (uint64_t)ID.DeviceID, (uint64_t)*(uint16_t *)&ID.Command, (uint64_t)*(uint16_t *)&ID.Status, 
								(uint64_t)_DS.RevisionID, (uint64_t)_DS.ProgIF, (uint64_t)_DS.SubClass, (uint64_t)_DS.ClassCode, (uint64_t)ID.CacheLineSize, (uint64_t)ID.LatencyTimer, 
								(uint64_t)ID.HeaderType.Type, (uint64_t)ID.HeaderType.MultipleFunctions, (uint64_t)*(uint8_t *)&ID.BIST);
							if(max != 1){_DebugPrintf("\tMulti-Function Device");}else{_DebugPrintf("\tSingle-Function Device");}
							if(n){n--;}else{AdrCache[CacheCtr] = (PCIeAddress_t){.Bus = *bus, .Slot = *slot, .Function = *func};
								TypeCache[CacheCtr] = *DS;	PtrCache[CacheCtr] = (void *)(_Base + _bfso);	CacheCtr++;	return (void *)(_Base + _bfso);}
						}
					}
				}
			}
		}
	}
	return NULL;
}

static __linkersection(.bss) bool SearchingDevice;
bool PCIGetDevice(const PCIDeviceID_t *DS, uint32_t n, uint16_t *bus, uint16_t *slot, uint16_t *func){
	for(*bus = 0; *bus < PCIMaxBuses; ++(*bus)){
		for(*slot = 0; *slot < PCIMaxSlots; ++(*slot)){
			for(*func = 0; *func < PCIMaxFunctions; ++(*func)){
				PCIDeviceID_t D0 = {0};
				SearchingDevice = true;
				PCIReadVOIDPTR(NULL, 0, *bus, *slot, *func, __offsetof(PCIDevice_t, DeviceSpec), (uint32_t *)&D0, 1);
				if(CmpDID(D0, *DS)){if(n){n--;}else{
					_DebugPrintf("\nPCI Device:\t{%z:%z:%z:0}", (uint64_t)*bus, (uint64_t)*slot, (uint64_t)*func);	SearchingDevice = false;	return true;}}
			}
		}
	}
	SearchingDevice = false;
	return false;
}

bool PCIReadVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint32_t bus, uint32_t slot, uint32_t func, uint32_t offs, void *out, uint32_t dwords){
	if((offs % sizeof(uint32_t)) != 0){return false;}
	return _PCIReadVOIDPTR(DS, n, PCIeBSFO(bus, slot, func, offs), out, dwords);
}
bool _PCIReadVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint64_t adr, void *out, uint32_t dwords){
	uint16_t bus, slot, func;	void *Bse = DS? PCIeGetDevice(DS, n, &bus, &slot, &func): NULL;
	uint64_t ofs = adr > (uint64_t)MapPhysical(Bse)? (adr - (uint64_t)MapPhysical(Bse)): adr;
	// if(!SearchingDevice){_DebugPrintf("\nVPTR Read:\t0x%0z, %z", adr, ofs);}
	if(Bse){for(uint64_t cc = 0; cc < dwords; ++cc){((uint32_t *)out)[cc] = ((uint32_t *)(Bse + ofs))[cc];}}else{if(IsPCIe()){memset(out, UINT8_MAX, dwords * sizeof(uint32_t));	return false;}
		for(uint64_t cc = 0; cc < dwords; ++cc){__outl(PCIConfigAddress, PCIEnableBit | (adr + (cc * 4)));	((uint32_t *)out)[cc] = __inl(PCIDataAddress);}
	}
	return true;
}

bool PCIWriteVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint32_t bus, uint32_t slot, uint32_t func, uint32_t offs, void *in, uint32_t dwords){
	if((offs % sizeof(uint32_t)) != 0){return false;}
	return _PCIWriteVOIDPTR(DS, n, PCIeBSFO(bus, slot, func, offs), in, dwords);
}
bool _PCIWriteVOIDPTR(const PCIDeviceID_t *DS, uint32_t n, uint64_t adr, void *in, uint32_t dwords){
	uint16_t bus, slot, func;	void *Bse = DS? PCIeGetDevice(DS, n, &bus, &slot, &func): NULL;
	uint64_t ofs = adr > (uint64_t)MapPhysical(Bse)? (adr - (uint64_t)MapPhysical(Bse)): adr;
	// if(!SearchingDevice){_DebugPrintf("\nVPTR Write:\t0x%0z", adr, ofs);}
	if(Bse){for(uint64_t cc = 0; cc < dwords; ++cc){((uint32_t *)(Bse + ofs))[cc] = ((uint32_t *)in)[cc];}}else{if(IsPCIe()){return false;}
		for(uint64_t cc = 0; cc < dwords; ++cc){__outl(PCIConfigAddress, PCIEnableBit | (adr + (cc * 4)));	__outl(PCIDataAddress, ((uint32_t *)in)[cc]);}
	}
	return true;
}

uint64_t _PCIReadBAR(const PCIDeviceID_t *DS, bool *Prefetchable, bool *MS, uint32_t n, uint64_t adr){
	BAR_r br = {0};
	uint64_t out = 0;
	bool wasMemorySpaceSet = false, wasIOSpaceSet = false;
	{PCIDevice_t D = {0};	_PCIReadVOIDPTR(DS, n, adr & BitMaskH(IsPCIe()? 12: 8), (void *)&D, sizeof(PCIDevice_t) / 4);
		wasMemorySpaceSet = D.Command.MemorySpace;	wasIOSpaceSet = D.Command.IOSpace;
		D.Command.MemorySpace = false;	D.Command.IOSpace = false;	_PCIWriteVOIDPTR(DS, n, adr & ~0xFFFULL, (void *)&D, sizeof(PCIDevice_t) / 4);}
	if(Prefetchable){*Prefetchable = false;}
	_PCIReadVOIDPTR(DS, n, adr, (void *)&br, 1);
	if(MS){*MS = true;}
	if(br.IOBAR.IsIOSpace){_DebugPrintf("\nIO BAR:");	out = (br.IOBAR._4ByteAlignedSystemPort << 2) & UINT32_MAX;	if(MS){*MS = false;}}else{
		_DebugPrintf("\nMS BAR:\t");
		out = (uint64_t)(((uint32_t)br.MSBAR._16ByteAlignedAddress << 4) & UINT32_MAX);
		if(Prefetchable){*Prefetchable = br.MSBAR.Prefetchable;}
		if(br.MSBAR.Type == 0x2){
			_PCIReadVOIDPTR(DS, n, adr + sizeof(BAR_r), (void *)&br, 1);
			uint64_t Tmp = (uint64_t)(*(uint32_t *)&br & UINT32_MAX);
			out += (Tmp << 32) & ((uint64_t)UINT32_MAX << 32);
		}
	}
	if(wasMemorySpaceSet || wasIOSpaceSet){PCIDevice_t D = {0};
		_PCIReadVOIDPTR(DS, n, adr & BitMaskH(IsPCIe()? 12: 8), (void *)&D, sizeof(PCIDevice_t) / 4);	
		if(wasMemorySpaceSet){D.Command.MemorySpace = true;}	if(wasIOSpaceSet){D.Command.IOSpace = true;}
		_PCIWriteVOIDPTR(DS, n, adr & ~0xFFFULL, (void *)&D, sizeof(PCIDevice_t) / 4);
	}
	_DebugPrintf("\t0x%0z", out);
	return out;
}
uint64_t PCIReadBAR(const PCIDeviceID_t *DS, bool *Prefetchable, bool *MS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset){
	return _PCIReadBAR(DS, Prefetchable, MS, n, PCIeBSFO(bus, slot, func, offset));}

void _PCIWriteBAR(const PCIDeviceID_t *DS, uint64_t Value, uint32_t n, uint32_t adr){
	BAR_r br = {0};
	bool wasMemorySpaceSet = false, wasIOSpaceSet = false;
	{PCIDevice_t D = {0};	_PCIReadVOIDPTR(DS, n, adr & BitMaskH(IsPCIe()? 12: 8), (void *)&D, sizeof(PCIDevice_t) / 4);
		wasMemorySpaceSet = D.Command.MemorySpace;	wasIOSpaceSet = D.Command.IOSpace;
		D.Command.MemorySpace = false;	D.Command.IOSpace = false;	_PCIWriteVOIDPTR(DS, n, adr & ~0xFFFULL, (void *)&D, sizeof(PCIDevice_t) / 4);}
	_PCIReadVOIDPTR(DS, n, adr, (void *)&br, 1);
	if(br.IOBAR.IsIOSpace){br.IOBAR._4ByteAlignedSystemPort = (Value >> 2) & UINT32_MAX;}else{
		br.MSBAR._16ByteAlignedAddress = (Value >> 4) & UINT32_MAX;}
		_PCIWriteVOIDPTR(DS, n, adr, (void *)&br, 1);
	if(!br.IOBAR.IsIOSpace && (br.MSBAR.Type == 0x2)){
		_PCIWriteVOIDPTR(DS, n, adr + sizeof(BAR_r), (void *)&br, 1);
		*(uint32_t *)&br = (Value >> 32) & UINT32_MAX;
		_PCIWriteVOIDPTR(DS, n, adr + sizeof(BAR_r), (void *)&br, 1);
	}
	if(wasMemorySpaceSet || wasIOSpaceSet){PCIDevice_t D = {0};
		_PCIReadVOIDPTR(DS, n, adr & BitMaskH(IsPCIe()? 12: 8), (void *)&D, sizeof(PCIDevice_t) / 4);	
		if(wasMemorySpaceSet){D.Command.MemorySpace = true;}	if(wasIOSpaceSet){D.Command.IOSpace = true;}
		_PCIWriteVOIDPTR(DS, n, adr & ~0xFFFULL, (void *)&D, sizeof(PCIDevice_t) / 4);
	}
}
void PCIWriteBAR(const PCIDeviceID_t *DS, uint64_t Value, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t offset){
	_PCIWriteBAR(DS, Value, n, PCIeBSFO(bus, slot, func, offset));}

void *SearchPCICapabilityN(const PCIDeviceID_t *DS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t *offset, PCICapabilityID_e type, uint8_t ver, uint32_t enc){
	uint32_t TbCnt = 0;		UndefinedPCICapability_t *Tab = ReadPCICapabilitiesList(DS, n, bus, slot, func, offset, &TbCnt);
	void *Out = NULL;
	while(TbCnt--){
		if((!Tab[TbCnt].Extended && Tab[TbCnt].CAPID == type && Tab[TbCnt].Version >= ver) && !Out){
			if(enc){mfree(Tab[TbCnt].Data);	enc--;}else{Out = Tab[TbCnt].Data;}}else{mfree(Tab[TbCnt].Data);}
	}
	mfree(Tab);
	return Out;
}
static uint16_t PCICapabilityDataSize(uint16_t capID, bool extended, uint32_t header, uint32_t secondHeader, uint16_t available){
	uint16_t size = extended? sizeof(PCIeExtendedCapabilitiesHeader_t): sizeof(PCICapabilitiesHeader_t);
	if(extended){
		switch(capID){
			case PCIAdvancedErrorReporting: {_DebugPrintf("\n"STR(PCIAdvancedErrorReporting));	size = sizeof(PCIAERCapability_t); break;}
			case PCIeDeviceSerialNumber: {_DebugPrintf("\n"STR(PCIeDeviceSerialNumber));	size = sizeof(PCIeDeviceSerialNumberCapability_t); break;}
			case PCIeVendorSpecificExtended: {_DebugPrintf("\n"STR(PCIeVendorSpecificExtended));	uint16_t length = (uint16_t)((secondHeader >> 20) & 0xFFF); if(length >= 8){size = length;} break;}
			case PCIeAccessControlServices: {_DebugPrintf("\n"STR(PCIeAccessControlServices));	size = sizeof(PCIeACSCapability_t); break;}
			case PCIeAlternativeRoutingIDInterpretation: {_DebugPrintf("\n"STR(PCIeAlternativeRoutingIDInterpretation));	size = sizeof(PCIeARICapability_t); break;}
			case PCIeAddressTranslationServices: {_DebugPrintf("\n"STR(PCIeAddressTranslationServices));	size = sizeof(PCIeATSCapability_t); break;}
			case PCISRIOVExtendedCapabilities: {_DebugPrintf("\n"STR(PCISRIOVExtendedCapabilities));	size = sizeof(PCIeSRIOVExtendedCapabilities_t); break;}
			case PCIePageRequestInterface: {_DebugPrintf("\n"STR(PCIePageRequestInterface));	size = sizeof(PCIePRICapability_t); break;}
			case PCIeLatencyToleranceReporting: {_DebugPrintf("\n"STR(PCIeLatencyToleranceReporting));	size = sizeof(PCIeLTRCapability_t); break;}
			case PCIeSecondaryCapabilities: {_DebugPrintf("\n"STR(PCIeSecondaryCapabilities));	size = sizeof(PCIeSecondaryExtendedCapabilities_t); break;}
			case PCIePASID: {_DebugPrintf("\n"STR(PCIePASID));	size = sizeof(PCIePASIDCapability_t); break;}
			case PCIeL1PMSubstates: {_DebugPrintf("\n"STR(PCIeL1PMSubstates));	size = sizeof(PCIeL1PMSubstatesCapability_t); break;}
			case PCIeDesignatedVendorSpecific: {_DebugPrintf("\n"STR(PCIeDesignatedVendorSpecific));	uint16_t length = (uint16_t)((secondHeader >> 20) & 0xFFF); if(length >= 10){size = length;} break;}
			default: {size = available; break;}
		}
	}else{
		switch(capID){
			case PCINullCapability: {_DebugPrintf("\n"STR(PCINullCapability));	break;}
			case PCIPowerManagement: {_DebugPrintf("\n"STR(PCIPowerManagement));	size = sizeof(PCIPowerManagementCapability_t); break;}
			case PCIAGPCapability: {_DebugPrintf("\n"STR(PCIAGPCapability));	size = 12; break;}
			case PCIVitalProductData: {_DebugPrintf("\n"STR(PCIVitalProductData));	size = 8; break;}
			case PCISlotIdentification: {_DebugPrintf("\n"STR(PCISlotIdentification));	size = 4; break;}
			case PCIMSICapability: {_DebugPrintf("\n"STR(PCIMSICapability));	
				const uint16_t control = (uint16_t)(header >> 16);
				const uint16_t dataOffset = (control & (1u << 7))? 12: 8;
				size = (uint16_t)(dataOffset + ((control & (1u << 8))? 12: 4));
				break;
			}
			case PCICompactPCIHotSwap: {_DebugPrintf("\n"STR(PCICompactPCIHotSwap));	size = 4; break;}
			case PCIXCapability: {_DebugPrintf("\n"STR(PCIXCapability));	size = 8; break;}
			case PCIHyperTransport: {_DebugPrintf("\n"STR(PCIHyperTransport));	size = available; break;}
			case PCIVendorSpecific: {_DebugPrintf("\n"STR(PCIVendorSpecific));	uint16_t length = (uint16_t)((header >> 16) & 0xFF); if(length >= 3){size = length;} break;}
			case PCIDebugPort: {_DebugPrintf("\n"STR(PCIDebugPort));	size = 4; break;}
			case PCICompactPCICentralResourceControl: {_DebugPrintf("\n"STR(PCICompactPCICentralResourceControl));	size = 4; break;}
			case PCIHotPlugCapability: {_DebugPrintf("\n"STR(PCIHotPlugCapability));	size = 4; break;}
			case PCIBridgeSubsystemVendorID: {_DebugPrintf("\n"STR(PCIBridgeSubsystemVendorID));	size = sizeof(PCISubsystemIDCapability_t); break;}
			case PCIAGP8x: {_DebugPrintf("\n"STR(PCIAGP8x));	size = 12; break;}
			case PCISecureDevice: {_DebugPrintf("\n"STR(PCISecureDevice));	size = 4; break;}
			case PCIGenericCapabilites: {_DebugPrintf("\n"STR(PCIGenericCapabilites));	size = ((header >> 16) & 0xF) >= 2? sizeof(PCICapablitiesVersion2_t): sizeof(PCICapablitiesVersion1_t); break;}
			case PCIMSIxCapability: {_DebugPrintf("\n"STR(PCIMSIxCapability));	size = sizeof(PCIMSIxCapability_t); break;}
			case PCISATADataIndexConfiguration: {_DebugPrintf("\n"STR(PCISATADataIndexConfiguration));	size = sizeof(PCISATACapability_t); break;}
			case PCIAdvancedFeatures: {_DebugPrintf("\n"STR(PCIAdvancedFeatures));	size = sizeof(PCIAdvancedFeaturesCapability_t); break;}
			case PCIEnhancedAllocation: {_DebugPrintf("\n"STR(PCIEnhancedAllocation));	break;}
			case PCIFlatteningPortalBridge: {_DebugPrintf("\n"STR(PCIFlatteningPortalBridge));	break;}
			case PCIGenericCapabilitesVersion1Plus: {_DebugPrintf("\n"STR(PCIGenericCapabilitesVersion1Plus));	size = available; break;}
			default: {size = available; break;}
		}
	}
	return size < available? size: available;
}
//	Returns a packed list containing Standard and, when ECAM is available, Extended capabilities.
UndefinedPCICapability_t *ReadPCICapabilitiesList(const PCIDeviceID_t *DS, uint32_t n, uint16_t bus, uint16_t slot, uint16_t func, uint16_t *offset, uint32_t *TableCnt){
	if(!offset || !TableCnt){return NULL;}
	*offset = 0;
	*TableCnt = 0;
	uint8_t dev[__max(sizeof(PCIHeader0x0_t), __max(sizeof(PCIHeader0x1_t), sizeof(PCIHeader0x2_t)))];
	PCIReadVOIDPTR(DS, n, bus, slot, func, 0x00, dev, sizeof(dev) / 4);
	const bool ecam = IsPCIe();
	uint16_t current = 0;
	bool extended = false;
	if(((PCIDevice_t *)dev)->Status.CapabilitiesList){
		switch(((PCIDevice_t *)dev)->HeaderType.Type){
			case PCIGeneralDevice: {current = ((PCIHeader0x0_t *)dev)->CapabilitiesListOffset; break;}
			case PCItoPCIBridge: {current = ((PCIHeader0x1_t *)dev)->CapabilitiesListOffset; break;}
			case PCItoCardBusBridge: {current = ((PCIHeader0x2_t *)dev)->CapabilitiesListOffset; break;}
			default: {_DebugPrintf("\nInvalid Device Type"); return NULL;}
		}
		current &= 0xFC;
		if(current < PCIStandardCapabilitiesMinOffset || current >= PCIConfigSpaceSize){current = 0;}
	}
	if(!current){if(!ecam){return NULL;} current = PCIeExtendedCapabilitiesOffset; extended = true;}
	UndefinedPCICapability_t *table = NULL;
	const uint32_t maxCount = PCIStandardCapabilitiesMaxCount + PCIeExtendedCapabilitiesMaxCount;
	for(uint32_t walked = 0; current && walked < maxCount; ++walked){
		const uint16_t regionEnd = extended? PCIeConfigSpaceSize: PCIConfigSpaceSize;
		if((current & 3) || current < (extended? PCIeExtendedCapabilitiesOffset: PCIStandardCapabilitiesMinOffset) || current >= regionEnd){break;}
		bool seen = false;
		for(uint32_t i = 0; i < *TableCnt; ++i){if(table[i].Offset == current && table[i].Extended == extended){seen = true; break;}}
		if(seen){break;}
		uint32_t header = 0;
		if(!_PCIReadVOIDPTR(DS, n, PCIeBSFO(bus, slot, func, current), &header, 1) || PCICapHeaderEmpty(header)){break;}
		const uint16_t capID = PCIeCapProp(header, current, CAPID);
		const uint8_t version = PCIeCapProp(header, current, Version);
		uint16_t next = PCIeCapNext(header, current, ecam);
		if(extended && next >= PCIeConfigSpaceSize){next = 0;}
		uint16_t available = regionEnd - current;
		if(next > current && next < regionEnd){available = next - current;}
		uint32_t secondHeader = 0;
		if(extended && (capID == PCIeVendorSpecificExtended || capID == PCIeDesignatedVendorSpecific) && current + 8 <= PCIeConfigSpaceSize){
			_PCIReadVOIDPTR(DS, n, PCIeBSFO(bus, slot, func, current + 4), &secondHeader, 1);
		}
		const uint16_t size = PCICapabilityDataSize(capID, extended, header, secondHeader, available);
		const uint32_t paddedSize = (size + sizeof(uint32_t) - 1) & ~(sizeof(uint32_t) - 1);
		uint8_t *data = (uint8_t *)mcalloc(1, paddedSize);
		if(!data){break;}
		if(!_PCIReadVOIDPTR(DS, n, PCIeBSFO(bus, slot, func, current), data, paddedSize / 4)){mfree(data); break;}
		UndefinedPCICapability_t *grown = (UndefinedPCICapability_t *)mrealloc(table, (*TableCnt + 1) * sizeof(UndefinedPCICapability_t));
		if(!grown){mfree(data); break;}
		table = grown;
		table[*TableCnt] = (UndefinedPCICapability_t){.CAPID = capID, .Version = version, .Extended = extended, .Offset = current, .Size = size, .Data = data};
		(*TableCnt)++;
		*offset = next;
		if(!next){break;}
		if(!extended && next >= PCIeExtendedCapabilitiesOffset){if(!ecam){break;} extended = true;}
		current = next;
	}
	return table;
}
