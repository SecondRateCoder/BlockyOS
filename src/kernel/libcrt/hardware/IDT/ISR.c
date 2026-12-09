#include "ISR.h"
#include "kernel/libcrt/math/float.h"

#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPIC.h"
#include "kernel/libcrt/hardware/IDT/APIC/IOAPIC.h"

#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"

ISRCallbackDefinition(Invalid);
ISRCallbackDefinition(Generic);
ISRCallbackDefinition(DivideError);
ISRCallbackDefinition(DebugException);
ISRCallbackDefinition(NonMaskableExt);
ISRCallbackDefinition(Breakpoint);
ISRCallbackDefinition(Overflow);
ISRCallbackDefinition(BoundRangeException);
ISRCallbackDefinition(InvalidOpcode);
ISRCallbackDefinition(UnavailableDevice);
ISRCallbackDefinition(DoubleFault);
ISRCallbackDefinition(CoprocessorSegmentOverrun);
ISRCallbackDefinition(InvalidTSS);
ISRCallbackDefinition(SegmentNotPresent);
ISRCallbackDefinition(StackSegmentFault);
ISRCallbackDefinition(GeneralProtection);
ISRCallbackDefinition(PageFault);
ISRCallbackDefinition(x87FPUError);
ISRCallbackDefinition(AlignmentCheck);
ISRCallbackDefinition(MachineCheck);
ISRCallbackDefinition(SIMDFloatingPointException);
ISRCallbackDefinition(VirtualisationException);
ISRCallbackDefinition(ControlProtectionException);
ISRCallbackDefinition(SpuriousInterrupt);

//  0x00        Divide Error
//  0x01        Debug Exception
//  0x02        Non-Maskable External Interrupt
//  0x03        Breakpoint
//  0x04        Overflow
//  0x05        BOUND Range Excpetion
//  0x06        Invalid Execution Opcode
//  0x07        Unavailable Device
//  0x08        Double Fault
//  0x09        Coprocessor Segment Overrun
//  0x0A        Invalid TSS
//  0x0B        Segment Not Present
//  0x0C        Stack-Segment Fault
//  0x0D        General Protection
//  0x0E        Page Fault
//  0x10        x87 FPU Floating-Point Error
//  0x11        Alignment Check
//  0x12        Machine Check
//  0x13        SIMD Floating-Point Exception
//  0x14        Virtualization Exception
//  0x15        Control Protection Exception
//  0x20        Generic Input-Output Software Interrupt
//	0x16-0x1f	Reserved
//	0x20		PIT Interrupt
//	For each Controller/Device, an Interrupt is Allocated.
//	0x21-...	MassStorageController#N Interrupt

static __linkersection(.bss) uint8_t InterruptVectorBitmap[IDTLength / 8];
volatile ISRCallbackTable __linkersection(.bss) __align(4096) InterruptCallbacks = {0};
void InitialiseInterruptCallbacks(){
	InterruptCallbacks[0] = DivideErrorISR;
	InterruptCallbacks[1] = DebugExceptionISR;
	InterruptCallbacks[2] = NonMaskableExtISR;
	InterruptCallbacks[3] = BreakpointISR;
	InterruptCallbacks[4] = OverflowISR;
	InterruptCallbacks[5] = BoundRangeExceptionISR;
	InterruptCallbacks[6] = InvalidOpcodeISR;
	InterruptCallbacks[7] = UnavailableDeviceISR;
	InterruptCallbacks[8] = DoubleFaultISR;
	InterruptCallbacks[9] = CoprocessorSegmentOverrunISR;
	InterruptCallbacks[10] = InvalidTSSISR;
	InterruptCallbacks[11] = SegmentNotPresentISR;
	InterruptCallbacks[12] = StackSegmentFaultISR;
	InterruptCallbacks[13] = GeneralProtectionISR;
	InterruptCallbacks[14] = PageFaultISR;
	InterruptCallbacks[15] = x87FPUErrorISR;
	InterruptCallbacks[16] = AlignmentCheckISR;
	InterruptCallbacks[17] = MachineCheckISR;
	InterruptCallbacks[18] = SIMDFloatingPointExceptionISR;
	InterruptCallbacks[19] = VirtualisationExceptionISR;
	InterruptCallbacks[20] = ControlProtectionExceptionISR;
	for(uint64_t cc = 21; cc < 32; ++cc){InterruptCallbacks[cc] = InvalidISR;}
	for(uint64_t cc = 32; cc < IDTLength; ++cc){InterruptCallbacks[cc] = GenericISR;}
	InterruptCallbacks[LocalAPICDefaultBaseInterrupt] = SpuriousInterruptISR;

	for(uint64_t cc = 0; cc < 4; ++cc){InterruptVectorBitmap[cc] = UINT8_MAX;}
}

