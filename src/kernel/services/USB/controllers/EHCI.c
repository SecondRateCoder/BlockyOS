#include "EHCI.h"

static __linkersection(.bss) uint64_t EHCICache[UINT8_MAX];
void *GetEHCIBase(uint32_t n){
	if(n > UINT8_MAX){return NULL;}
	if((n < UINT8_MAX) & EHCICache[n]){return (void *)EHCICache[n];}
	const PCIDeviceID_t EHCI = GetPCIstruct(SerialBus_USB_EHCI);
	bool Prefetchable = false, MS = false;
	uint16_t bus = 0, slot = 0, func = 0;
	void *D = NULL;
	if(PCIePCIGetDevice(&EHCI, n, &bus, &slot, &func, &D)){
		void *phys = (void *)PCIReadBAR(&EHCI, &Prefetchable, &MS, n, bus, slot, func, __offsetof(PCIHeader0x0_t, BAR[0])), 
			*virt = AllocNonMapped(phys, PAGE_SIZE, ReadWritable | SupervisorMode, 0x00);
		EHCICache[n] = (uint64_t)virt;
	}
	_DebugPrintf("\nEHCI Base Address: 0x%0z", EHCICache[n]);
	return (void *)EHCICache[n];
}

void ConfigureEHCIController()