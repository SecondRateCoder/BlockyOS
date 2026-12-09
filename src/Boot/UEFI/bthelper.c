#include "standard.h"
#include "tools/tools.h"

void SortMemoryDescriptors(void *D_, UINT64 StructSize, UINTN N){
    if(!D_ || N < 2){return;}
    //	Allocate a temporary buffer for swapping raw descriptor bytes
    //	(EFI_MEMORY_DESCRIPTOR size can vary, typically 48 bytes)
    UINT8 *Base = (UINT8 *)D_;
	UINT8 current[StructSize];
    for(UINTN i = 1; i < N; ++i){
        UINT8 *currentPtr = Base + (i * StructSize);
		__memcpy(current, currentPtr, StructSize);
		EFI_MEMORY_DESCRIPTOR *currentDesc = (EFI_MEMORY_DESCRIPTOR *)current;
        UINT64 currentStart = currentDesc->PhysicalStart;
        UINTN j = i;
        while(j > 0){
            UINT8 *prevPtr = Base + ((j - 1) * StructSize);
            EFI_MEMORY_DESCRIPTOR *prevDesc = (EFI_MEMORY_DESCRIPTOR *)prevPtr;
            if(prevDesc->PhysicalStart > currentStart){
                // Shift previous descriptor forward
                __memcpy(Base + (j * StructSize), prevPtr, StructSize);
                j--;
            }else{break;}
        }
        //	Insert current descriptor into its sorted position
		if(j != i){__memcpy(Base + (j * StructSize), current, StructSize);}
    }
}

EFI_MEMORY_DESCRIPTOR *GetMemoryMap(UINTN *mapSize, UINTN *mapKey, UINTN *descSize, UINT32 *descVersion){
    // DEBUGPRINT(L"\nGetting the Memory Map", 0);
    EFI_STATUS status;
    EFI_MEMORY_DESCRIPTOR *map = NULL;
    *mapSize = 0;

    //	First call: Pass argument count 5 and NULL for buffer to query required size
    status = uefi_call_wrapper(gBS->GetMemoryMap, 0, mapSize, NULL, mapKey, descSize, descVersion);

    //	Add padding to handle descriptor splits caused by AllocatePool
    *mapSize += 8 * (*descSize);

    //	Allocate memory pool
    status = uefi_call_wrapper(gBS->AllocatePool, 0, EfiLoaderData, *mapSize, (void **)&map);
    if(EFI_ERROR(status)){
        DEBUGPRINT(L"\n[0]%a Error", EfiStatusToString(status));
        return NULL;
    }

	UINTN numItems = *mapSize / *descSize;
	// DEBUGPRINT(L"\nMap Size: %llu, Descriptor Size: %llu,\tVersion: %u", *mapSize, *descSize, *descVersion);

    status = uefi_call_wrapper(gBS->GetMemoryMap, 0, mapSize, map, mapKey, descSize, descVersion);
    if(EFI_ERROR(status)){
		DEBUGPRINT(L"\n%a Error", EfiStatusToString(status));
        uefi_call_wrapper(gBS->FreePool, 1, map);
        return NULL;
    }
	SortMemoryDescriptors(map, *descSize, *mapSize / *descSize);
    return map;
}

static CHAR16 *EfiMemoryTypeToStr(EFI_MEMORY_TYPE type){
	switch(type){
		case EfiReservedMemoryType:      return L"EfiReservedMemoryType";
		case EfiLoaderCode:              return L"EfiLoaderCode";
		case EfiLoaderData:              return L"EfiLoaderData";
		case EfiBootServicesCode:        return L"EfiBootServicesCode";
		case EfiBootServicesData:        return L"EfiBootServicesData";
		case EfiRuntimeServicesCode:     return L"EfiRuntimeServicesCode";
		case EfiRuntimeServicesData:     return L"EfiRuntimeServicesData";
		case EfiConventionalMemory:      return L"EfiConventionalMemory";
		case EfiUnusableMemory:          return L"EfiUnusableMemory";
		case EfiACPIReclaimMemory:       return L"EfiACPIReclaimMemory";
		case EfiACPIMemoryNVS:           return L"EfiACPIMemoryNVS";
		case EfiMemoryMappedIO:          return L"EfiMemoryMappedIO";
		case EfiMemoryMappedIOPortSpace: return L"EfiMemoryMappedIOPortSpace";
		case EfiPalCode:                 return L"EfiPalCode";
		case EfiPersistentMemory:        return L"EfiPersistentMemory";
		default:                         return L"Unknown";
	}
}

