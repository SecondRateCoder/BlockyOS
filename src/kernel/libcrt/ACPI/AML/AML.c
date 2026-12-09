/*
 *  AML.c - stream registry, opcode syntax tables and a bounds-checked
 *          AML term walker. See AML.h for the public interface.
 *
 *  Every read goes through a (position, end) pair and is range-checked, so
 *  malformed firmware AML produces an error status rather than an overrun.
 */

#include "AML.h"

/* ========================================================================= */
/*  Stream registry                                                          */
/* ========================================================================= */

typedef struct {
	const uint8_t	*Bytes;		/* local copy of the caller's stream pointer */
	size_t			Length;
	uint8_t			Revision;
	uint8_t			InUse;
} AMLStreamSlot_t;

static AMLStreamSlot_t	g_Streams[AML_MAX_STREAMS];		/* index == AMLStreamID_t */
static size_t			g_StreamCount;

static const AMLStreamSlot_t *GetSlot(AMLStreamID_t Id)
{
	return g_Streams[Id].InUse ? &g_Streams[Id] : NULL;
}

static AMLStatus_e AllocSlot(const uint8_t *Bytes, size_t Length, uint8_t Revision,
							 AMLStreamID_t *OutId)
{
	for (size_t i = 0; i < AML_MAX_STREAMS; i++) {
		if (!g_Streams[i].InUse) {
			g_Streams[i].Bytes		= Bytes;
			g_Streams[i].Length		= Length;
			g_Streams[i].Revision	= Revision;
			g_Streams[i].InUse		= 1;
			g_StreamCount++;
			*OutId = (AMLStreamID_t)i;
			return AML_OK;
		}
	}
	return AML_ERR_NO_FREE_STREAM;
}

AMLStatus_e AML_StreamLoad(const uint8_t *Bytes, size_t Length, AMLStreamID_t *OutId)
{
	if (!Bytes || !Length || !OutId)
		return AML_ERR_BAD_ARG;
	return AllocSlot(Bytes, Length, 2, OutId);
}

static uint32_t RdLE32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

AMLStatus_e AML_StreamLoadTable(const void *Table, size_t Available, AMLStreamID_t *OutId)
{
	const uint8_t *t = (const uint8_t *)Table;

	if (!t || !OutId)
		return AML_ERR_BAD_ARG;
	if (Available < AML_ACPI_HEADER_LEN)
		return AML_ERR_BAD_TABLE;

	int sigOk =
		(t[0] == 'D' && t[1] == 'S' && t[2] == 'D' && t[3] == 'T') ||
		(t[0] == 'S' && t[1] == 'S' && t[2] == 'D' && t[3] == 'T') ||
		(t[0] == 'P' && t[1] == 'S' && t[2] == 'D' && t[3] == 'T');
	if (!sigOk)
		return AML_ERR_BAD_TABLE;

	uint32_t len = RdLE32(t + 4);
	if (len <= AML_ACPI_HEADER_LEN || (size_t)len > Available)
		return AML_ERR_BAD_TABLE;

	uint8_t sum = 0;
	for (uint32_t i = 0; i < len; i++)
		sum = (uint8_t)(sum + t[i]);
	if (sum != 0)
		return AML_ERR_BAD_TABLE;

	return AllocSlot(t + AML_ACPI_HEADER_LEN, len - AML_ACPI_HEADER_LEN, t[8], OutId);
}

AMLStatus_e AML_StreamUnload(AMLStreamID_t Id)
{
	if (!GetSlot(Id))
		return AML_ERR_BAD_STREAM;
	g_Streams[Id].Bytes		= NULL;
	g_Streams[Id].Length	= 0;
	g_Streams[Id].Revision	= 0;
	g_Streams[Id].InUse		= 0;
	g_StreamCount--;
	return AML_OK;
}

int AML_StreamIsLoaded(AMLStreamID_t Id)
{
	return GetSlot(Id) != NULL;
}

size_t AML_StreamCount(void)
{
	return g_StreamCount;
}

AMLStatus_e AML_StreamGet(AMLStreamID_t Id, const uint8_t **OutBytes, size_t *OutLength)
{
	const AMLStreamSlot_t *s = GetSlot(Id);
	if (!s)
		return AML_ERR_BAD_STREAM;
	if (OutBytes)	*OutBytes  = s->Bytes;
	if (OutLength)	*OutLength = s->Length;
	return AML_OK;
}

