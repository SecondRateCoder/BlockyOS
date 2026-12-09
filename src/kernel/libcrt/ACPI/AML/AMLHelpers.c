/*
 *  AMLHelpers.c - device enumeration, \_S5_ lookup, shutdown and reboot,
 *                 built on the AML walker. See AMLHelpers.h.
 */

#include "AMLHelpers.h"

/* ========================================================================= */
/*  Namespace path tracking                                                  */
/* ========================================================================= */

#define MAX_SEGS	16

typedef struct {
	uint8_t	n;
	char	seg[MAX_SEGS][4];
} ScopePath_t;

/* Resolve the name of a DEFINITION (Scope/Device/Name...) against the scope it
 * appears in. Definitions follow simple rules: '\' restarts at the root, each
 * '^' pops one level, otherwise the segments append to the current scope. (The
 * parent-search rules only apply to references, not definitions.) */
static void ResolvePath(const ScopePath_t *cur, const AMLName_t *nm, ScopePath_t *out)
{
	if (nm->Root)
		out->n = 0;
	else
		*out = *cur;

	for (unsigned i = 0; i < nm->Parents; i++)
		if (out->n)
			out->n--;

	for (unsigned s = 0; s < nm->SegCount && out->n < MAX_SEGS; s++) {
		for (unsigned j = 0; j < 4; j++)
			out->seg[out->n][j] = (char)nm->Segs[s * 4 + j];
		out->n++;
	}
}

static int SegIs(const char *seg, const char *lit)
{
	return seg[0] == lit[0] && seg[1] == lit[1] && seg[2] == lit[2] && seg[3] == lit[3];
}

static void PathToString(const ScopePath_t *p, char *buf, size_t cap)
{
	size_t n = 0;

#define PUT(c) do { if (n + 1 < cap) buf[n] = (char)(c); n++; } while (0)
	PUT('\\');
	for (unsigned i = 0; i < p->n; i++) {
		if (i)
			PUT('.');
		for (unsigned j = 0; j < 4; j++)
			PUT(p->seg[i][j]);
	}
#undef PUT
	buf[n < cap ? n : cap - 1] = '\0';
}

/* ========================================================================= */
/*  Constant decoding (Name values are stored as byte offsets in the event)  */
/* ========================================================================= */

/* Size in bytes of a simple integer constant at `off`, or 0 if it isn't one. */
static size_t ConstSize(const uint8_t *b, size_t len, size_t off)
{
	if (off >= len)
		return 0;
	switch (b[off]) {
	case ZeroOp: case OneOp: case OnesOp:	return 1;
	case BytePrefix:						return 2;
	case WordPrefix:						return 3;
	case DWordPrefix:						return 5;
	case QWordPrefix:						return 9;
	default:								return 0;
	}
}

static int ReadIntConst(const uint8_t *b, size_t len, size_t off, uint64_t *v)
{
	size_t sz = ConstSize(b, len, off);

	if (!sz || sz > len - off)
		return 0;

	switch (b[off]) {
	case ZeroOp:	*v = 0;			return 1;
	case OneOp:		*v = 1;			return 1;
	case OnesOp:	*v = ~(uint64_t)0; return 1;
	default: {
		uint64_t x = 0;

		for (size_t i = 0; i + 1 < sz; i++)
			x |= (uint64_t)b[off + 1 + i] << (8 * i);
		*v = x;
		return 1;
	}
	}
}

static int ReadStringConst(const uint8_t *b, size_t len, size_t off, char *out, size_t cap)
{
	size_t n = 0;

	if (off >= len || b[off] != StringPrefix)
		return 0;
	for (off++; off < len && b[off]; off++) {
		if (n + 1 < cap)
			out[n] = (char)b[off];
		n++;
	}
	if (off >= len)
		return 0;				/* unterminated */
	out[n < cap ? n : cap - 1] = '\0';
	return 1;
}

static char HexDigit(uint32_t v)
{
	return (char)(v < 10 ? '0' + v : 'A' + (v - 10));
}

/* _HID integers are compressed EISA IDs: byte-swapped, 3 letters in 5 bits each
 * plus a 16-bit hex product number ("PNP0A03" <-> 0x030AD041). */
static void FormatHidInt(uint64_t v, char *out)
{
	uint32_t d = (uint32_t)v;
	uint32_t s = (d >> 24) | ((d >> 8) & 0x0000FF00u) | ((d << 8) & 0x00FF0000u) | (d << 24);
	uint32_t c1 = (s >> 26) & 0x1F, c2 = (s >> 21) & 0x1F, c3 = (s >> 16) & 0x1F;

	if (!(s & 0x80000000u) && c1 >= 1 && c1 <= 26 && c2 >= 1 && c2 <= 26 && c3 >= 1 && c3 <= 26) {
		out[0] = (char)(0x40 + c1);
		out[1] = (char)(0x40 + c2);
		out[2] = (char)(0x40 + c3);
		out[3] = HexDigit((s >> 12) & 0xF);
		out[4] = HexDigit((s >> 8) & 0xF);
		out[5] = HexDigit((s >> 4) & 0xF);
		out[6] = HexDigit(s & 0xF);
		out[7] = '\0';
	} else {
		out[0] = '0';
		out[1] = 'x';
		for (unsigned i = 0; i < 8; i++)
			out[2 + i] = HexDigit((d >> (28 - 4 * i)) & 0xF);
		out[10] = '\0';
	}
}

