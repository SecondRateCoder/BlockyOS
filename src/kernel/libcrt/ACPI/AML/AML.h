#pragma once

/*
 *  AML.h - ACPI Machine Language: opcode definitions, syntax descriptors,
 *          multi-stream registry and a bounds-checked term walker.
 *
 *  Assumes kernel/libcrt/def.h provides uint8_t/uint16_t/uint32_t/uint64_t,
 *  size_t and NULL (nothing else from libcrt/libc is required).
 *
 *  Notes on the encoding (ACPI spec ch. 20):
 *    - Primary opcodes (1 byte) and extended opcodes (0x5B + 1 byte) live in
 *      SEPARATE number spaces, so they have separate enums and tables.
 *    - LNotEqual / LLessEqual / LGreaterEqual are not opcodes: they are LNot
 *      followed by LEqual / LGreater / LLess, which the walker handles for free.
 *    - NameStrings (A-Z, '_', '\\', '^', 0x2E, 0x2F) are not table entries;
 *      they are parsed by the name reader.
 */

#include "kernel/libcrt/def.h"
#include "kernel/libcrt/ACPI/ACPI.h"

/* ------------------------------------------------------------------------- */
/*  Configuration                                                            */
/* ------------------------------------------------------------------------- */

#define AML_MAX_STREAMS		256		/* IDs are uint8_t, so 256 is the hard ceiling   */
#define AML_MAX_FIXED_ARGS	6		/* LoadTable and Match have the most (6)         */
#define AML_MAX_METHOD_ARGS	7

#ifndef AML_MAX_DEPTH
#define AML_MAX_DEPTH		32		/* recursion limit; each block level holds one
									   AMLEvent_t (~200 bytes) on the stack          */
#endif

#define AML_ACPI_HEADER_LEN	36		/* size of the System Description Table header   */

/* MethodFlags byte */
#define AML_METHOD_ARGC(F)			((F) & 0x07)
#define AML_METHOD_SERIALIZED(F)	(((F) >> 3) & 0x01)
#define AML_METHOD_SYNCLEVEL(F)		(((F) >> 4) & 0x0F)

/*  Opcodes                                                                  */

/* Primary (single byte) opcodes. */
enumdef(uint32_t, AMLOpcode_e){
	ZeroOp = 0x00, OneOp = 0x01, AliasOp = 0x06, NameOp = 0x08,
	BytePrefix = 0x0A, WordPrefix = 0x0B, DWordPrefix = 0x0C,
	StringPrefix = 0x0D, QWordPrefix = 0x0E,
	ScopeOp = 0x10, BufferOp = 0x11, PackageOp = 0x12, VarPackageOp = 0x13,
	MethodOp = 0x14, ExternalOp = 0x15,

	DualNamePrefix = 0x2E, MultiNamePrefix = 0x2F,
	ExtOpPrefix = 0x5B, RootChar = 0x5C, ParentPrefixChar = 0x5E,

	Local0Op = 0x60, Local1Op = 0x61, Local2Op = 0x62, Local3Op = 0x63,
	Local4Op = 0x64, Local5Op = 0x65, Local6Op = 0x66, Local7Op = 0x67,
	Arg0Op = 0x68, Arg1Op = 0x69, Arg2Op = 0x6A, Arg3Op = 0x6B,
	Arg4Op = 0x6C, Arg5Op = 0x6D, Arg6Op = 0x6E,

	StoreOp = 0x70, RefOfOp = 0x71, AddOp = 0x72, ConcatOp = 0x73,
	SubtractOp = 0x74, IncrementOp = 0x75, DecrementOp = 0x76, MultiplyOp = 0x77,
	DivideOp = 0x78, ShLeftOp = 0x79, ShRightOp = 0x7A, AndOp = 0x7B,
	NandOp = 0x7C, OrOp = 0x7D, NorOp = 0x7E, XorOp = 0x7F,
	NotOp = 0x80, FindSetLeftBitOp = 0x81, FindSetRightBitOp = 0x82,
	DerefOfOp = 0x83, ConcatResOp = 0x84, ModOp = 0x85, NotifyOp = 0x86,
	SizeOfOp = 0x87, IndexOp = 0x88, MatchOp = 0x89,
	CreateDWordFieldOp = 0x8A, CreateWordFieldOp = 0x8B, CreateByteFieldOp = 0x8C,
	CreateBitFieldOp = 0x8D, ObjectTypeOp = 0x8E, CreateQWordFieldOp = 0x8F,
	LAndOp = 0x90, LOrOp = 0x91, LNotOp = 0x92,
	LEqualOp = 0x93, LGreaterOp = 0x94, LLessOp = 0x95,
	ToBufferOp = 0x96, ToDecimalStringOp = 0x97, ToHexStringOp = 0x98,
	ToIntegerOp = 0x99, ToStringOp = 0x9C, CopyObjectOp = 0x9D, MidOp = 0x9E,
	ContinueOp = 0x9F, IfOp = 0xA0, ElseOp = 0xA1, WhileOp = 0xA2,
	NoopOp = 0xA3, ReturnOp = 0xA4, BreakOp = 0xA5,
	BreakPointOp = 0xCC, OnesOp = 0xFF
};