AMLStatus_e AML_StreamRevision(AMLStreamID_t Id, uint8_t *OutRevision)
{
	const AMLStreamSlot_t *s = GetSlot(Id);
	if (!s || !OutRevision)
		return s ? AML_ERR_BAD_ARG : AML_ERR_BAD_STREAM;
	*OutRevision = s->Revision;
	return AML_OK;
}

const char *AML_StatusString(AMLStatus_e Status)
{
	switch (Status) {
	case AML_OK:				return "ok";
	case AML_STOPPED:			return "stopped by callback";
	case AML_ERR_BAD_ARG:		return "bad argument";
	case AML_ERR_NO_FREE_STREAM:return "no free stream slot";
	case AML_ERR_BAD_STREAM:	return "stream not loaded";
	case AML_ERR_BAD_TABLE:		return "bad ACPI table";
	case AML_ERR_TRUNCATED:		return "truncated stream";
	case AML_ERR_BAD_OPCODE:	return "invalid opcode";
	case AML_ERR_BAD_PKGLEN:	return "invalid PkgLength";
	case AML_ERR_BAD_NAME:		return "invalid NameString";
	case AML_ERR_TOO_DEEP:		return "nesting too deep";
	case AML_ERR_NOT_FOUND:		return "not found";
	}
	return "unknown status";
}

/* ========================================================================= */
/*  Opcode syntax tables                                                     */
/* ========================================================================= */

/* Short operand names, used only inside the tables below. */
#define A_BY	AML_ARG_BYTE
#define A_WO	AML_ARG_WORD
#define A_DW	AML_ARG_DWORD
#define A_QW	AML_ARG_QWORD
#define A_STR	AML_ARG_STRING
#define A_NS	AML_ARG_NAMESTRING
#define A_TA	AML_ARG_TERMARG
#define A_TG	AML_ARG_TARGET
#define A_SN	AML_ARG_SUPERNAME
#define A_SM	AML_ARG_SIMPLENAME
#define A_DR	AML_ARG_DATAREF

#define NOARGS	(AML_ARG_NONE)
#define UNP(...) __VA_ARGS__

#define OP(Code, Nm, Grp, Fl, Var, Args)								\
	[Code] = { .Name = (Nm), .Group = (Grp), .Flags = (Fl),				\
			   .Variable = (Var), .Fixed = { UNP Args } }

#define DATA_OP(Code, Nm, Args)		OP(Code, Nm, AML_GRP_DATA, 0, AML_VAR_NONE, Args)
#define TERM_OP(Code, Nm, Args)		OP(Code, Nm, AML_GRP_TERM, 0, AML_VAR_NONE, Args)
#define BLOCK_OP(Code, Nm, Var, Args) \
	OP(Code, Nm, AML_GRP_TERM, AML_F_PKGLEN, Var, Args)

