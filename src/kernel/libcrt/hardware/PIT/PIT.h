#pragma once

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"
#include "kernel/libcrt/hardware/IDT/ISR.h"
#include "kernel/libcrt/hardware/GDT/GDT.h"
#include "kernel/libcrt/hardware/IDT/APIC/LAPIC.h"
#include "kernel/libcrt/hardware/IDT/APIC/IOAPIC.h"
#include "kernel/libcrt/hardware/IO/IO.h"

#define PITChannel0Port		(0x40)
#define PITChannel1Port		(0x41)
#define PITChannel2Port		(0x42)
#define PITCommandPort		(0x43)
#define PITModePort			PITCommandPort

// To prevent the current count from being updated, it is possible to "latch" a PIT channel using the latch command. 
//		To do this, send the value CC000000 (in binary) to the mode/command register (I/O port 0x43), 
//			where 'CC' corresponds to the channel number. When the latch command has been sent, 
//				the current count is copied into an internal "latch register" which can then be read via the data port corresponding to the selected channel (I/O ports 0x40 to 0x42). 
//		The value kept in the latch register remains the same until it has been fully read, or until a new mode/command register is written.
// The main benefit of the latch command is that it allows both bytes of the current count to be read without inconsistencies. 
//		For example, if you didn't use the latch command, then the current count may decrease from 0x0200 to 0x01FF after you've read the low byte but before you've read the high byte, 
//		so that your software thinks the counter was 0x0100 instead of 0x0200 (or 0x01FF).
// While the latch command should not affect the current count, on some (old/dodgy) motherboards sending the latch command can cause a cycle of the input signal to be occasionally missed, 
//		which would cause the current count to be decremented 0.8381ms later than it should be. 
//		If you're sending the latch command often this could cause accuracy problems (but if you need to send the latch command often you may wish to consider redesigning your code anyway). 
#define PITCounterLatchCommand	(0xCC000000)

