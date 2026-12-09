#pragma once

/*
 *  AMLHelpers.h - things you can do with the AML walker alone, before a full
 *                 interpreter exists:
 *
 *    - enumerate Device objects with their _HID / _ADR constants
 *    - find the \_S5_ sleep-type package (soft-off)
 *    - power off and reboot using FADT register values
 *
 *  What this layer CANNOT do: run methods. _STA, _CRS, _PRT, _PTS, _INI etc.
 *  need the execution engine. Devices are reported whether or not their _STA
 *  would say they are present, and _HID/_ADR are only returned when declared
 *  as constants (Name(_HID, ...)), not when computed by a method.
 */

#include "AML.h"

/* ------------------------------------------------------------------------- */
/*  Device discovery                                                         */
/* ------------------------------------------------------------------------- */

typedef struct{
	char		Path[64];		/* e.g. "\_SB_.PCI0"                                   */
	char		Hid[16];		/* "PNP0A03" / "ACPI0003" / "0x........" (if HasHid)   */
	uint64_t	Adr;			/* _ADR constant (if HasAdr): PCI dev<<16 | function   */
	uint8_t		HasHid;
	uint8_t		HasAdr;
}AMLDevice_t;

/* Walk one stream and collect Device objects in declaration order.
 * Up to Cap entries are stored; *OutCount receives the TOTAL found, so
 * *OutCount > Cap means the list was truncated. Method bodies are not entered.
 * On a parse error the devices found so far are still returned along with
 * the error status. */
LibAPI AMLStatus_e AML_EnumerateDevices(AMLStreamID_t Id, AMLDevice_t *Out, size_t Cap,
								 size_t *OutCount);

/* ------------------------------------------------------------------------- */
/*  Sleep types / power control                                              */
/* ------------------------------------------------------------------------- */

/* Read SLP_TYPa / SLP_TYPb from the \_S5_ package. AML_ERR_NOT_FOUND if the
 * stream has no \_S5_ (then it is probably not the DSDT). */
LibAPI AMLStatus_e AML_FindSleepType(AMLStreamID_t Id, uint8_t *TypA, uint8_t *TypB);

/* Port I/O supplied by the kernel. */
typedef struct{
	void		(*Out8)(uint16_t Port, uint8_t Value);
	void		(*Out16)(uint16_t Port, uint16_t Value);
	uint8_t		(*In8)(uint16_t Port);
	uint16_t	(*In16)(uint16_t Port);
}AMLPortIO_t;

/* The FADT fields needed. Fill these from your FADT (byte offsets in the
 * table: SMI_CMD 48, ACPI_ENABLE 52, PM1a_CNT_BLK 64, PM1b_CNT_BLK 68,
 * Flags 112 (bit 10 = RESET_REG_SUP), RESET_REG 116 (12-byte Generic Address:
 * byte 0 = address space ID, bytes 4..11 = address), RESET_VALUE 128). */
typedef struct{
	uint16_t	SmiCmd;				/* 0 = ACPI already enabled / no SMI port */
	uint8_t		AcpiEnable;
	uint16_t	Pm1aCnt;			/* PM1a_CNT_BLK I/O port                  */
	uint16_t	Pm1bCnt;			/* PM1b_CNT_BLK I/O port, 0 = absent      */

	uint8_t		ResetSupported;		/* FADT Flags bit 10                      */
	uint8_t		ResetSpace;			/* Generic Address space ID (1 = SystemIO)*/
	uint64_t	ResetAddress;
	uint8_t		ResetValue;
}AMLFadt_t;

/* Soft-off via S5. Returns only on failure (or if the hardware ignored it):
 * on success the machine powers off. `Dsdt` must be the stream holding \_S5_. */
LibAPI AMLStatus_e AML_Shutdown(AMLStreamID_t Dsdt, const AMLFadt_t *Fadt, const AMLPortIO_t *Io);

/* Reset: FADT reset register, then 8042 pulse, then port 0xCF9. Returns only
 * if the machine failed to reset. Needs no AML. */
LibAPI void AML_Reboot(const AMLFadt_t *Fadt, const AMLPortIO_t *Io);