static const AMLOpInfo_t PrimaryOps[256] = {
	DATA_OP(ZeroOp,  "Zero",  NOARGS),
	DATA_OP(OneOp,   "One",   NOARGS),
	DATA_OP(OnesOp,  "Ones",  NOARGS),
	DATA_OP(BytePrefix,   "Byte",   (A_BY)),
	DATA_OP(WordPrefix,   "Word",   (A_WO)),
	DATA_OP(DWordPrefix,  "DWord",  (A_DW)),
	DATA_OP(QWordPrefix,  "QWord",  (A_QW)),
	DATA_OP(StringPrefix, "String", (A_STR)),

	TERM_OP(AliasOp,    "Alias",    (A_NS, A_NS)),
	TERM_OP(NameOp,     "Name",     (A_NS, A_DR)),
	TERM_OP(ExternalOp, "External", (A_NS, A_BY, A_BY)),

	BLOCK_OP(ScopeOp,      "Scope",      AML_VAR_TERMLIST,    (A_NS)),
	BLOCK_OP(BufferOp,     "Buffer",     AML_VAR_BYTELIST,    (A_TA)),
	BLOCK_OP(PackageOp,    "Package",    AML_VAR_PACKAGELIST, (A_BY)),
	BLOCK_OP(VarPackageOp, "VarPackage", AML_VAR_PACKAGELIST, (A_TA)),
	BLOCK_OP(MethodOp,     "Method",     AML_VAR_TERMLIST,    (A_NS, A_BY)),

	OP(Local0Op, "Local0", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local1Op, "Local1", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local2Op, "Local2", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local3Op, "Local3", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local4Op, "Local4", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local5Op, "Local5", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local6Op, "Local6", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Local7Op, "Local7", AML_GRP_LOCAL, 0, AML_VAR_NONE, NOARGS),
	OP(Arg0Op,   "Arg0",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg1Op,   "Arg1",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg2Op,   "Arg2",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg3Op,   "Arg3",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg4Op,   "Arg4",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg5Op,   "Arg5",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),
	OP(Arg6Op,   "Arg6",   AML_GRP_ARG,   0, AML_VAR_NONE, NOARGS),

	TERM_OP(StoreOp,     "Store",     (A_TA, A_SN)),
	TERM_OP(RefOfOp,     "RefOf",     (A_SN)),
	TERM_OP(AddOp,       "Add",       (A_TA, A_TA, A_TG)),
	TERM_OP(ConcatOp,    "Concat",    (A_TA, A_TA, A_TG)),
	TERM_OP(SubtractOp,  "Subtract",  (A_TA, A_TA, A_TG)),
	TERM_OP(IncrementOp, "Increment", (A_SN)),
	TERM_OP(DecrementOp, "Decrement", (A_SN)),
	TERM_OP(MultiplyOp,  "Multiply",  (A_TA, A_TA, A_TG)),
	TERM_OP(DivideOp,    "Divide",    (A_TA, A_TA, A_TG, A_TG)),
	TERM_OP(ShLeftOp,    "ShiftLeft", (A_TA, A_TA, A_TG)),
	TERM_OP(ShRightOp,   "ShiftRight",(A_TA, A_TA, A_TG)),
	TERM_OP(AndOp,       "And",       (A_TA, A_TA, A_TG)),
	TERM_OP(NandOp,      "Nand",      (A_TA, A_TA, A_TG)),
	TERM_OP(OrOp,        "Or",        (A_TA, A_TA, A_TG)),
	TERM_OP(NorOp,       "Nor",       (A_TA, A_TA, A_TG)),
	TERM_OP(XorOp,       "Xor",       (A_TA, A_TA, A_TG)),
	TERM_OP(NotOp,       "Not",       (A_TA, A_TG)),
	TERM_OP(FindSetLeftBitOp,  "FindSetLeftBit",  (A_TA, A_TG)),
	TERM_OP(FindSetRightBitOp, "FindSetRightBit", (A_TA, A_TG)),
	TERM_OP(DerefOfOp,   "DerefOf",   (A_TA)),
	TERM_OP(ConcatResOp, "ConcatRes", (A_TA, A_TA, A_TG)),
	TERM_OP(ModOp,       "Mod",       (A_TA, A_TA, A_TG)),
	TERM_OP(NotifyOp,    "Notify",    (A_SN, A_TA)),
	TERM_OP(SizeOfOp,    "SizeOf",    (A_SN)),
	TERM_OP(IndexOp,     "Index",     (A_TA, A_TA, A_TG)),
	TERM_OP(MatchOp,     "Match",     (A_TA, A_BY, A_TA, A_BY, A_TA, A_TA)),
	TERM_OP(CreateDWordFieldOp, "CreateDWordField", (A_TA, A_TA, A_NS)),
	TERM_OP(CreateWordFieldOp,  "CreateWordField",  (A_TA, A_TA, A_NS)),
	TERM_OP(CreateByteFieldOp,  "CreateByteField",  (A_TA, A_TA, A_NS)),
	TERM_OP(CreateBitFieldOp,   "CreateBitField",   (A_TA, A_TA, A_NS)),
	TERM_OP(CreateQWordFieldOp, "CreateQWordField", (A_TA, A_TA, A_NS)),
	TERM_OP(ObjectTypeOp, "ObjectType", (A_SN)),
	TERM_OP(LAndOp,      "LAnd",      (A_TA, A_TA)),
	TERM_OP(LOrOp,       "LOr",       (A_TA, A_TA)),
	TERM_OP(LNotOp,      "LNot",      (A_TA)),
	TERM_OP(LEqualOp,    "LEqual",    (A_TA, A_TA)),
	TERM_OP(LGreaterOp,  "LGreater",  (A_TA, A_TA)),
	TERM_OP(LLessOp,     "LLess",     (A_TA, A_TA)),
	TERM_OP(ToBufferOp,        "ToBuffer",        (A_TA, A_TG)),
	TERM_OP(ToDecimalStringOp, "ToDecimalString", (A_TA, A_TG)),
	TERM_OP(ToHexStringOp,     "ToHexString",     (A_TA, A_TG)),
	TERM_OP(ToIntegerOp,       "ToInteger",       (A_TA, A_TG)),
	TERM_OP(ToStringOp,  "ToString",  (A_TA, A_TA, A_TG)),
	TERM_OP(CopyObjectOp, "CopyObject", (A_TA, A_SM)),
	TERM_OP(MidOp,       "Mid",       (A_TA, A_TA, A_TA, A_TG)),
	TERM_OP(ContinueOp,  "Continue",  NOARGS),
	BLOCK_OP(IfOp,    "If",    AML_VAR_TERMLIST, (A_TA)),
	BLOCK_OP(ElseOp,  "Else",  AML_VAR_TERMLIST, NOARGS),
	BLOCK_OP(WhileOp, "While", AML_VAR_TERMLIST, (A_TA)),
	TERM_OP(NoopOp,      "Noop",      NOARGS),
	TERM_OP(ReturnOp,    "Return",    (A_TA)),
	TERM_OP(BreakOp,     "Break",     NOARGS),
	TERM_OP(BreakPointOp,"BreakPoint",NOARGS),
};