void __noinline LapicEOI(void){
	// _DebugPrintf("\nSending EOI");
	WriteAPICRegister(GetCPULAPICBase(NULL, NULL), LAR_EndOfInterrupt, (uint32_t)0);
}

bool __noinline AllocateInterruptVector(uint8_t *Vector){
	GatedExecution(Mtx, {
		// _DebugPrintf("\nAllocating Interrupt Vector");
		for(uint32_t cc = IDTFirstFreeVector; cc < IDTLength; ++cc){
			if(((InterruptVectorBitmap[cc / 8] >> (cc % 8)) & 0x1) == 0){
				MarkInterruptVectorAllocated(cc);
				*Vector = cc;
				_DebugPrintf("\nVector: %z", (uint64_t)cc);
				GatedReturn(Mtx, true);
			}
		}
	});
	return false;
}
bool __noinline MarkInterruptVectorAllocated(uint8_t Vector){__set(InterruptVectorBitmap[Vector / 8], 1 << (Vector % 8));}

bool QueryVectorByCallback(uint8_t *Vector, ISRCallback *CB){
	if(!Vector || !CB){return false;}
	for(uint32_t cc = 0; cc < (sizeof(InterruptCallbacks) / sizeof(ISRCallback)); ++cc){
		if(InterruptCallbacks[cc] == (ISRCallback)CB){
			*Vector = cc;
			return true;
		}
	}
	return false;
}

//	Initialise the Callback with a Preset StackHeader.
ISRCallback *ISRSetCallback(uint8_t Vector, uint8_t IST, void *StackHeader, 
	uint16_t Segment, uint8_t Priv, bool TrapGate, ISRCallback *New
){
	GatedExecution(Mtx, {
		_DebugPrintf("\nSetting ISR Callback\t[%z]: {IST: %z, StackHeader: 0x%0z, Priviledge: %z, Segment: %z, Trap(?): %z, Callback: 0x%0z}", 
			(uint64_t)Vector, (uint64_t)IST, (uint64_t)StackHeader, (uint64_t)Priv, (uint64_t)Segment, (uint64_t)TrapGate, New);
		if(Vector >= IDTLength || !New){GatedReturn(Mtx, NULL);}
		if(InterruptCallbacks[Vector] == GenericISR){
			InterruptCallbacks[Vector] = (ISRCallback)New;
			IDTR64 IR = {0};	GDTR64 GR = {0};
			if(ReadIDTR(&IR) && ReadGDTR(&GR)){
				GDTSystemSegmentDescriptor64 *Entry = (GDTSystemSegmentDescriptor64 *)(GR.Base + _ReadLTR());
				TSS_t *_TSS = (TSS_t *)GDTGetAddress(*Entry);
				if(!_TSS->IST[IST]){
					_TSS->IST[IST] = (uint64_t)(AllocatePages(InvalidPointer, DefaultStackSize, 
						ReadWritable | SupervisorMode, 0x00, TypeMask1, sizeof(TypeMask1)) + DefaultStackSize) - (sizeof(uint64_t) * 4);
					if(_TSS->IST[IST] == InvalidPointer64){_DebugPrintf("\nFailed to allocate TSS");	GatedReturn(Mtx, NULL);}
				}
				uint64_t *Tmp = (uint64_t *)_TSS->IST[IST];
				Tmp[0] = (uint64_t)IST + 1;
				Tmp[1] = (uint64_t)Segment;
				uint64_t _StackHdr = (uint64_t)StackHeader;
				Tmp[2] = _StackHdr;
				// _DebugPrintf("\nInterrupt Stack: 0x%0z\t{0x%0z: 0x%0z: 0x%0z}", Tmp, Tmp[0], Tmp[1], Tmp[2]);
				SetIDTe((IDTEntry64 *)(uintptr_t)IR.Base, Vector, 0, Segment, Priv, IST + 1, TrapGate? _64BitTrapGate: _64BitInterruptGate, true);
				// _DebugPrintf("\nISR: 0x%0z", InterruptCallbacks[Vector]);
				//	Change TSS Busy Status before reloading GDTR
				Entry->ABType = TSS64BitAvailable;
				_LoadGDTR(&GR, _ReadLTR(), GDTCodeSegment, GDTDataSegment);
				GatedReturn(Mtx, (ISRCallback *)(InterruptCallbacks + Vector));
			}
		}else{_DebugPrintf("ISR Already Set");}
	});
	return NULL;
}