enumdef(uint8_t, PITCommandOperatingMode_e){
	//	For this mode, when the mode/command register is written the output signal goes low and the PIT waits for the reload register to be set by software, to begin the countdown. 
	//		After the reload register has been set, the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count (if the gate input is high on the preceding rising edge of the input signal).
	//	When the current count decrements from one to zero, the output goes high and remains high until another mode/command register is written or the reload register is set again. 
	//		The current count will wrap around to 0xFFFF (or 0x9999 in BCD mode) and continue to decrement until the mode/command register or the reload register are set, 
	//			however this will not affect the output pin state.
	//	The reload value can be changed at any time. In "lobyte/hibyte" access mode counting will stop when the first byte of the reload value is set. 
	//		Once the full reload value is set (in any access mode), the next falling edge of the (1.193182 MHz) input signal will cause the new reload value to be copied into the current count, 
	//		and the countdown will continue from the new value.
	//	Note: despite the misleading name of this mode, it only generates interrupts on channel 0. 
	InterruptOnTerminalCount = 0b000, 
	//	This mode is similar to mode 0 above, however counting doesn't start until a rising edge of the gate input is detected. 
	//		For this reason it is not usable for PIT channels 0 or 1 (where the gate input can't be changed).
	//	When the mode/command register is written the output signal goes high and the PIT waits for the reload register to be set by software. 
	//		After the reload register has been set the PIT will wait for the next rising edge of the gate input. 
	//		Once this occurs, the output signal will go low and the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count.
	//	When the current count decrements from one to zero, the output goes high and remains high until another mode/command register is written or the reload register is set again. 
	//		The current count will wrap around to 0xFFFF (or 0x9999 in BCD mode) and continue to decrement until the mode/command register or the reload register are set, 
	//			however this will not affect the output pin state.
	//	If the gate input signal goes low during this process it will have no effect. 
	//		However, if the gate input goes high again it will cause the current count to be reloaded from the reload register on the next falling edge of the input signal, 
	//			and restart the count again (the same as when counting first started).
	//	The reload value can be changed at any time, however the new value will not affect the current count until the current count is reloaded (on the next rising edge of the gate input). 
	//		So if you want to do this, clear and then reset bit 0 of IO port 0x61, after modifying the reload value. 
	HardwareTriggerableOneShot = 0b001, 
	//	This mode operates as a frequency divider.
	//	When the mode/command register is written the output signal goes high and the PIT waits for the reload register to be set by software. 
	//		After the reload register has been set, the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count (if the gate input is high on the preceding rising edge of the input signal).
	//	When the current count decrements from two to one, the output goes low, 
	//		and on the next falling edge of the (1.193182 MHz) input signal it will go high again and the current count will be set to the reload value and counting will continue.
	//	If the gate input goes low, counting stops and the output goes high immediately. 
	//		Once the gate input has returned high, the next falling edge on input signal will cause the current count to be set to the reload value and operation will continue.
	//	The reload value can be changed at any time, however the new value will not affect the current count until the current count is reloaded (when it is decreased from two to one, 
	//		or the gate input going low then high). When this occurs counting will continue using the new reload value.
	//	A reload value (or divisor) of one must not be used with this mode.
	//	This mode creates a high output signal that drops low for one input signal cycle (0.8381 uS), which is too fast to make a difference to the PC speaker (see mode 3). 
	//		For this reason mode 2 is useless for producing sounds with PIT channel 2.
	//	Typically, OSes and BIOSes use mode 3 (see below) for PIT channel 0 to generate IRQ 0 timer ticks, but some use mode 2 instead, to gain frequency accuracy (frequency = 1193182 / reload_value Hz). 
	RateGenerator = 0b010, 
	//	For mode 3, the PIT channel operates as a frequency divider like mode 2, however the output signal is fed into an internal "flip flop" to produce a square wave (rather than a short pulse). 
	//		The flip flop changes its output state each time its input state (or the output of the PIT channel's frequency divider) changes. 
	//		This causes the actual output to change state half as often, so to compensate for this the current count is decremented twice on each falling edge of the input signal (instead of once), 
	//			and the current count is set to the reload value twice as often.
	//	When the mode/command register is written the output signal goes high and the PIT waits for the reload register to be set by software. 
	//		After the reload register has been set, the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count twice (if the gate input is high on the preceding rising edge of the input signal).
	//	Note: under normal circumstances the output state will be low 50% of the time when the mode/command register is written. 
	//		The output will then go high, which will generate an immediate (perhaps spurious) IRQ0. 
	//		The other 50% of the time the output will already be high, and there will be no IRQ0 generated.
	//	For even reload values, when the current count decrements from two to zero the output of the flip-flop changes state; 
	//		the current count will be reset to the reload value and counting will continue.
	//	For odd reload values, the current count is always set to one less than the reload value. 
	//		If the output of the flip flop is low when the current count decrements from two to zero it will behave the same as the equivalent even reload value. 
	//		However, if the output of the flip flop is high the reload will be delayed for one input signal cycle (0.8381 uS), 
	//			which causes the "high" pulse to be slightly longer and the duty cycle will not be exactly 50%. 
	//		Because the reload value is rounded down to the nearest even number anyway, it is recommended that only even reload values be used (which means you should mask the value before sending it to the port).
	//	Note: This even value limitation on the reload value in mode 3 reduces the number of possible output frequencies in half. 
	//		If you want to be able to control the frequency of IRQ0 to a somewhat higher degree, then think about using mode 2 instead for channel 0.
	//	On channel 2, if the gate input goes low, counting stops and the output goes high immediately. 
	//		Once the gate input has returned high, the next falling edge on input signal will cause the current count to be set to the reload value and operation will continue (with the output left high).
	//	The reload value can be changed at any time, however the new value will not affect the current count until the current count is reloaded 
	//		(when it is decreased from two to zero, or the gate input going low then high). When this occurs counting will continue using the new reload value.
	//	A reload value (or divisor) of one must not be used with this mode. 
	SquareWaveGenerator = 0b011, 
	//	Mode four operates as a retriggerable delay, and generates a pulse when the current count reaches zero.
	//	When the mode/command register is written the output signal goes high and the PIT waits for the reload register to be set by software. 
	//		After the reload register has been set, the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count (if the gate input is high on the preceding rising edge of the input signal).
	//	When the current count decrements from one to zero, the output goes low for one cycle of the input signal (0.8381 uS). 
	//		The current count will wrap around to 0xFFFF (or 0x9999 in BCD mode) and continue to decrement until the mode/command register or the reload register are set, 
	//			however this will not affect the output state.
	//	If the gate input goes low, counting stops but the output will not be affected and the current count will not be reset to the reload value.
	//	The reload value can be changed at any time. When the new value has been set (both bytes for "lobyte/hibyte" access mode) 
	//		it will be loaded into the current count on the next falling edge of the (1.193182 MHz) input signal, and counting will continue using the new reload value. 
	SoftwareTriggeredProbe = 0b100, 
	//	Mode 5 is similar to mode 4, except that it waits for the rising edge of the gate input to trigger (or re-trigger) the delay period (like mode 1). 
	//		For this reason it is not usable for PIT channels 0 or 1 (where the gate input can't be changed).
	//	When the mode/command register is written the output signal goes high and the PIT waits for the reload register to be set by software. 
	//		After the reload register has been set the PIT will wait for the next rising edge of the gate input. 
	//		Once this occurs, the current count will be set to the reload value on the next falling edge of the (1.193182 MHz) input signal. 
	//		Subsequent falling edges of the input signal will decrement the current count.
	//	When the current count decrements from one to zero, the output goes low for one cycle of the input signal (0.8381 uS). 
	//		The current count will wrap around to 0xFFFF (or 0x9999 in BCD mode) and continue to decrement until the mode/command register or the reload register are set, 
	//			however this will not affect the output state.
	//	If the gate input signal goes low during this process it will have no effect. 
	//		However, if the gate input goes high again it will cause the current count to be reloaded from the reload register on the next falling edge of the input signal, 
	//			and restart the count again (the same as when counting first started).
	//	The reload value can be changed at any time, however the new value will not affect the current count until the current count is reloaded (on the next rising edge of the gate input). 
	//		When this occurs counting will continue using the new reload value. 
	HardwareTriggeredProbe = 0b101, 
	//	Same as RateGenerator
	RateGenerator2 = 0b110, 
	//	Same as SquareWaveGenerator
	SquareWaveGenerator2 = 0b111
};
enumdef(uint8_t, PITCommandAccessMode_e){
	LatchCountValueCommand = 0b00, LowByteOnly = 0b01, 
	HighByteOnly = 0b10, _2ByteAccessMode = 0b11
};
enumdef(uint8_t, PATCommandChannelSelect_e){
	Channel0 = 0b00, Channel1 = 0b01, Channel2 = 0b10, ReadBack = 0b11
};
typedef union{
	struct{
		//	0 = 16-bit binary, 1 = four-digit BCD
		uint8_t		Mode			: 1;
		uint8_t		OperatingMode	: 3;
		uint8_t		AccessMode		: 2;
		uint8_t		ChannelSelect	: 2;
	};
	uint8_t			Raw;
}__packed	PITCommand_r;