static const AMLOpInfo_t ExtendedOps[256] = {
	TERM_OP(MutexExtOpSuffix,       "Mutex",       (A_NS, A_BY)),
	TERM_OP(EventExtOpSuffix,       "Event",       (A_NS)),
	TERM_OP(CondRefExtOpSuffix,     "CondRefOf",   (A_SN, A_TG)),
	TERM_OP(CreateFieldExtOpSuffix, "CreateField", (A_TA, A_TA, A_TA, A_NS)),
	TERM_OP(LoadTableExtOpSuffix,   "LoadTable",   (A_TA, A_TA, A_TA, A_TA, A_TA, A_TA)),
	TERM_OP(LoadExtOpSuffix,        "Load",        (A_NS, A_SN)),
	TERM_OP(StallExtOpSuffix,       "Stall",       (A_TA)),
	TERM_OP(SleepExtOpSuffix,       "Sleep",       (A_TA)),
	TERM_OP(AcquireExtOpSuffix,     "Acquire",     (A_SN, A_WO)),
	TERM_OP(SignalExtOpSuffix,      "Signal",      (A_SN)),
	TERM_OP(WaitExtOpSuffix,        "Wait",        (A_SN, A_TA)),
	TERM_OP(ResetExtOpSuffix,       "Reset",       (A_SN)),
	TERM_OP(ReleaseExtOpSuffix,     "Release",     (A_SN)),
	TERM_OP(FromBCDExtOpSuffix,     "FromBCD",     (A_TA, A_TG)),
	TERM_OP(ToBCDExtOpSuffix,       "ToBCD",       (A_TA, A_TG)),
	DATA_OP(RevisionExtOpSuffix,    "Revision",    NOARGS),
	OP(DebugExtOpSuffix, "Debug", AML_GRP_DEBUG, 0, AML_VAR_NONE, NOARGS),
	TERM_OP(FatalExtOpSuffix,       "Fatal",       (A_BY, A_DW, A_TA)),
	DATA_OP(TimerExtOpSuffix,       "Timer",       NOARGS),
	TERM_OP(OpRegionExtOpSuffix,    "OpRegion",    (A_NS, A_BY, A_TA, A_TA)),
	TERM_OP(DataRegionExtOpSuffix,  "DataRegion",  (A_NS, A_TA, A_TA, A_TA)),

	BLOCK_OP(FieldExtOpSuffix,       "Field",       AML_VAR_FIELDLIST, (A_NS, A_BY)),
	BLOCK_OP(IndexFieldExtOpSuffix,  "IndexField",  AML_VAR_FIELDLIST, (A_NS, A_NS, A_BY)),
	BLOCK_OP(BankFieldExtOpSuffix,   "BankField",   AML_VAR_FIELDLIST, (A_NS, A_NS, A_TA, A_BY)),
	BLOCK_OP(DeviceExtOpSuffix,      "Device",      AML_VAR_TERMLIST,  (A_NS)),
	BLOCK_OP(ProcessorExtOpSuffix,   "Processor",   AML_VAR_TERMLIST,  (A_NS, A_BY, A_DW, A_BY)),
	BLOCK_OP(PowerResExtOpSuffix,    "PowerResource", AML_VAR_TERMLIST, (A_NS, A_BY, A_WO)),
	BLOCK_OP(ThermalZoneExtOpSuffix, "ThermalZone", AML_VAR_TERMLIST,  (A_NS)),
};