bool ISRUSetCallback(uint32_t Vector){
	GatedExecution(Mtx, {
		if(Vector >= IDTLength){GatedReturn(Mtx, false);}
		if(InterruptCallbacks[Vector] != GenericISR){
			InterruptCallbacks[Vector] = GenericISR;
			IDTR64 IR = {0};
			GDTR64 GR = {0};
			if(ReadIDTR(&IR) && ReadGDTR(&GR)){
				IDTEntry64 *E = (void *)(IR.Base + (sizeof(IDTEntry64) * Vector));
				GDTSystemSegmentDescriptor64 *Entry = ((GDTSystemSegmentDescriptor64 *)(GR.Base + E->SegmentSelector));
				TSS_t *_TSS = (void *)GDTGetAddress(*Entry);
				mfree((void *)(_TSS->IST[E->InterruptStackTableOffset] - DefaultStackSize) + (sizeof(uint64_t) * 4));
				_TSS->IST[E->InterruptStackTableOffset] = 0;
			}
		}
	});
	return true;
}

void *ISRGetStackHeader(uint32_t Vector){
	if(Vector >= IDTLength){return NULL;}
	if(InterruptCallbacks[Vector] != GenericISR){
		IDTR64 IR = {0};
		GDTR64 GR = {0};
		if(ReadIDTR(&IR) && ReadGDTR(&GR)){
			IDTEntry64 *E = (void *)(IR.Base + (sizeof(IDTEntry64) * Vector));
			// _DebugPrintf("\nIDTR: 0x%0z", E);
			GDTSystemSegmentDescriptor64 *Entry = (GDTSystemSegmentDescriptor64 *)(GR.Base + _ReadLTR());
			// _DebugPrintf("\nGDTSS: 0x%0z", Entry);
			TSS_t *_TSS = (TSS_t *)GDTGetAddress(*Entry);
			// _DebugPrintf("\nTSS: 0x%0z: {0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z}", 
			// 	_TSS, (uint64_t)_TSS->IST[0], _TSS->IST[1], _TSS->IST[2], 
			// 	_TSS->IST[3], _TSS->IST[4], _TSS->IST[5], _TSS->IST[6]);
			// _DebugPrintf("\nISR Stack header: 0x%0z", ((uint64_t *)(_TSS->IST[E->InterruptStackTableOffset - 1]))[2]);
			return (void *)((uint64_t *)(_TSS->IST[E->InterruptStackTableOffset - 1]))[2];
		}
	}
	return NULL;
}

