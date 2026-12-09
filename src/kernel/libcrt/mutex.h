#pragma once

#include "kernel/libcrt/math/int.h"

#ifdef MATH_INT_H
typedef uint8_t						*CommonMutex_t;
#else
typedef unsigned char				*CommonMutex_t;
#endif
#define InvalidMutex                NULL
#define MutexDisableFlag			((CommonMutex_t)0xA1ULL)
#define MutexEnableFlag				((CommonMutex_t)0x00ULL)
#define LockMutex(CM)				(CM) = MutexDisableFlag
#define UnlockMutex(CM)				(CM) = MutexEnableFlag
#define MutexPoll(Mtx)				while(Mtx == MutexDisableFlag){;}				LockMutex(Mtx)
#define InitMutex(Mtx)				CommonMutex_t Mtx = MutexEnableFlag;				LockMutex(Mtx)
#define InitStaticMutex(Mtx)		static __linkersection(.bss) CommonMutex_t Mtx
#define FreeStaticMutex(Mtx)		MutexPoll(Mtx)
#define FreeMutex(Mtx)				FreeStaticMutex(Mtx)

#define ExecutionGate(Mtx)			uint64_t fl;	__asm__ volatile("pushfq; popq %0;" : "=r"(fl) : : "cc", "memory");	\
										InitStaticMutex(Mtx);	MutexPoll(Mtx);	__cli();	LockMutex(Mtx)
#define OpenExecutionGate(Mtx)		UnlockMutex(Mtx);	__asm__ volatile("pushq %0; popfq" : : "r"(fl) : "cc", "memory")
#define GatedReturn(Mtx, ...)		OpenExecutionGate(Mtx);	return __VA_ARGS__
#define GatedExecution(Mtx, ...)	ExecutionGate(Mtx);	{__VA_ARGS__}	OpenExecutionGate(Mtx)