const AMLOpInfo_t *AML_LookupOp(uint8_t Opcode, int Extended)
{
	const AMLOpInfo_t *info = Extended ? &ExtendedOps[Opcode] : &PrimaryOps[Opcode];
	return info->Name ? info : NULL;
}

/* ========================================================================= */
/*  Low-level readers                                                        */
/*                                                                           */
/*  Invariant everywhere: *pos <= end <= stream length.                      */
/* ========================================================================= */

typedef struct {
	const uint8_t				*Base;
	size_t						Len;
	AMLStreamID_t				Id;
	const AMLWalkCallbacks_t	*Cb;
	void						*User;
} Walker_t;

static int IsLeadNameChar(uint8_t c)
{
	return (c >= 'A' && c <= 'Z') || c == '_';
}

static int IsNameChar(uint8_t c)
{
	return IsLeadNameChar(c) || (c >= '0' && c <= '9');
}

static int IsNameStart(uint8_t c)
{
	return IsLeadNameChar(c) || c == RootChar || c == ParentPrefixChar ||
		   c == DualNamePrefix || c == MultiNamePrefix;
}

static int SegValid(const uint8_t *s)
{
	return IsLeadNameChar(s[0]) && IsNameChar(s[1]) && IsNameChar(s[2]) && IsNameChar(s[3]);
}

static AMLStatus_e ReadName(const Walker_t *w, size_t *pos, size_t end, AMLName_t *out)
{
	size_t p = *pos;
	AMLName_t n = { NULL, 0, 0, 0 };
	size_t segs;

	if (p >= end)
		return AML_ERR_TRUNCATED;

	if (w->Base[p] == RootChar) {
		n.Root = 1;
		p++;
	} else {
		while (p < end && w->Base[p] == ParentPrefixChar) {
			if (n.Parents == 255)
				return AML_ERR_BAD_NAME;
			n.Parents++;
			p++;
		}
	}

	if (p >= end)
		return AML_ERR_TRUNCATED;

	switch (w->Base[p]) {
	case 0x00:				/* NullName */
		p++;
		segs = 0;
		break;
	case DualNamePrefix:
		p++;
		segs = 2;
		break;
	case MultiNamePrefix:
		p++;
		if (p >= end)
			return AML_ERR_TRUNCATED;
		segs = w->Base[p++];
		break;
	default:
		segs = 1;
		break;
	}

	if (segs) {
		if (segs * 4 > end - p)
			return AML_ERR_TRUNCATED;
		for (size_t i = 0; i < segs; i++)
			if (!SegValid(&w->Base[p + i * 4]))
				return AML_ERR_BAD_NAME;
		n.Segs = &w->Base[p];
		n.SegCount = (uint8_t)segs;
		p += segs * 4;
	}

	*out = n;
	*pos = p;
	return AML_OK;
}

static AMLStatus_e ReadInt(const Walker_t *w, size_t *pos, size_t end,
						   unsigned Bytes, uint64_t *out)
{
	size_t p = *pos;
	uint64_t v = 0;

	if (end - p < Bytes)
		return AML_ERR_TRUNCATED;
	for (unsigned i = 0; i < Bytes; i++)
		v |= (uint64_t)w->Base[p + i] << (8 * i);
	*out = v;
	*pos = p + Bytes;
	return AML_OK;
}

static AMLStatus_e SkipString(const Walker_t *w, size_t *pos, size_t end)
{
	size_t p = *pos;

	while (p < end && w->Base[p] != 0)
		p++;
	if (p >= end)
		return AML_ERR_TRUNCATED;
	*pos = p + 1;				/* consume the NUL */
	return AML_OK;
}