bool AllocateIST(uint8_t *IST, uint16_t *Segment, uint8_t *Priv){
	GatedExecution(Mtx, {
		GDTR64 GR = {0};
		(*IST) = 0;
		(*Segment) = GDTCodeSegment;
		_DebugPrintf("\nAllocating IST");
		if(!ReadGDTR(&GR)){_DebugPrintf("\nFailed to read GDTR");	GatedReturn(Mtx, false);}
		const uint32_t _GDT = _ReadLTR();
		if(!((GDTDescriptor *)GR.Base)[_GDT].ABSystemSegmentBit){
			GDTSystemSegmentDescriptor64 *SS = (GDTSystemSegmentDescriptor64 *)(GR.Base + _GDT);
			_DebugPrintf("\nGDTSSD: (Offset: 0x%0z)\t{P: %z, Priv: %z, SS: %z, Type: %z, Base: [%z:%z:%z], Gran: %z, Limit: [%z:%z]}", _GDT, 
				(uint64_t)SS->ABPresent, (uint64_t)SS->ABPriviledgeLevel, (uint64_t)SS->ABSystemSegmentBit, (uint64_t)SS->ABType, (uint64_t)SS->BaseHigh, 
				(uint64_t)SS->BaseLow, (uint64_t)SS->BaseMiddle, (uint64_t)SS->FGranularity, (uint64_t)SS->LimitHigh, (uint64_t)SS->LimitLow);
			if((SS->ABType == TSS64BitAvailable) || (SS->ABType == TSS64BitBusy)){
				*Priv = SS->ABPriviledgeLevel;
				TSS_t *_TSS = (TSS_t *)GDTGetAddress(*SS);
				_DebugPrintf("\nTSS: 0x%0z", _TSS);
				if(!_TSS){
					_TSS = (TSS_t *)mcalloc(1, sizeof(TSS_t));
					memset(_TSS, 0, sizeof(TSS_t));
					if(_TSS != InvalidPointer && _TSS != NULL){
						uint64_t virt_addr = (uint64_t)_TSS;
						SS->BaseLow    = virt_addr & UINT16_MAX;
						SS->BaseMiddle = (virt_addr >> 16) & UINT8_MAX;
						SS->BaseHigh  = (virt_addr >> 32) & UINT32_MAX;
						// (Ensure your struct includes BaseUpper for bits 32-63)
					}
				}
				for(int i = 0; i < 7; i++){if(_TSS->IST[i] == 0){(*IST) = i;	_DebugPrintf("\nIST: %z, Segment: %z, Priv: %z", *IST, *Segment, *Priv);	GatedReturn(Mtx, true);}}
			}else{_DebugPrintf("\nTSS not Usable");}
		}else{_DebugPrintf("\nEntry not SS");}
	});
	return false; // Failed to find an available IST slot
}

#pragma region ISR Helpers

void __noinline PrintIFrame(InterruptStackFrame_t SF){
	_DebugPrintf("\n[Vctr: %z]: {CR2: 0x%0z, R(15-8): {0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z}, "
		"\n\tRDI: %z, RSI: %z, RBP: %z, R(D-A)X: {0x%0z, 0x%0z, 0x%0z, 0x%0z}, "
		"\n\tErrorCode: 0b%2z, RIP: 0x%0z, CS: 0x%0z, RFLAGS: 0b%2z, RSP: 0x%0z, SS: 0x%0z, StackHdr: 0x%0z, IST: 0x%0z, Segment: 0x%0z}", 
		SF.VectorNumber, SF.CR2, SF.R15, SF.R14, SF.R13, SF.R12, SF.R11, SF.R10, 
		SF.R9, SF.R8, SF.RDI, SF.RSI, SF.RBP, SF.RDX, SF.RCX, SF.RBX, SF.RAX, SF.ErrorCode, 
		SF.RIP, SF.CS, SF.RFLAGS, SF.RSP, SF.SS, SF.StackHeader, SF._IST, SF._Segment);
}