EFI_GRAPHICS_OUTPUT_MODE_INFORMATION InitialiseVideoMemory(void **VideoMemory){
	EFI_GUID gopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
	EFI_GRAPHICS_OUTPUT_PROTOCOL *gop;
	EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info;
	UINTN SizeOfInfo, numModes;

	//	Query GOP
	EFI_STATUS status = uefi_call_wrapper(BS->LocateProtocol, 0, &gopGuid, NULL, (void**)&gop);
	if(EFI_ERROR(status)){Print(L"Unable to locate GOP");}

	//	Get the current Mode
	status = uefi_call_wrapper(gop->QueryMode, 0, gop, gop->Mode == NULL? 0: gop->Mode->Mode, &SizeOfInfo, &info);
	// this is needed to get the current video mode
	if(status == EFI_NOT_STARTED){status = uefi_call_wrapper(gop->SetMode, 0, gop, 0);}
	if(EFI_ERROR(status)){Print(L"Unable to get native mode");}else{numModes = gop->Mode->MaxMode;}

	//	Query all available Modes and set the Current Mode to that which is Largest and of the RGB Mode.
	for(UINT32 i = 0; i < numModes; i++){
		status = uefi_call_wrapper(gop->QueryMode, 0, gop, i, &SizeOfInfo, &info);
		if((info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) && 
			((gop->Mode->Info->HorizontalResolution < info->HorizontalResolution) && (gop->Mode->Info->VerticalResolution < info->VerticalResolution))
		){status = uefi_call_wrapper(gop->SetMode, 0, gop, i);}
	}

	*VideoMemory = (void *)gop->Mode->FrameBufferBase;
	char *Fmt = NULL;
	switch(gop->Mode->Info->PixelFormat){
		case PixelRedGreenBlueReserved8BitPerColor:	{Fmt = "R:G:B:Reserved";break;}
		case PixelBlueGreenRedReserved8BitPerColor:	{Fmt = "B:G:R:Reserved";break;}
		case PixelBitMask:							{Fmt = "BitMask";		break;}
		case PixelBltOnly:							{Fmt = "BltOnly";		break;}
		default:
		case PixelFormatMax:						{Fmt = "Unknown";		break;}
	}
	Print(L"\nwidth %u height %u format %u[%a]", (UINT32)gop->Mode->Info->HorizontalResolution, 
		(UINT32)gop->Mode->Info->VerticalResolution, (UINT32)gop->Mode->Info->PixelFormat, Fmt);

	return *(gop->Mode->Info);
}