/* Decode a PkgLength as a plain number (used directly for field widths). */
static AMLStatus_e DecodePkgLength(const Walker_t *w, size_t *pos, size_t end, size_t *outLen)
{
	size_t p = *pos;
	uint8_t lead;
	unsigned follow;
	size_t len;

	if (p >= end)
		return AML_ERR_TRUNCATED;
	lead = w->Base[p];
	follow = lead >> 6;
	if (end - p < 1u + follow)
		return AML_ERR_TRUNCATED;

	if (follow == 0) {
		len = lead & 0x3F;
	} else {
		len = lead & 0x0F;
		for (unsigned i = 0; i < follow; i++)
			len |= (size_t)w->Base[p + 1 + i] << (4 + 8 * i);
	}
	*outLen = len;
	*pos = p + 1 + follow;
	return AML_OK;
}

/* Decode a PkgLength that delimits a term; returns the absolute end offset.
 * The length counts from the first PkgLength byte, so it must cover at least
 * the PkgLength bytes themselves and fit inside the enclosing range. */
static AMLStatus_e ReadPkgEnd(const Walker_t *w, size_t *pos, size_t end, size_t *outEnd)
{
	size_t start = *pos, len;
	AMLStatus_e st = DecodePkgLength(w, pos, end, &len);

	if (st)
		return st;
	if (len < *pos - start || len > end - start)
		return AML_ERR_BAD_PKGLEN;
	*outEnd = start + len;
	return AML_OK;
}

/* ========================================================================= */
/*  Names                                                                    */
/* ========================================================================= */

size_t AML_NameToString(const AMLName_t *N, char *Buf, size_t Cap)
{
	size_t n = 0;

	if (!N || !Buf || !Cap)
		return 0;

#define PUT(ch) do { if (n + 1 < Cap) Buf[n] = (char)(ch); n++; } while (0)
	if (N->Root)
		PUT('\\');
	for (unsigned i = 0; i < N->Parents; i++)
		PUT('^');
	for (unsigned s = 0; s < N->SegCount; s++) {
		if (s)
			PUT('.');
		for (unsigned j = 0; j < 4; j++)
			PUT(N->Segs[s * 4 + j]);
	}
#undef PUT

	Buf[n < Cap ? n : Cap - 1] = '\0';
	return n;
}

/* ========================================================================= */
/*  Walker                                                                   */
/* ========================================================================= */

static AMLStatus_e ParseTermList(const Walker_t *w, size_t *pos, size_t end, uint32_t depth);
static AMLStatus_e ParseFieldList(const Walker_t *w, size_t *pos, size_t end, uint32_t depth);

static void InitEvent(const Walker_t *w, AMLEvent_t *ev, AMLEventKind_e kind,
					  size_t offset, uint32_t depth)
{
	*ev = (AMLEvent_t){ 0 };
	ev->Kind	= kind;
	ev->Stream	= w->Id;
	ev->Depth	= depth;
	ev->Offset	= offset;
}

static AMLStatus_e Emit(const Walker_t *w, const AMLEvent_t *ev, AMLVerdict_e *verdict)
{
	AMLVerdict_e v = AML_WALK_CONTINUE;

	if (w->Cb && w->Cb->OnEvent)
		v = w->Cb->OnEvent(ev, w->User);
	if (verdict)
		*verdict = v;
	return (v == AML_WALK_STOP) ? AML_STOPPED : AML_OK;
}

/* Parse one term at *pos.
 *   calls - a bare NameString here is a method invocation (TermArg position)
 *           rather than a reference (Target/SuperName/DataRef position)
 *   ev    - non-NULL: report this term to the callback (statement level);
 *           NULL: just decode and skip it (operand level) */