void DecodeGPFault(InterruptStackFrame_t *frame){
	if(frame->ErrorCode == 0){
		_DebugPrintf("\nError Code: 0x0 (Non-Segment Violation)");
		if(!IsCanonical(frame->RIP)){_DebugPrintf("\t-> Non-canonical RIP!");}
		if(!IsCanonical(frame->RSP)){_DebugPrintf("\t-> Non-canonical RSP!");}
		if(!IsCanonical(frame->RAX)){_DebugPrintf("\t-> Non-canonical RAX: 0x%0z", frame->RAX);}
		if(!IsCanonical(frame->RBX)){_DebugPrintf("\t-> Non-canonical RBX: 0x%0z", frame->RBX);}
		if(!IsCanonical(frame->RCX)){_DebugPrintf("\t-> Non-canonical RCX: 0x%0z", frame->RCX);}
		if(!IsCanonical(frame->RDX)){_DebugPrintf("\t-> Non-canonical RDX: 0x%0z", frame->RDX);}
		if(!IsCanonical(frame->RSI)){_DebugPrintf("\t-> Non-canonical RSI: 0x%0z", frame->RSI);}
		if(!IsCanonical(frame->RDI)){_DebugPrintf("\t-> Non-canonical RDI: 0x%0z", frame->RDI);}
	}else{
		uint8_t ext = frame->ErrorCode & 0x1, tbl = (frame->ErrorCode >> 1) & 0x3;
		uint16_t index = (frame->ErrorCode >> 3) & 0x1FFF;
		const char *tblName = (tbl == 0)? "GDT" : ((tbl == 2)? "LDT": "IDT");
		// _DebugPrintf("\nError Code: 0x%0z -> Table: %s | Index: 0x%0z (Offset: 0x%0z) | External: %z",
		// 	frame->ErrorCode, tblName, (uint64_t)index, (uint64_t)(index * (tbl == 1 || tbl == 3 ? 16 : 8)), (uint64_t)ext);
		GDTR64 GR = {0};
		if(!ReadGDTR(&GR)){_DebugPrintf("\nInvalid GDTR");	return;}
		void *GDT = (void *)GR.Base + (index * sizeof(GDTDescriptor));
		GDTDescriptor *GD = (GDTDescriptor *)GDT;
		if(GD->ABSystemSegmentBit){
			_DebugPrintf("\n[%z]:\t{A: %z, D: %z, E: %z, P: %z, Priv: %z, R/W: %z, SS: %z, B: {0x%0z:0x%0z}, F32: %z, G: %z, F64: %z, L: {0x%0z:0x%0z}}", (uint64_t)index, 
				(uint64_t)GD->ABAccessedBit, (uint64_t)GD->ABDirectionBit, (uint64_t)GD->ABExecutableBit, (uint64_t)GD->ABPresent, 
				(uint64_t)GD->ABPriviledgeLevel, (uint64_t)GD->ABReadWritableBit, (uint64_t)GD->ABSystemSegmentBit, (uint64_t)GD->BaseHigh, (uint64_t)GD->BaseLow, 
				(uint64_t)GD->F32BitModeBit, (uint64_t)GD->FGranularity, (uint64_t)GD->FLongModeBit, (uint64_t)GD->LimitHigh, (uint64_t)GD->LimitLow);
		}else{
			GDTSystemSegmentDescriptor64 *SD = (GDTSystemSegmentDescriptor64 *)GD;
			_DebugPrintf("\n[%z]:\t{P: %z, Priv: %z, SS: %z, T: 0x%0z, B: {0x%0z:0x%0z:0x%0z}, G: %z, L: {0x%0z:0x%0z}}", (uint64_t)index, 
				(uint64_t)SD->ABPresent, (uint64_t)SD->ABPriviledgeLevel, (uint64_t)SD->ABSystemSegmentBit, (uint64_t)SD->ABType, (uint64_t)SD->BaseHigh, 
				(uint64_t)SD->BaseMiddle, (uint64_t)SD->BaseLow, (uint64_t)SD->FGranularity, (uint64_t)SD->LimitHigh, (uint64_t)SD->LimitLow);
			switch(SD->ABType){
				case TypeLDT:	{
					GDTDescriptor *LDT = (GDTDescriptor *)GDTGetAddress(*SD);
					_DebugPrintf("\nLDT:");
					for(uint64_t cc = 0; cc < GDTTableDefaultLength; ++cc){
						_DebugPrintf("\n\t[%z]:\t{A: %z, D: %z, E: %z, P: %z, Priv: %z, R/W: %z, SS: %z, B: {0x%0z:0x%0z}, F32: %z, G: %z, F64: %z, L: {0x%0z:0x%0z}}", cc, 
							(uint64_t)LDT[cc].ABAccessedBit, (uint64_t)LDT[cc].ABDirectionBit, (uint64_t)LDT[cc].ABExecutableBit, (uint64_t)LDT[cc].ABPresent, 
							(uint64_t)LDT[cc].ABPriviledgeLevel, (uint64_t)LDT[cc].ABReadWritableBit, (uint64_t)LDT[cc].ABSystemSegmentBit, (uint64_t)LDT[cc].BaseHigh, (uint64_t)LDT[cc].BaseLow, 
							(uint64_t)LDT[cc].F32BitModeBit, (uint64_t)LDT[cc].FGranularity, (uint64_t)LDT[cc].FLongModeBit, (uint64_t)LDT[cc].LimitHigh, (uint64_t)LDT[cc].LimitLow);
					}
					break;
				} 
				case TSS64BitAvailable:
				case TSS64BitBusy:	{
					TSS_t *TSS = (TSS_t *)GDTGetAddress(*SD);
					_DebugPrintf("\n\t(TSS):\t{IST: {0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z, 0x%0z}, RSP: {0x%0z, 0x%0z, 0x%0z}, IO: 0x%0z}", 
						(uint64_t)TSS->IST[0], (uint64_t)TSS->IST[1], (uint64_t)TSS->IST[2], (uint64_t)TSS->IST[3], (uint64_t)TSS->IST[4], 
						(uint64_t)TSS->IST[5], (uint64_t)TSS->IST[6], (uint64_t)TSS->RSP[0], (uint64_t)TSS->RSP[1], (uint64_t)TSS->RSP[2], (uint64_t)TSS->io_map_base);
					break;
				}
			}
		}
	}
}

