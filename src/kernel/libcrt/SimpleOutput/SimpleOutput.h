#pragma once

// #include "kernel/libcrt/def.h"
#include "kernel/services/Media/service.h"
#include "kernel/libcrt/memory/memory.h"

void va_DebugPrintf(const char *f, va_list ls);
void _DebugPrintf(const char *f, ...);