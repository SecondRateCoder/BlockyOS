

#include "RTC.h"
#include "kernel/libcrt/SimpleOutput/SimpleOutput.h"
#define CMOS_ADDR 0x70
#define CMOS_DATA 0x71

uint8_t CMOSRead(uint8_t reg){
	__outb(CMOS_ADDR, (1 << 7) | reg);
	return __inb(CMOS_DATA);
}

static int CMOSUpdateInProgress(void){return (CMOSRead(0x0A) & 0x80);}

static uint8_t CMOSDecodeBCD(uint8_t value){
	return (uint8_t)(((value >> 4) * 10) + (value & 0x0F));
}

uint32_t CMOSGetElapsedDays(uint32_t Year, uint8_t Month, uint8_t Days){
	static const uint8_t monthLengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	if(!Year || Month < 1 || Month > 12 || !Days){return 0;}
	const bool leapYear = ((Year % 4) == 0) && (((Year % 100) != 0) || ((Year % 400) == 0));
	if(Days > monthLengths[Month - 1] + ((Month == 2 && leapYear) ? 1 : 0)){return 0;}
	uint64_t priorYears = Year - 1;
	uint64_t elapsed = (priorYears * 365) + (priorYears / 4) - (priorYears / 100) + (priorYears / 400);
	for(uint8_t month = 1; month < Month; ++month){
		elapsed += monthLengths[month - 1] + ((month == 2 && leapYear) ? 1 : 0);
	}
	return (uint32_t)(elapsed + Days);
}

void CMOSGetTime(CMOS_time_t *time){
	if(!time){return;}
	//  Wait until RTC finished updating internal registers
	GatedExecution(Mtx, {
		while(CMOSUpdateInProgress());
	
		//  Read raw values from RTC registers
		time->second = CMOSRead(0x00);
		time->minute = CMOSRead(0x02);
		uint8_t rawHour = CMOSRead(0x04);
		time->hour   = rawHour;
		time->day    = CMOSRead(0x07);
		time->month  = CMOSRead(0x08);
		time->year   = CMOSRead(0x09);
	
		uint8_t register_b = CMOSRead(0x0B);
	
		//  Convert BCD to binary if Bit 2 of Register B is cleared (0)
		if(!(register_b & 0x04)){
			time->second = CMOSDecodeBCD(time->second);
			time->minute = CMOSDecodeBCD(time->minute);
			time->hour   = CMOSDecodeBCD(rawHour & 0x7F);
			time->day    = CMOSDecodeBCD(time->day);
			time->month  = CMOSDecodeBCD(time->month);
			time->year   = CMOSDecodeBCD((uint8_t)time->year);
		}else{time->hour = rawHour & 0x7F;}
	
		//  Convert 12-hour format to 24-hour format if needed (Bit 1 of Register B clear = 12-hour)
		if(!(register_b & 0x02)){
			bool isPM = (rawHour & 0x80) != 0;
			time->hour = (time->hour % 12) + (isPM ? 12 : 0);
		}
	
		//  Calculate 4-digit year (Assumes 21st century)
		time->year += 2000;
		if(time->second > 59 || time->minute > 59 || time->hour > 23 ||
			time->year > 2099 || time->month < 1 || time->month > 12 ||
			time->day < 1 || time->day > 31 ||
			!CMOSGetElapsedDays(time->year, time->month, time->day)){
			*time = (CMOS_time_t){0};
		}
	});
}