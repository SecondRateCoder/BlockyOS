#pragma once

#include "tools.h"

#define GPTsig "EFI PART"
#define GPT_LBA 1

#define DefaultRawDiskSize (512)

typedef uint64_t LBA;

typedef struct DiskGPT_t{
	char sig[8];
	uint32_t rev;
	uint32_t hSize;
	uint32_t hChecksum;
	uint32_t r;
	LBA localLBA;
	LBA alternateLBA;
	LBA fUsable;
	LBA lUsable;
	_GUID dGUID;
	LBA partEntryLoc;
	uint32_t nPartEntries;
	uint32_t partEntrySize;
	uint32_t partArrayChecksum;
}__attribute__((packed)) DiskGPT_t;
typedef struct DiskGPTPartitionD_t{
	_GUID GUID;
	_GUID uGUID;
	LBA sLBA;
	LBA eLBA;
	uint64_t attr;
	GPTeNSTR name;
}__attribute__((packed)) DiskGPTPartitionD_t;

typedef struct partdim{
	DiskGPTPartitionD_t e;
	LBA base, high;
}partdim;

typedef struct rawenv_t{
    /// @brief If true then the Interface is a Block IO Interface;
    FILE *file;
	char *path;
	LBA Partition;
    uint32_t CalcBlock, ConfBlock, RealBlock;
#ifdef _DEBUG
    bool EnableVerbose;
#endif
}rawenv_t, *rawenv;

void EnableVerbose(rawenv re);
void DisableVerbose(rawenv re);

uint32_t getblocksize(rawenv re);
void setblocksize(rawenv re, uint32_t new);

rawenv startup(char *path, LBA PartitionBase, uint32_t configuredBlockSize);

void writebytes(rawenv re, void *data, uint64_t bytepos, uint64_t nbytes);
void writeblocks(rawenv re, void *data, LBA pos, uint64_t bytes);

void *readbytes(rawenv re, LBA pos, uint16_t offset, uint64_t nbytes);
void *readblocks(rawenv re, LBA pos, uint64_t bytes);

void dispose(rawenv re);