__bootinfo *gatherbootinfo(EFI_HANDLE Image){
	__bootinfo *out = NULL;
	uefi_call_wrapper(gBS->AllocatePages, 0, AllocateAnyPages, KernelBinarySpace, __roundup(sizeof(__bootinfo), EFI_PAGE_SIZE) / EFI_PAGE_SIZE, &out);
	StrnCpy(out->BootMisc.BootEntryName, BOOTOPTION16, __min(sizeof(BOOTOPTION16) / sizeof(CHAR16), sizeof(out->BootMisc.BootEntryName)));

	*out = (__bootinfo){
		.BootStack = {
			.Stack = NULL, .StackSize = (EFI_PAGE_SIZE * 512) * 32, //	64 Mb
		}, .BootDeviceInfo = {
			.UEFIConfigurationTableLength = ST->NumberOfTableEntries, .UEFIConfigurationTable = NULL, 
		}, .BootMemCfg = {0}, .BootVideo = {0}, 
		//	Temporary disable in order to Speed up Bochs.
		.BootMisc = {.AGUID = rootDesc.guid, .GUID = rootDesc.uGuid, 
			.BootEntryCode = CreateBootEntry(&rootDesc.guid, &rootDesc.uGuid, (CHAR16 *)out->BootMisc.BootEntryName)}, 
	};
	uefi_call_wrapper(gBS->AllocatePages, 0, AllocateAnyPages, KernelBinarySpace, __roundup(sizeof(EFI_CONFIGURATION_TABLE) * gST->NumberOfTableEntries, EFI_PAGE_SIZE) / EFI_PAGE_SIZE, &(out->BootDeviceInfo.UEFIConfigurationTable));
	__memcpy(out->BootDeviceInfo.UEFIConfigurationTable, gST->ConfigurationTable, sizeof(EFI_CONFIGURATION_TABLE) * gST->NumberOfTableEntries);

	out->BootVideo.CurrentVideoMode = InitialiseVideoMemory(&(out->BootVideo.videomemory));
	DEBUGPRINT(L"\nVideo Memory: %p\t\tPixelspScanLine: %llu\tWidth: %llu\tHeight: %llu", out->BootVideo.videomemory, 
		out->BootVideo.CurrentVideoMode.PixelsPerScanLine, out->BootVideo.CurrentVideoMode.HorizontalResolution, 
		out->BootVideo.CurrentVideoMode.VerticalResolution);
	
	EFI_STATUS St = uefi_call_wrapper(gBS->AllocatePages, 0, AllocateAnyPages, KernelBinarySpace, out->BootStack.StackSize / EFI_PAGE_SIZE, &(out->BootStack.Stack));
	// DEBUGPRINT(L"\n\n\n", 0);
	out->BootMemCfg.MemoryDescriptors = GetMemoryMap(&(out->BootMemCfg.MemoryDescriptorBufferSize), &(out->BootMemCfg.MemoryDescriptorMapKey), 
		&(out->BootMemCfg.MemoryDescriptorStructSize), &(out->BootMemCfg.MDescriptorsVersion));
	// Print(L"\n\n\n");
		
	St = uefi_call_wrapper(gBS->ExitBootServices, 2, Image, out->BootMemCfg.MemoryDescriptorMapKey);
	if(EFI_ERROR(St)){DEBUGPRINT(L"\nFailed to exit Boot Services.\t[%a:%llu]", EfiStatusToString(St), (UINT64)St);	while(true){__asm__ volatile("hlt");};}
	out->BootMemCfg.TotalMemorySize = 0;
	for(UINTN cc = 0; cc < (out->BootMemCfg.MemoryDescriptorBufferSize / out->BootMemCfg.MemoryDescriptorStructSize); ++cc){
		EFI_MEMORY_DESCRIPTOR *emd = (void *)out->BootMemCfg.MemoryDescriptors + (cc * out->BootMemCfg.MemoryDescriptorStructSize);
		UINT64 block_end = emd->PhysicalStart + (emd->NumberOfPages * EFI_PAGE_SIZE);
		if(block_end > out->BootMemCfg.TotalMemorySize){out->BootMemCfg.TotalMemorySize = block_end;}
	}
	return out;
}