/* Extended opcodes: the byte that follows ExtOpPrefix (0x5B). */
enumdef(uint32_t, AMLExtOpcode_e){
	MutexExtOpSuffix = 0x01, EventExtOpSuffix = 0x02,
	CondRefExtOpSuffix = 0x12, CreateFieldExtOpSuffix = 0x13,
	LoadTableExtOpSuffix = 0x1F, LoadExtOpSuffix = 0x20,
	StallExtOpSuffix = 0x21, SleepExtOpSuffix = 0x22,
	AcquireExtOpSuffix = 0x23, SignalExtOpSuffix = 0x24,
	WaitExtOpSuffix = 0x25, ResetExtOpSuffix = 0x26, ReleaseExtOpSuffix = 0x27,
	FromBCDExtOpSuffix = 0x28, ToBCDExtOpSuffix = 0x29,
	RevisionExtOpSuffix = 0x30, DebugExtOpSuffix = 0x31,
	FatalExtOpSuffix = 0x32, TimerExtOpSuffix = 0x33,
	OpRegionExtOpSuffix = 0x80, FieldExtOpSuffix = 0x81, DeviceExtOpSuffix = 0x82,
	ProcessorExtOpSuffix = 0x83, PowerResExtOpSuffix = 0x84,
	ThermalZoneExtOpSuffix = 0x85, IndexFieldExtOpSuffix = 0x86,
	BankFieldExtOpSuffix = 0x87, DataRegionExtOpSuffix = 0x88
};

/*  Syntax descriptors                                                       */

enumdef(uint32_t, AMLGroup_e){
	AML_GRP_INVALID = 0,
	AML_GRP_DATA,		/* constants and computational data            */
	AML_GRP_TERM,		/* statements, operators, declarations         */
	AML_GRP_LOCAL,		/* Local0..Local7                              */
	AML_GRP_ARG,		/* Arg0..Arg6                                  */
	AML_GRP_DEBUG		/* Debug object                                */
};

/* Kinds of fixed operand, in encoding order. Each value is distinct (not a bitmask). */
enumdef(uint32_t, AMLArgKind_e){
	AML_ARG_NONE = 0,	/* list terminator                             */
	AML_ARG_BYTE,
	AML_ARG_WORD,
	AML_ARG_DWORD,
	AML_ARG_QWORD,
	AML_ARG_STRING,		/* NUL-terminated ASCII                        */
	AML_ARG_NAMESTRING,
	AML_ARG_TERMARG,	/* expression; a bare name is a method call    */
	AML_ARG_TARGET,		/* store target; 0x00 = none                   */
	AML_ARG_SUPERNAME,	/* name, Arg/Local, Debug, Index/RefOf/DerefOf */
	AML_ARG_SIMPLENAME,
	AML_ARG_DATAREF		/* DataRefObject (Name's value)                */
};

/* What follows the fixed operands, up to the end of the PkgLength span. */
enumdef(uint32_t, AMLVarKind_e){
	AML_VAR_NONE = 0,
	AML_VAR_TERMLIST,
	AML_VAR_BYTELIST,
	AML_VAR_PACKAGELIST,
	AML_VAR_FIELDLIST
};

