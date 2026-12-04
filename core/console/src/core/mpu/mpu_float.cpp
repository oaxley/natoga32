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
 * @brief	Virtual Console - MPU float unit (11 3.4)
 *
 * The host computes in binary32 with IEEE gradual underflow, then each result is post-processed:
 * NaN -> canonical, subnormal -> flushed. Tininess is after rounding (11 3.4): when the host gives
 * +-2^-126, the exact value (a double product plus TwoSum, no rounding) decides whether it is kept.
 * The flags are found from the operands and the result, not from the host FPU.
 */

// standard library headers
#include <bit>
#include <cmath>

// program-specific headers
#include "core/mpu/mpu_float.h"
#include "core/mpu/mpu_sin_table.h"


namespace vc::mpu {

namespace {

constexpr u32 SIGN = 0x8000'0000;
constexpr u32 EXP_MASK = 0x7F80'0000;
constexpr u32 FRAC_MASK = 0x007F'FFFF;
constexpr u32 MIN_NORMAL = 0x0080'0000;         // 2^-126

// smallest exact value that rounds to 2^-126 with an unbounded exponent: 2^-126 - 2^-151 (a tie
// between 2^-126 - 2^-150 and 2^-126 goes to 2^-126, the even one)
const double TINY_LIMIT = std::ldexp(1.0, -126) - std::ldexp(1.0, -151);

bool isNaN(u32 a) { return (a & EXP_MASK) == EXP_MASK && (a & FRAC_MASK) != 0; }
bool isInf(u32 a) { return (a & ~SIGN) == EXP_MASK; }

// input rule: a subnormal reads as a zero of the same sign
float in(u32 a)
{
    if ((a & EXP_MASK) == 0) {
        a &= SIGN;
    }
    return std::bit_cast<float>(a);
}

// an exact value held as hi + lo (two doubles, |lo| <= ulp(hi) / 2)
struct Exact
{
    double hi = 0.0;
    double lo = 0.0;
};

// true when the exact value |v| is at least TINY_LIMIT: it rounds to 2^-126 (11 3.4)
bool roundsToMinNormal(Exact v)
{
    if (v.hi < 0.0 || (v.hi == 0.0 && v.lo < 0.0)) {
        v.hi = -v.hi;
        v.lo = -v.lo;
    }
    if (v.hi > 2.0 * TINY_LIMIT || v.hi < 0.5 * TINY_LIMIT) {
        return v.hi >= TINY_LIMIT;
    }
    double d = v.hi - TINY_LIMIT;               // exact (Sterbenz)
    return d > 0.0 || (d == 0.0 && v.lo >= 0.0);
}

// exact a * b + c of three binary32: the product is exact in double, the sum is split by TwoSum
Exact exactFma(float a, float b, float c)
{
    double p = static_cast<double>(a) * static_cast<double>(b);
    double z = static_cast<double>(c);
    double s = p + z;
    double bp = s - p;
    double lo = (p - (s - bp)) + (z - bp);
    return { s, lo };
}

// output rule for a result `r` of operands that are not NaN. `any_inf` = an operand is infinite
// (then an infinite result is no overflow). `exact` gives the exact value, used only when the host
// gives +-2^-126: it rounds [2^-126 - 2^-150, 2^-126) up through its subnormals, but with an
// unbounded exponent only [2^-126 - 2^-151, 2^-126) rounds to 2^-126. A subnormal host result is
// always below that limit, so it is flushed
template <typename ExactFn>
u32 out(float r, bool any_inf, u32& flags, ExactFn exact)
{
    u32 bits = std::bit_cast<u32>(r);
    if (std::isnan(r)) {
        flags |= SR_NV;                         // 0 x inf, inf - inf, ...
        return CANONICAL_NAN;
    }
    if (isInf(bits)) {
        if (!any_inf) {
            flags |= SR_OF;
        }
        return bits;
    }
    if ((bits & ~SIGN) == MIN_NORMAL && !roundsToMinNormal(exact())) {
        return bits & SIGN;                     // tiny before the host's denormal rounding
    }
    if ((bits & EXP_MASK) == 0) {
        return bits & SIGN;                     // subnormal: flushed to a zero of the same sign
    }
    return bits;
}

u32 out(float r, bool any_inf, u32& flags)
{
    // r is exact: the caller's operation is exact near 2^-126 (sum of two binary32)
    return out(r, any_inf, flags, [r] { return Exact{ static_cast<double>(r), 0.0 }; });
}

} // namespace

u32 fadd(u32 a, u32 b, u32& flags)
{
    if (isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    // the sum of two binary32 (subnormals flushed) is a multiple of 2^-149: exact near 2^-126
    return out(in(a) + in(b), isInf(a) || isInf(b), flags);
}

u32 fsub(u32 a, u32 b, u32& flags)
{
    return fadd(a, fneg(b), flags);
}

u32 fmul(u32 a, u32 b, u32& flags)
{
    if (isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    float x = in(a), y = in(b);
    return out(x * y, isInf(a) || isInf(b), flags,
               [=] { return exactFma(x, y, 0.0f); });
}

u32 fmac(u32 d, u32 a, u32 b, u32& flags)
{
    if (isNaN(d) || isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    float x = in(a), y = in(b), z = in(d);
    return out(std::fma(x, y, z), isInf(d) || isInf(a) || isInf(b), flags,
               [=] { return exactFma(x, y, z); });
}

u32 fmsc(u32 d, u32 a, u32 b, u32& flags)
{
    return fmac(d, fneg(a), b, flags);
}

namespace {

// fmin / fmax: -0 < +0, a NaN input gives the canonical NaN and NV
u32 minMax(u32 a, u32 b, u32& flags, bool want_min)
{
    if (isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    u32 x = std::bit_cast<u32>(in(a)), y = std::bit_cast<u32>(in(b));
    float fx = std::bit_cast<float>(x), fy = std::bit_cast<float>(y);
    bool x_less = fx < fy || (fx == fy && (x & SIGN) && !(y & SIGN));
    return x_less == want_min ? x : y;
}

} // namespace

u32 fmin(u32 a, u32 b, u32& flags) { return minMax(a, b, flags, true); }
u32 fmax(u32 a, u32 b, u32& flags) { return minMax(a, b, flags, false); }

u32 ffloor(u32 a, u32& flags)
{
    if (isNaN(a)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    return std::bit_cast<u32>(std::floor(in(a)));     // exact, never subnormal
}

u32 ffrac(u32 a, u32& flags)
{
    if (isNaN(a)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    float x = in(a);
    // x - floor(x) is in [0, 1]; inf - inf gives NaN (NV). Never tiny: |x| < 2^-126 is 0
    return out(x - std::floor(x), false, flags);
}

u32 fdiv(u32 a, u32 b, u32& flags)
{
    if (isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    float x = in(a), y = in(b);
    if (y == 0.0f && x != 0.0f && !isInf(a)) {
        flags |= SR_DZ;                         // finite nonzero / 0: a signed infinity
        return ((a ^ b) & SIGN) | EXP_MASK;
    }
    // 0 / 0 and inf / inf give a host NaN (NV); inf / 0 is inf without DZ (any_inf)
    return out(x / y, isInf(a) || isInf(b), flags, [=] {
        // exact quotient as hi + lo: the double quotient, then the exact remainder (fma) over y
        double q = static_cast<double>(x) / static_cast<double>(y);
        double r = std::fma(-q, static_cast<double>(y), static_cast<double>(x));
        return Exact{ q, r / static_cast<double>(y) };
    });
}

u32 frcp(u32 a, u32& flags)
{
    return fdiv(std::bit_cast<u32>(1.0f), a, flags);
}

u32 fsqrt(u32 a, u32& flags)
{
    if (isNaN(a)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    // a negative input gives a host NaN (NV); -0 gives -0; never tiny (the smallest input is
    // 2^-126, its root 2^-63)
    return out(std::sqrt(in(a)), isInf(a), flags);
}

u32 frsqrt(u32 a, u32& flags)
{
    // round(1 / round(sqrt(a))): +-0 gives +-inf and DZ, +inf gives +0
    u32 s = fsqrt(a, flags);
    return isNaN(s) ? s : fdiv(std::bit_cast<u32>(1.0f), s, flags);
}

namespace {

// steps 2 to 6 of 11 3.5.1 from t (in turns), each step one MPU binary32 rounding
u32 sinTurns(u32 t)
{
    u32 unused = 0;                             // no step can set a flag: inputs are finite
    u32 u = ffrac(t, unused);
    if (u == std::bit_cast<u32>(1.0f)) {
        u = 0;
    }
    const float p = std::bit_cast<float>(u) * 4096.0f;     // exact
    const u32 i = static_cast<u32>(p);                     // floor: p >= 0
    const u32 f = std::bit_cast<u32>(p - static_cast<float>(i));    // exact
    const u32 q = i >> 10;
    const u32 j = i & 1023;

    const u32 base = (q & 1) == 0 ? MPU_SIN_TABLE[j] : MPU_SIN_TABLE[1024 - j];
    const u32 other = (q & 1) == 0 ? MPU_SIN_TABLE[j + 1] : MPU_SIN_TABLE[1023 - j];
    const u32 d = fsub(other, base, unused);
    const u32 v = fmac(base, f, d, unused);
    return q >= 2 ? fneg(v) : v;
}

} // namespace

u32 fsin(u32 a, u32& flags)
{
    if (isNaN(a) || isInf(a)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    u32 unused = 0;
    return sinTurns(fmul(a, SIN_INV_2PI, unused));
}

u32 fcos(u32 a, u32& flags)
{
    if (isNaN(a) || isInf(a)) {
        flags |= SR_NV;
        return CANONICAL_NAN;
    }
    u32 unused = 0;
    const u32 t = fmul(a, SIN_INV_2PI, unused);
    return sinTurns(fadd(t, std::bit_cast<u32>(0.25f), unused));
}

u32 fcmp(u32 a, u32 b, u32& flags)
{
    if (isNaN(a) || isNaN(b)) {
        flags |= SR_NV;
        return SR_U;
    }
    float x = in(a), y = in(b);
    if (x < y) {
        return SR_N;
    }
    return x == y ? SR_Z : 0;
}

namespace {

// round to nearest, ties to even, without the host rounding mode; |x| < 2^53
double roundEven(double x)
{
    double r = std::floor(x);
    double diff = x - r;                        // exact
    if (diff > 0.5 || (diff == 0.5 && std::fmod(r, 2.0) != 0.0)) {
        r += 1.0;
    }
    return r;
}

// float -> signed fixed-point of `bits` bits with n fraction bits, clamped
i32 toFixed(u32 a, u32 n, int bits, u32& flags)
{
    if (isNaN(a)) {
        flags |= SR_NV;
        return 0;
    }
    const double hi = std::ldexp(1.0, bits - 1) - 1.0;
    const double lo = -std::ldexp(1.0, bits - 1);
    double x = static_cast<double>(in(a)) * std::ldexp(1.0, static_cast<int>(n));     // exact
    if (std::isinf(x) || x > hi + 1.0 || x < lo - 1.0) {
        flags |= SR_NV;
        return static_cast<i32>(x > 0 ? hi : lo);
    }
    double r = roundEven(x);
    if (r > hi) {
        flags |= SR_NV;
        return static_cast<i32>(hi);
    }
    if (r < lo) {
        flags |= SR_NV;
        return static_cast<i32>(lo);
    }
    return static_cast<i32>(r);
}

// signed value v with n fraction bits -> float, one rounding (v * 2^-n is exact in double)
u32 fromFixed(i32 v, u32 n)
{
    double x = static_cast<double>(v) * std::ldexp(1.0, -static_cast<int>(n));
    return std::bit_cast<u32>(static_cast<float>(x));   // |x| >= 2^-31: never subnormal
}

} // namespace

u32 fcvtX32(u32 a, u32 n, u32& flags)
{
    return static_cast<u32>(toFixed(a, n, 32, flags));
}

u32 fcvtX16(u32 a, u32 n, u32& flags)
{
    return static_cast<u32>(toFixed(a, n, 16, flags));         // sign-extended
}

u32 fcvtF32(u32 a, u32 n)
{
    return fromFixed(static_cast<i32>(a), n);
}

u32 fcvtF16(u32 a, u32 n)
{
    return fromFixed(static_cast<i16>(a & 0xFFFF), n);
}

u32 fcvtF16h(u32 a, u32 n)
{
    return fromFixed(static_cast<i16>(a >> 16), n);
}

} // namespace vc::mpu