/* Name(_S5_, Package() { SLP_TYPa, SLP_TYPb, ... }) starting at the 0x12. */
static int ParseSleepPackage(const uint8_t *b, size_t len, size_t off, uint8_t *a, uint8_t *bb)
{
	uint64_t x, y;
	size_t p, sz;

	if (off >= len || b[off] != PackageOp)
		return 0;
	p = off + 1;
	if (p >= len)
		return 0;
	p += 1u + (b[p] >> 6);			/* skip PkgLength */
	p += 1;							/* skip NumElements */

	sz = ConstSize(b, len, p);
	if (!ReadIntConst(b, len, p, &x))
		return 0;
	p += sz;
	if (!ReadIntConst(b, len, p, &y))
		return 0;

	*a  = (uint8_t)x;
	*bb = (uint8_t)y;
	return 1;
}

/* ========================================================================= */
/*  Namespace scan                                                           */
/* ========================================================================= */

typedef struct {
	const uint8_t	*Bytes;
	size_t			Len;

	ScopePath_t		Scope[AML_MAX_DEPTH + 2];		/* scope for statements at depth d */
	int				DevAt[AML_MAX_DEPTH + 2];		/* enclosing device index, or -1   */

	AMLDevice_t		*Out;
	size_t			Cap;
	size_t			Count;

	int				WantS5;							/* stop as soon as \_S5_ is found  */
	int				FoundS5;
	uint8_t			S5a, S5b;
} Scan_t;

static AMLVerdict_e ScanEvent(const AMLEvent_t *e, void *user)
{
	Scan_t *s = (Scan_t *)user;
	size_t d = e->Depth;

	if (e->Kind != AML_EV_TERM)
		return AML_WALK_CONTINUE;
	if (d + 1 >= sizeof s->Scope / sizeof s->Scope[0])
		return AML_WALK_SKIP;

	/* ---- blocks: set the scope that applies to their body --------------- */
	if (e->Info->Flags & AML_F_PKGLEN) {
		int isScope = !e->Extended && e->Opcode == ScopeOp;
		int isDev   =  e->Extended && e->Opcode == DeviceExtOpSuffix;
		int isOther =  e->Extended && (e->Opcode == ProcessorExtOpSuffix ||
									   e->Opcode == ThermalZoneExtOpSuffix ||
									   e->Opcode == PowerResExtOpSuffix);

		if (!e->Extended && e->Opcode == MethodOp)
			return AML_WALK_SKIP;			/* bodies run later, not at load time */

		s->DevAt[d + 1] = -1;

		if (isScope || isDev || isOther) {
			ResolvePath(&s->Scope[d], &e->Name, &s->Scope[d + 1]);

			if (isDev) {
				size_t idx = s->Count++;

				if (s->Out && idx < s->Cap) {
					AMLDevice_t *dev = &s->Out[idx];

					dev->HasHid = dev->HasAdr = 0;
					dev->Hid[0] = '\0';
					dev->Adr = 0;
					PathToString(&s->Scope[d + 1], dev->Path, sizeof dev->Path);
					s->DevAt[d + 1] = (int)idx;
				}
			}
		} else {
			s->Scope[d + 1] = s->Scope[d];	/* Field, Buffer, Package, ... */
		}
		return AML_WALK_CONTINUE;
	}

	/* ---- Name(...) objects ----------------------------------------------- */
	if (!e->Extended && e->Opcode == NameOp) {
		ScopePath_t full;
		int dev = s->DevAt[d];

		ResolvePath(&s->Scope[d], &e->Name, &full);

		if (s->WantS5 && full.n == 1 && SegIs(full.seg[0], "_S5_")) {
			if (ParseSleepPackage(s->Bytes, s->Len, e->ArgOffset[1], &s->S5a, &s->S5b)) {
				s->FoundS5 = 1;
				return AML_WALK_STOP;
			}
		}

		if (dev >= 0 && e->Name.SegCount == 1 && !e->Name.Root && !e->Name.Parents) {
			AMLDevice_t *o = &s->Out[dev];
			const char *seg = (const char *)e->Name.Segs;
			uint64_t v;

			if (SegIs(seg, "_HID")) {
				if (ReadIntConst(s->Bytes, s->Len, e->ArgOffset[1], &v)) {
					FormatHidInt(v, o->Hid);
					o->HasHid = 1;
				} else if (ReadStringConst(s->Bytes, s->Len, e->ArgOffset[1], o->Hid, sizeof o->Hid)) {
					o->HasHid = 1;
				}
			} else if (SegIs(seg, "_ADR")) {
				if (ReadIntConst(s->Bytes, s->Len, e->ArgOffset[1], &v)) {
					o->Adr = v;
					o->HasAdr = 1;
				}
			}
		}
	}

	return AML_WALK_CONTINUE;
}