#define AML_F_PKGLEN	0x01	/* a PkgLength follows the opcode */

typedef struct{
	const char	*Name;							/* NULL => not a valid opcode */
	uint8_t		Group;							/* AMLGroup_e                 */
	uint8_t		Flags;							/* AML_F_*                    */
	uint8_t		Variable;						/* AMLVarKind_e               */
	uint8_t		Fixed[AML_MAX_FIXED_ARGS];		/* AMLArgKind_e, AML_ARG_NONE-terminated */
}AMLOpInfo_t;

/* Returns the descriptor, or NULL if the byte is not a valid opcode.
 * Extended != 0 looks in the 0x5B-prefixed table. */
LibAPI const AMLOpInfo_t *AML_LookupOp(uint8_t Opcode, int Extended);

/* ------------------------------------------------------------------------- */
/*  Status codes                                                             */
/* ------------------------------------------------------------------------- */

enumdef(uint32_t, AMLStatus_e){
	AML_OK					=  0,
	AML_STOPPED				=  1,	/* a callback returned AML_WALK_STOP (not an error) */
	AML_ERR_BAD_ARG			= -1,
	AML_ERR_NO_FREE_STREAM	= -2,
	AML_ERR_BAD_STREAM		= -3,	/* ID not loaded                                     */
	AML_ERR_BAD_TABLE		= -4,	/* bad signature, length or checksum                 */
	AML_ERR_TRUNCATED		= -5,
	AML_ERR_BAD_OPCODE		= -6,
	AML_ERR_BAD_PKGLEN		= -7,
	AML_ERR_BAD_NAME		= -8,
	AML_ERR_TOO_DEEP		= -9,
	AML_ERR_NOT_FOUND		= -10
};

LibAPI const char *AML_StatusString(AMLStatus_e Status);

/* ------------------------------------------------------------------------- */
/*  Stream registry                                                          */
/* ------------------------------------------------------------------------- */

typedef uint8_t AMLStreamID_t;

/* Register a raw AML byte stream. AML.c stores a copy of the POINTER (and
 * length) in its own table and hands back an ID; the bytes themselves are not
 * copied, so they must stay valid until AML_StreamUnload(). */
LibAPI AMLStatus_e AML_StreamLoad(const uint8_t *Bytes, size_t Length, AMLStreamID_t *OutId);

/* Register the AML body of a DSDT/SSDT/PSDT. Validates signature, length and
 * checksum, skips the 36-byte header, and records the table revision. */
LibAPI AMLStatus_e AML_StreamLoadTable(const void *Table, size_t Available, AMLStreamID_t *OutId);

LibAPI AMLStatus_e AML_StreamUnload(AMLStreamID_t Id);
LibAPI int AML_StreamIsLoaded(AMLStreamID_t Id);
LibAPI size_t AML_StreamCount(void);

/* Retrieve the stored pointer/length (either out-param may be NULL). */
LibAPI AMLStatus_e AML_StreamGet(AMLStreamID_t Id, const uint8_t **OutBytes, size_t *OutLength);

/* Table revision (>= 2 means 64-bit integers). Raw streams report 2. */
LibAPI AMLStatus_e AML_StreamRevision(AMLStreamID_t Id, uint8_t *OutRevision);

/* ------------------------------------------------------------------------- */
/*  Walker                                                                   */
/* ------------------------------------------------------------------------- */

/* A decoded NameString. Segs points INTO the stream (4 bytes per segment). */
typedef struct {
	const uint8_t	*Segs;
	uint8_t			Root;		/* leading '\'                 */
	uint8_t			Parents;	/* number of leading '^'       */
	uint8_t			SegCount;	/* 0 = NullName                */
}AMLName_t;

/* Formats e.g. "\_SB_.PCI0". Returns the length the full string needs
 * (excluding NUL, snprintf-style); the output is always NUL-terminated. */
LibAPI size_t AML_NameToString(const AMLName_t *Name, char *Buf, size_t Cap);