typedef union{
	struct{
		uint8_t		_Set0b0			: 1;
		uint8_t		ReadBackCh0Timer: 1;
		uint8_t		ReadBackCh1Timer: 1;
		uint8_t		ReadBackCh2Timer: 1;
		//	(0 = latch count, 1 = don't latch count)
		uint8_t		LatchStatusFlag	: 1;
		//	(0 = latch status, 1 = don't latch status)
		uint8_t		LatchCountFlag	: 1;
		uint8_t		_Set0b11		: 2;
	};
	uint8_t			Raw;
}__packed PITReadBackCommand_t;
typedef union{
	struct{
		//	0 = 16-bit binary, 1 = four-digit BCD
		uint8_t		Mode			: 1;
		uint8_t		OperatingMode	: 3;
		uint8_t		AccessMode		: 2;
		uint8_t		NullCountFlag	: 1;
		uint8_t		OutputPinState	: 1;
	};
	uint8_t			Raw;
}__packed PITReadBackStatus_t;


// Call this inside your IRQ0 handler routine
LibAPI ISRCallbackDefinition(_PITTick);
LibAPI bool InitialisePIT(void *acpibase, uint8_t IOAPIC, uint8_t LocalAPIC, uint8_t Priviledge);
LibAPI void SleepMS(uint64_t milliseconds);
LibAPI void __noinline SleepNS(uint64_t nanoseconds);
LibAPI __noinline void SleepS(uint64_t seconds);

LibAPI uint64_t PITInternalCount(uint8_t Channel);
LibAPI bool PITSetInternalCount(uint8_t Channel, uint16_t Count);