static AMLStatus_e RunScan(AMLStreamID_t Id, Scan_t *s)
{
	AMLWalkCallbacks_t cb;
	AMLStatus_e st = AML_StreamGet(Id, &s->Bytes, &s->Len);

	if (st)
		return st;

	for (size_t i = 0; i < sizeof s->DevAt / sizeof s->DevAt[0]; i++)
		s->DevAt[i] = -1;
	s->Scope[0].n = 0;					/* statements at depth 0 are in the root */

	cb.OnEvent		= ScanEvent;
	cb.MethodArity	= NULL;
	return AML_Walk(Id, &cb, s);
}

AMLStatus_e AML_EnumerateDevices(AMLStreamID_t Id, AMLDevice_t *Out, size_t Cap, size_t *OutCount)
{
	Scan_t *s;
	static Scan_t scan;					/* ~2 KB; static to keep it off the kernel stack */
	AMLStatus_e st;

	if (!OutCount || (!Out && Cap))
		return AML_ERR_BAD_ARG;

	s = &scan;
	*s = (Scan_t){ 0 };
	s->Out = Out;
	s->Cap = Cap;

	st = RunScan(Id, s);
	*OutCount = s->Count;
	return st;
}

AMLStatus_e AML_FindSleepType(AMLStreamID_t Id, uint8_t *TypA, uint8_t *TypB)
{
	static Scan_t scan;
	AMLStatus_e st;

	if (!TypA || !TypB)
		return AML_ERR_BAD_ARG;

	scan = (Scan_t){ 0 };
	scan.WantS5 = 1;

	st = RunScan(Id, &scan);
	if (scan.FoundS5) {
		*TypA = scan.S5a;
		*TypB = scan.S5b;
		return AML_OK;
	}
	return st < 0 ? st : AML_ERR_NOT_FOUND;
}

/* ========================================================================= */
/*  Shutdown                                                                 */
/* ========================================================================= */

#define PM1_SCI_EN		(1u << 0)
#define PM1_SLP_TYP(t)	(((uint16_t)(t) & 7u) << 10)
#define PM1_SLP_TYP_MSK	(7u << 10)
#define PM1_SLP_EN		(1u << 13)

static void WriteSleep(const AMLPortIO_t *Io, uint16_t port, uint8_t typ, int enable)
{
	uint16_t v = Io->In16(port);

	v = (uint16_t)((v & ~(PM1_SLP_TYP_MSK | PM1_SLP_EN)) | PM1_SLP_TYP(typ));
	if (enable)
		v |= PM1_SLP_EN;
	Io->Out16(port, v);
}

AMLStatus_e AML_Shutdown(AMLStreamID_t Dsdt, const AMLFadt_t *F, const AMLPortIO_t *Io)
{
	uint8_t a, b;
	AMLStatus_e st;

	if (!F || !Io || !Io->In16 || !Io->Out16 || !F->Pm1aCnt)
		return AML_ERR_BAD_ARG;

	st = AML_FindSleepType(Dsdt, &a, &b);
	if (st)
		return st;

	/* Make sure the chipset is in ACPI mode (SCI_EN set). */
	if (!(Io->In16(F->Pm1aCnt) & PM1_SCI_EN) && F->SmiCmd && F->AcpiEnable && Io->Out8) {
		Io->Out8(F->SmiCmd, F->AcpiEnable);
		for (unsigned i = 0; i < 1000000u; i++)
			if (Io->In16(F->Pm1aCnt) & PM1_SCI_EN)
				break;
	}

	/* A full implementation would evaluate \_PTS(5) and \_GTS(5) here; that
	 * needs the execution engine. Many machines (and QEMU) do not require it. */

	/* Latch SLP_TYP first, then set SLP_EN, on both PM1 blocks. */
	WriteSleep(Io, F->Pm1aCnt, a, 0);
	if (F->Pm1bCnt)
		WriteSleep(Io, F->Pm1bCnt, b, 0);
	WriteSleep(Io, F->Pm1aCnt, a, 1);
	if (F->Pm1bCnt)
		WriteSleep(Io, F->Pm1bCnt, b, 1);

	return AML_OK;		/* if you are still running, the hardware did not power off */
}

/* ========================================================================= */
/*  Reboot                                                                   */
/* ========================================================================= */

void AML_Reboot(const AMLFadt_t *F, const AMLPortIO_t *Io)
{
	if (!Io || !Io->Out8)
		return;

	/* 1. ACPI reset register (only the I/O port form is handled here; MMIO and
	 *    PCI-config reset registers need the kernel's memory/PCI accessors). */
	if (F && F->ResetSupported && F->ResetSpace == 1 && F->ResetAddress <= 0xFFFF)
		Io->Out8((uint16_t)F->ResetAddress, F->ResetValue);

	/* 2. Pulse the CPU reset line through the 8042 keyboard controller. */
	if (Io->In8) {
		for (unsigned i = 0; i < 0x10000u; i++)
			if (!(Io->In8(0x64) & 0x02))
				break;
	}
	Io->Out8(0x64, 0xFE);

	/* 3. Chipset reset control register. */
	Io->Out8(0xCF9, 0x06);
}
