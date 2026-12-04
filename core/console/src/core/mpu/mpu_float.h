/* -*- coding: utf-8 -*-
 * vim: filetype=cpp
 *
 * This source file is subject to the MIT License
 * that is bundled with this package in the file LICENSE.txt.
 * It is also available through the Internet at this address:
 * https://opensource.org/license/mit
 *
 * @author	Sebastien LEGRAND
 * @license	MIT License
 *
 * @brief	Virtual Console - MPU float unit: binary32 with the rules of 11 3.4
 *
 * Every function works on raw 32-bit words and gives the same bits on every host:
 * subnormal inputs read as a zero of the same sign, a subnormal result is flushed to a zero of
 * the same sign (tininess after rounding), every NaN result is the canonical NaN, and the sticky
 * flags NV / DZ / OF are or-ed into `flags`. The host must use the default float environment
 * (round to nearest even, no flush to zero); the MPU sources are built with -ffp-contract=off.
 */
#pragma once

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"


namespace vc::mpu {

// sr bits: the condition flags of the last compare (11 3.3)
constexpr u32 SR_N = 0x1;
constexpr u32 SR_Z = 0x2;
constexpr u32 SR_U = 0x4;

// sr bits: the sticky flags, at the same place as in MPU_STATUS (11 3.4, 3.6)
constexpr u32 SR_NV = MPU_STATUS_NV;
constexpr u32 SR_DZ = MPU_STATUS_DZ;
constexpr u32 SR_OF = MPU_STATUS_OF;
constexpr u32 SR_STICKY = SR_NV | SR_DZ | SR_OF;

constexpr u32 CANONICAL_NAN = 0x7FC0'0000;

// arithmetic: inputs read as floats, a float result written (11 3.4)
u32 fadd(u32 a, u32 b, u32& flags);
u32 fsub(u32 a, u32 b, u32& flags);
u32 fmul(u32 a, u32 b, u32& flags);
u32 fmac(u32 d, u32 a, u32 b, u32& flags);     //< d + a * b, one rounding
u32 fmsc(u32 d, u32 a, u32 b, u32& flags);     //< d - a * b, one rounding
u32 fmin(u32 a, u32 b, u32& flags);
u32 fmax(u32 a, u32 b, u32& flags);
u32 ffloor(u32 a, u32& flags);
u32 ffrac(u32 a, u32& flags);                   //< a - floor(a), rounded (may give 1.0)

// special functions (11 3.5): correctly rounded, except frsqrt = round(1 / round(sqrt(a))).
// x / 0 and 1 / sqrt(0) set DZ (x finite and nonzero); a negative sqrt sets NV
u32 fdiv(u32 a, u32 b, u32& flags);
u32 frcp(u32 a, u32& flags);
u32 fsqrt(u32 a, u32& flags);
u32 frsqrt(u32 a, u32& flags);

// sine / cosine from the table, exactly as 11 3.5.1 (mpu_sin_table.h); NaN or inf: NaN and NV
u32 fsin(u32 a, u32& flags);
u32 fcos(u32 a, u32& flags);

// compare: the condition bits SR_N / SR_Z / SR_U; a NaN input sets NV
u32 fcmp(u32 a, u32 b, u32& flags);

// bit operations: never flush, never touch a NaN, never set a flag
constexpr u32 fneg(u32 a) { return a ^ 0x8000'0000; }
constexpr u32 fabs(u32 a) { return a & 0x7FFF'FFFF; }
constexpr u32 fpack(u32 a, u32 b) { return (a & 0xFFFF) | (b << 16); }

// conversions (11 3.5): float to signed fixed-point with n fraction bits, rounded to nearest even,
// clamped (a clamp or a NaN sets NV, NaN gives 0); fixed-point to float
u32 fcvtX32(u32 a, u32 n, u32& flags);          //< n = 0 to 31
u32 fcvtX16(u32 a, u32 n, u32& flags);          //< n = 0 to 15, sign-extended
u32 fcvtF32(u32 a, u32 n);                      //< 32-bit signed, n = 0 to 31, rounded
u32 fcvtF16(u32 a, u32 n);                      //< low 16 bits, n = 0 to 15, exact
u32 fcvtF16h(u32 a, u32 n);                     //< high 16 bits, n = 0 to 15, exact

} // namespace vc::mpu