static uint32_t ErrorCountdown = 16;

ISRCallbackDefinition(Invalid){_DebugPrintf("#InvINT %z", Frame->VectorNumber);	ISRCallbackReturn;}
ISRCallbackDefinition(Generic){_DebugPrintf("#INT %z", Frame->VectorNumber);	ISRCallbackReturn;}
ISRCallbackDefinition(DivideError){//	_DebugPrintf("#DIV");
	Frame->RAX = 0;	Frame->RDX = 0;	Frame->RIP += InstructionStep(Frame->RIP);	ISRCallbackTrapReturn;}
ISRCallbackDefinition(DebugException){_DebugPrintf("#DEBUG");					ISRCallbackTrapReturn;}
ISRCallbackDefinition(NonMaskableExt){_DebugPrintf("#NMI");						ISRCallbackTrapReturn;}
ISRCallbackDefinition(Breakpoint){_DebugPrintf("#BRK");							ISRCallbackTrapReturn;}
ISRCallbackDefinition(Overflow){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#OVR");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(BoundRangeException){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#BND");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(InvalidOpcode){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#InvOP");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(UnavailableDevice){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#FPU");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(DoubleFault){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#DF");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(CoprocessorSegmentOverrun){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#COP");														ISRCallbackTrapReturn;}
ISRCallbackDefinition(InvalidTSS){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	char *Src = NULL;	switch((Frame->ErrorCode >> 1) & 0x3){
		case 0b00:	{Src = "GDT";	break;}
		case 0b10:	{Src = "LDT";	break;}
		default:	{Src = "IDT";	break;}
	}
	_DebugPrintf("#TSS at 0x%0z\t{External: %z, Source: %s, Selector:  0x%0z}", Frame->RIP, 
		(uint64_t)(Frame->ErrorCode & 0x1), Src, (uint64_t)(Frame->ErrorCode >> 3) & 0x1FFFULL);
	ISRCallbackTrapReturn;
}
ISRCallbackDefinition(SegmentNotPresent){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#SEGF at 0x%0z\t{Segment: 0x%0z}", Frame->RIP, (uint64_t)Frame->ErrorCode);	ISRCallbackTrapReturn;}
ISRCallbackDefinition(StackSegmentFault){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#SEGN at 0x%0z\t{Segment: 0x%0z}", Frame->RIP, (uint64_t)Frame->ErrorCode);	ISRCallbackTrapReturn;}

ISRCallbackDefinition(GeneralProtection){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	char *Src = NULL;	switch((Frame->ErrorCode >> 1) & 0x3){
		case 0b00:	{Src = "GDT";	break;}
		case 0b10:	{Src = "LDT";	break;}
		default:	{Src = "IDT";	break;}
	}
	_DebugPrintf("\n#GP at 0x%0z\t{External: %z, Source: %s, Selector:  0x%0z}", Frame->RIP, 
		(uint64_t)(Frame->ErrorCode & 0x1), Src, (uint64_t)(Frame->ErrorCode >> 3) & 0x1FFFULL);	DecodeGPFault(Frame);	ISRCallbackTrapReturn;}
ISRCallbackDefinition(PageFault){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("\n#PF at 0x%0z(VA: 0x%0z)\t0b%2z{P: %z, W: %z, PIViolation: %z, IPTViolation: %z, ExViolation %z, PKViolation %z, SSViolation %z, SGExtViolation %z}", 
		Frame->RIP, Frame->CR2, Frame->ErrorCode, (uint64_t)(Frame->ErrorCode & 0x1), (uint64_t)((Frame->ErrorCode >> 1) & 0x1), (uint64_t)((Frame->ErrorCode >> 2) & 0x1), (uint64_t)((Frame->ErrorCode >> 3) & 0x1), (uint64_t)((Frame->ErrorCode >> 4) & 0x1), 
		(uint64_t)((Frame->ErrorCode >> 5) & 0x1), (uint64_t)((Frame->ErrorCode >> 6) & 0x1), (uint64_t)((Frame->ErrorCode >> 15) & 0x1));	PrintPage(U64ToPageCoordinate(Frame->CR2));	ISRCallbackTrapReturn;}
ISRCallbackDefinition(x87FPUError){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#x87FPU");																ISRCallbackTrapReturn;}
ISRCallbackDefinition(AlignmentCheck){_DebugPrintf("\nAlignment Check Exception at 0x%0z", Frame->RIP);						ISRCallbackTrapReturn;}
ISRCallbackDefinition(MachineCheck){_DebugPrintf("\nMachine Check Exception at 0x%0z", Frame->RIP);							ISRCallbackTrapReturn;}
ISRCallbackDefinition(SIMDFloatingPointException){if(!ErrorCountdown){_DebugPrintf("\nError Rate Unbounded, Halting CPU");	__chalt(true);}	ErrorCountdown--;
	_DebugPrintf("#SIMD");													ISRCallbackTrapReturn;}
ISRCallbackDefinition(VirtualisationException){_DebugPrintf("#VIRT at 0x%0z", Frame->RIP);				ISRCallbackTrapReturn;}
ISRCallbackDefinition(ControlProtectionException){_DebugPrintf("#CTRL at 0x%0z", Frame->RIP);		ISRCallbackTrapReturn;}
ISRCallbackDefinition(SpuriousInterrupt){_DebugPrintf("#SPRS");	ISRCallbackTrapReturn;}