enumdef(uint32_t, AMLEventKind_e){
	AML_EV_TERM = 0,	/* a statement, after its fixed operands were decoded       */
	AML_EV_TERM_END,	/* end of a block whose body was descended into             */
	AML_EV_CALL,		/* bare NameString at statement level (method invocation)   */
	AML_EV_FIELD		/* one entry of a Field/IndexField/BankField list           */
};

enumdef(uint32_t, AMLFieldKind_e){
	AML_FIELD_NONE = 0,
	AML_FIELD_NAMED,		/* Name + FieldBits                                       */
	AML_FIELD_RESERVED,		/* FieldBits                                              */
	AML_FIELD_ACCESS,		/* Imm[0]=AccessType Imm[1]=AccessAttrib                  */
	AML_FIELD_EXT_ACCESS,	/* Imm[0]=AccessType Imm[1]=ExtAttrib Imm[2]=AccessLength */
	AML_FIELD_CONNECTION	/* Name (if a NameString); otherwise inline Buffer        */
};

typedef struct{
	AMLEventKind_e		Kind;
	AMLStreamID_t		Stream;
	uint8_t				Extended;		/* opcode was 0x5B-prefixed                      */
	uint8_t				Opcode;			/* opcode byte (the suffix, if Extended)         */
	uint8_t				FieldKind;		/* AMLFieldKind_e, for AML_EV_FIELD              */
	uint32_t			Depth;			/* block nesting depth (0 = top level)           */
	uint32_t			FieldBits;
	const AMLOpInfo_t	*Info;			/* NULL for CALL / FIELD events                  */

	size_t				Offset;			/* offset of the first opcode byte               */
	size_t				BodyOffset;		/* first byte after the fixed operands           */
	size_t				End;			/* one past the term (PkgLength span, or after
										   the operands for terms without a body)        */

	/* Per fixed operand (index = position in Info->Fixed):
	 *   ArgOffset - where the operand starts (feed to AML_WalkRange or your own
	 *               evaluator for deferred evaluation: OpRegion offsets, Name
	 *               values, ...)
	 *   Imm       - value for BYTE/WORD/DWORD/QWORD operands
	 * For AML_EV_CALL, Imm[0] is the argument count that was consumed. */
	size_t				ArgOffset[AML_MAX_FIXED_ARGS];
	uint64_t			Imm[AML_MAX_FIXED_ARGS];

	/* First / second NameString operand. e.g. Scope/Device/Method/Name: Name;
	 * Alias: Name = source, Name2 = new alias; IndexField: Name = index, Name2 = data.
	 * For AML_EV_CALL: the called name. For named FIELD entries: the 1-segment name. */
	AMLName_t			Name;
	AMLName_t			Name2;
}AMLEvent_t;

enumdef(uint32_t, AMLVerdict_e){
	AML_WALK_CONTINUE = 0,	/* descend into the body (if any)                         */
	AML_WALK_SKIP,			/* do not descend; continue after this term               */
	AML_WALK_STOP			/* abort the walk; AML_Walk returns AML_STOPPED           */
};

typedef struct{
	/* Called for every statement/field. AML_EV_TERM_END is delivered only for
	 * blocks that were descended into (verdict AML_WALK_CONTINUE). */
	AMLVerdict_e (*OnEvent)(const AMLEvent_t *Event, void *User);

	/* Optional. Return the argument count of the method `Name` resolves to, or
	 * a negative value if unknown (treated as 0). A NameString in expression
	 * position cannot be skipped correctly without this - the number of
	 * TermArgs that follow depends on the callee's declaration. */
	int (*MethodArity)(const AMLName_t *Name, void *User);
}AMLWalkCallbacks_t;

/* Walk every term of a stream. Method bodies are only descended if the
 * callback returns AML_WALK_CONTINUE for the Method event, so a loader would
 * normally return AML_WALK_SKIP for MethodOp and run the body later through
 * AML_WalkRange (BodyOffset .. End from that event). */
LibAPI AMLStatus_e AML_Walk(AMLStreamID_t Id, const AMLWalkCallbacks_t *Callbacks, void *User);

/* Walk the byte range [Start, End) of a stream as a TermList. */
LibAPI AMLStatus_e AML_WalkRange(AMLStreamID_t Id, size_t Start, size_t End, const AMLWalkCallbacks_t *Callbacks, void *User);