static AMLStatus_e ParseTerm(const Walker_t *w, size_t *pos, size_t end, int calls,
							 uint32_t depth, AMLEvent_t *ev)
{
	AMLStatus_e st;
	size_t p = *pos, start = *pos;
	uint8_t op;

	if (depth > AML_MAX_DEPTH)
		return AML_ERR_TOO_DEEP;
	if (p >= end)
		return AML_ERR_TRUNCATED;

	op = w->Base[p];

	/* ---- NameString in term position --------------------------------- */
	if (IsNameStart(op)) {
		AMLName_t name;
		int arity = 0;

		st = ReadName(w, &p, end, &name);
		if (st)
			return st;

		if (calls && w->Cb && w->Cb->MethodArity) {
			arity = w->Cb->MethodArity(&name, w->User);
			if (arity < 0)
				arity = 0;
			if (arity > AML_MAX_METHOD_ARGS)
				arity = AML_MAX_METHOD_ARGS;
		}
		for (int i = 0; i < arity; i++) {
			st = ParseTerm(w, &p, end, 1, depth + 1, NULL);
			if (st)
				return st;
		}

		if (ev) {
			InitEvent(w, ev, AML_EV_CALL, start, depth);
			ev->Name		= name;
			ev->Imm[0]		= (uint64_t)arity;
			ev->BodyOffset	= p;
			ev->End			= p;
			st = Emit(w, ev, NULL);
			if (st)
				return st;
		}
		*pos = p;
		return AML_OK;
	}

	/* ---- Opcode ------------------------------------------------------- */
	{
		uint8_t opcode = op;
		int ext = 0;
		const AMLOpInfo_t *info;
		size_t limit = end, pkgEnd = 0;
		int namesSeen = 0;

		p++;
		if (op == ExtOpPrefix) {
			if (p >= end)
				return AML_ERR_TRUNCATED;
			opcode = w->Base[p++];
			ext = 1;
		}

		info = AML_LookupOp(opcode, ext);
		if (!info)
			return AML_ERR_BAD_OPCODE;

		if (info->Flags & AML_F_PKGLEN) {
			st = ReadPkgEnd(w, &p, end, &pkgEnd);
			if (st)
				return st;
			limit = pkgEnd;
		}

		if (ev) {
			InitEvent(w, ev, AML_EV_TERM, start, depth);
			ev->Info		= info;
			ev->Opcode		= opcode;
			ev->Extended	= (uint8_t)ext;
		}

		/* Fixed operands, in encoding order. */
		for (unsigned i = 0; i < AML_MAX_FIXED_ARGS && info->Fixed[i] != AML_ARG_NONE; i++) {
			if (ev)
				ev->ArgOffset[i] = p;

			switch (info->Fixed[i]) {
			case AML_ARG_BYTE:
			case AML_ARG_WORD:
			case AML_ARG_DWORD:
			case AML_ARG_QWORD: {
				unsigned n = (info->Fixed[i] == AML_ARG_BYTE)  ? 1 :
							 (info->Fixed[i] == AML_ARG_WORD)  ? 2 :
							 (info->Fixed[i] == AML_ARG_DWORD) ? 4 : 8;
				uint64_t v;

				st = ReadInt(w, &p, limit, n, &v);
				if (st)
					return st;
				if (ev)
					ev->Imm[i] = v;
				break;
			}
			case AML_ARG_STRING:
				st = SkipString(w, &p, limit);
				if (st)
					return st;
				break;
			case AML_ARG_NAMESTRING: {
				AMLName_t tmp;

				st = ReadName(w, &p, limit, &tmp);
				if (st)
					return st;
				if (ev) {
					if (namesSeen == 0)			ev->Name  = tmp;
					else if (namesSeen == 1)	ev->Name2 = tmp;
				}
				namesSeen++;
				break;
			}
			case AML_ARG_TERMARG:
				st = ParseTerm(w, &p, limit, 1, depth + 1, NULL);
				if (st)
					return st;
				break;
			default:	/* TARGET, SUPERNAME, SIMPLENAME, DATAREF: names are references */
				st = ParseTerm(w, &p, limit, 0, depth + 1, NULL);
				if (st)
					return st;
				break;
			}
		}

		if (ev) {
			ev->BodyOffset	= p;
			ev->End			= (info->Flags & AML_F_PKGLEN) ? pkgEnd : p;
		}

		/* Body */
		if (info->Flags & AML_F_PKGLEN) {
			int descend = 0;

			if (ev) {
				AMLVerdict_e v;

				st = Emit(w, ev, &v);
				if (st)
					return st;
				descend = (v != AML_WALK_SKIP);
			}

			if (descend) {
				if (info->Variable == AML_VAR_TERMLIST) {
					st = ParseTermList(w, &p, pkgEnd, depth + 1);
					if (st)
						return st;
				} else if (info->Variable == AML_VAR_FIELDLIST) {
					st = ParseFieldList(w, &p, pkgEnd, depth + 1);
					if (st)
						return st;
				}
				/* BYTELIST / PACKAGELIST: skipped by span; the caller can
				 * evaluate them later from BodyOffset..End. */
				p = pkgEnd;
				ev->Kind = AML_EV_TERM_END;
				st = Emit(w, ev, NULL);
				if (st)
					return st;
			} else {
				p = pkgEnd;
			}
		} else if (ev) {
			st = Emit(w, ev, NULL);
			if (st)
				return st;
		}
	}

	*pos = p;
	return AML_OK;
}