// Return codes:
// 0 = Error
// 1 = Already Exists
// 2 = Added
UINT8 CreateBootEntry(EFI_GUID *BootGuid, EFI_GUID *AltGuid, CHAR16 *OutBootVarName){
	EFI_STATUS Status;
	UINTN BootIndex = 0;
	CHAR16 BootVar[12];
	UINT8 *Existing = NULL;
	UINTN ExistingSize = 0;

	// 1. Scan Boot0000 → BootFFFF for existing entry
	for (BootIndex = 0; BootIndex < 0xFFFF; BootIndex++){
		SPrint(BootVar, sizeof(BootVar), L"Boot%04X", BootIndex);

		ExistingSize = 0;
		Existing = NULL;

		Status = uefi_call_wrapper(RT->GetVariable, 0, BootVar, BootGuid, NULL, &ExistingSize, NULL);

		if(Status == EFI_BUFFER_TOO_SMALL){
			// Entry exists → return "already exists"
			StrCpy(OutBootVarName, BootVar);
			return 1;
		}
	}

	// Find first free Boot#### index
	for(BootIndex = 0; BootIndex < 0xFFFF; BootIndex++){
		SPrint(BootVar, sizeof(BootVar), L"Boot%04X", BootIndex);
		ExistingSize = 0;
		Status = uefi_call_wrapper(RT->GetVariable, 0, BootVar, BootGuid, NULL, &ExistingSize, NULL);
		if(Status == EFI_NOT_FOUND){break;}
	}
	if(BootIndex >= 0xFFFF){return 0;}
	StrCpy(OutBootVarName, BootVar);

	// Build the EFI_LOAD_OPTION buffer manually
	CHAR16 Description[] = BOOTDESC16;
	UINTN DescLen = (StrLen(Description) + 1) * sizeof(CHAR16);

	// Build a simple FilePath: a vendor device path with AltGuid
	struct{
		EFI_DEVICE_PATH_PROTOCOL Header;
		EFI_GUID Guid;
		UINT8 EndNode[4];
	}__packed DevPath = {
		.Header = { 0x04, 0x0C, sizeof(EFI_DEVICE_PATH_PROTOCOL) + sizeof(EFI_GUID), 0 },
		.Guid = *AltGuid,
		.EndNode = { 0x7F, 0xFF, 0x04, 0x00 }
	};

	UINT16 FilePathLen = sizeof(DevPath);
	UINTN TotalSize = sizeof(MY_LOAD_OPTION) + DescLen + FilePathLen;
	UINT8 *Buffer = AllocatePool(TotalSize);
	if(!Buffer){return 0;}

	MY_LOAD_OPTION *Opt = (MY_LOAD_OPTION*)Buffer;
	Opt->Attributes = 0x00000001; // ACTIVE
	Opt->FilePathListLength = FilePathLen;

	UINT8 *Ptr = Buffer + sizeof(MY_LOAD_OPTION);

	// Copy Description
	__memcpy(Ptr, Description, DescLen);
	Ptr += DescLen;

	// Copy Device Path
	__memcpy(Ptr, &DevPath, FilePathLen);

	// Write Boot#### variable
	Status = uefi_call_wrapper(RT->SetVariable, 0, BootVar, BootGuid,
		EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
		TotalSize, Buffer
	);
	FreePool(Buffer);
	if(EFI_ERROR(Status)){return 0;}
	return 2;
}

const char *EfiStatusToString(EFI_STATUS Status){
    switch (Status) {
        case EFI_SUCCESS:				return "EFI_SUCCESS";
        case EFI_LOAD_ERROR:			return "EFI_LOAD_ERROR";
        case EFI_INVALID_PARAMETER:		return "EFI_INVALID_PARAMETER";
        case EFI_UNSUPPORTED:			return "EFI_UNSUPPORTED";
        case EFI_BAD_BUFFER_SIZE:		return "EFI_BAD_BUFFER_SIZE";
        case EFI_BUFFER_TOO_SMALL:		return "EFI_BUFFER_TOO_SMALL";
        case EFI_NOT_READY:				return "EFI_NOT_READY";
        case EFI_DEVICE_ERROR:			return "EFI_DEVICE_ERROR";
        case EFI_WRITE_PROTECTED:		return "EFI_WRITE_PROTECTED";
        case EFI_OUT_OF_RESOURCES:		return "EFI_OUT_OF_RESOURCES";
        case EFI_VOLUME_CORRUPTED:		return "EFI_VOLUME_CORRUPTED";
        case EFI_VOLUME_FULL:			return "EFI_VOLUME_FULL";
        case EFI_NO_MEDIA:				return "EFI_NO_MEDIA";
        case EFI_MEDIA_CHANGED:			return "EFI_MEDIA_CHANGED";
        case EFI_NOT_FOUND:				return "EFI_NOT_FOUND";
        case EFI_ACCESS_DENIED:			return "EFI_ACCESS_DENIED";
        case EFI_NO_RESPONSE:			return "EFI_NO_RESPONSE";
        case EFI_NO_MAPPING:			return "EFI_NO_MAPPING";
        case EFI_TIMEOUT:				return "EFI_TIMEOUT";
        case EFI_NOT_STARTED:			return "EFI_NOT_STARTED";
        case EFI_ALREADY_STARTED:		return "EFI_ALREADY_STARTED";
        case EFI_ABORTED:				return "EFI_ABORTED";
        case EFI_SECURITY_VIOLATION:	return "EFI_SECURITY_VIOLATION";
        case EFI_CRC_ERROR:				return "EFI_CRC_ERROR";
        case EFI_END_OF_FILE:			return "EFI_END_OF_FILE";
        default:						return (EFI_ERROR(Status)) ? "EFI_UNKNOWN_ERROR" : "EFI_UNKNOWN_WARNING";
    }
}