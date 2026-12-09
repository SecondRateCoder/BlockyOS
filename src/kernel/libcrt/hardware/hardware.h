#pragma once

#include "kernel/libcrt/math/int.h"
#include "kernel/libcrt/def.h"

LibAPI bool TestMSR(void);
LibAPI uint64_t ReadMSR(uint32_t msr);
LibAPI void WriteMSR(uint32_t msr, uint64_t value);

LibAPI uint32_t InstructionStep(uint64_t RIP);
LibAPI size_t DecodeX64Instruction(const uint8_t bytes[8], char *outStr, size_t outSize);

LibAPI bool _1GPageSupport(void);
LibAPI uint32_t GetMaxPhysicalAddressBits(void);
LibAPI __noinline bool IsCanonical(uint64_t addr);