static AMLStatus_e ParseTermList(const Walker_t *w, size_t *pos, size_t end, uint32_t depth)
{
	size_t p = *pos;

	while (p < end) {
		AMLEvent_t ev;
		AMLStatus_e st = ParseTerm(w, &p, end, 1, depth, &ev);

		if (st)
			return st;
	}
	*pos = p;
	return AML_OK;
}

/* Field lists: NamedField / ReservedField / AccessField / ConnectField /
 * ExtendedAccessField. */
static AMLStatus_e ParseFieldList(const Walker_t *w, size_t *pos, size_t end, uint32_t depth)
{
	size_t p = *pos;

	while (p < end) {
		AMLEvent_t ev;
		AMLStatus_e st;
		size_t start = p, bits;
		uint8_t b = w->Base[p];

		InitEvent(w, &ev, AML_EV_FIELD, start, depth);

		switch (b) {
		case 0x00:		/* ReservedField */
			p++;
			st = DecodePkgLength(w, &p, end, &bits);
			if (st)
				return st;
			ev.FieldKind = AML_FIELD_RESERVED;
			ev.FieldBits = (uint32_t)bits;
			break;
		case 0x01:		/* AccessField */
			p++;
			if (end - p < 2)
				return AML_ERR_TRUNCATED;
			ev.Imm[0] = w->Base[p];
			ev.Imm[1] = w->Base[p + 1];
			p += 2;
			ev.FieldKind = AML_FIELD_ACCESS;
			break;
		case 0x02:		/* ConnectField: NameString or inline Buffer */
			p++;
			if (p >= end)
				return AML_ERR_TRUNCATED;
			if (w->Base[p] == BufferOp)
				st = ParseTerm(w, &p, end, 0, depth + 1, NULL);
			else
				st = ReadName(w, &p, end, &ev.Name);
			if (st)
				return st;
			ev.FieldKind = AML_FIELD_CONNECTION;
			break;
		case 0x03:		/* ExtendedAccessField */
			p++;
			if (end - p < 3)
				return AML_ERR_TRUNCATED;
			ev.Imm[0] = w->Base[p];
			ev.Imm[1] = w->Base[p + 1];
			ev.Imm[2] = w->Base[p + 2];
			p += 3;
			ev.FieldKind = AML_FIELD_EXT_ACCESS;
			break;
		default:		/* NamedField: NameSeg + PkgLength(bit width) */
			if (end - p < 4)
				return AML_ERR_TRUNCATED;
			if (!SegValid(&w->Base[p]))
				return AML_ERR_BAD_NAME;
			ev.Name.Segs = &w->Base[p];
			ev.Name.SegCount = 1;
			p += 4;
			st = DecodePkgLength(w, &p, end, &bits);
			if (st)
				return st;
			ev.FieldKind = AML_FIELD_NAMED;
			ev.FieldBits = (uint32_t)bits;
			break;
		}

		ev.BodyOffset = p;
		ev.End = p;
		st = Emit(w, &ev, NULL);
		if (st)
			return st;
	}
	*pos = p;
	return AML_OK;
}

/* ========================================================================= */
/*  Public walk entry points                                                 */
/* ========================================================================= */

AMLStatus_e AML_WalkRange(AMLStreamID_t Id, size_t Start, size_t End,
						  const AMLWalkCallbacks_t *Callbacks, void *User)
{
	const AMLStreamSlot_t *s = GetSlot(Id);
	Walker_t w;
	size_t p = Start;

	if (!s)
		return AML_ERR_BAD_STREAM;
	if (Start > End || End > s->Length)
		return AML_ERR_BAD_ARG;

	w.Base	= s->Bytes;
	w.Len	= s->Length;
	w.Id	= Id;
	w.Cb	= Callbacks;
	w.User	= User;

	return ParseTermList(&w, &p, End, 0);
}

AMLStatus_e AML_Walk(AMLStreamID_t Id, const AMLWalkCallbacks_t *Callbacks, void *User)
{
	const AMLStreamSlot_t *s = GetSlot(Id);

	if (!s)
		return AML_ERR_BAD_STREAM;
	return AML_WalkRange(Id, 0, s->Length, Callbacks, User);
}
