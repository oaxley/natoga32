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
 * @brief	Tests - MPU float unit: binary32 rules, flags, conversions (11 3.4, 3.5)
 */

#include <catch2/catch_all.hpp>

#include <bit>

#include "core/mpu/mpu_float.h"
#include "core/mpu/mpu_sin_table.h"
#include "mpu_sin_vectors.h"

using namespace vc;
using namespace vc::mpu;

namespace
{

u32 bits(float f) { return std::bit_cast<u32>(f); }

constexpr u32 POS_ZERO = 0x0000'0000;
constexpr u32 NEG_ZERO = 0x8000'0000;
constexpr u32 POS_INF = 0x7F80'0000;
constexpr u32 NEG_INF = 0xFF80'0000;
constexpr u32 SIG_NAN = 0x7F80'0001;           // a signalling NaN with a payload
constexpr u32 QNAN_PAYLOAD = 0xFFC1'2345;
constexpr u32 MIN_NORMAL = 0x0080'0000;     // 2^-126
constexpr u32 SUBNORMAL = 0x0000'0001;
constexpr u32 MAX_FLOAT = 0x7F7F'FFFF;

} // namespace

TEST_CASE("MPU float: normal values", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fadd(bits(1.5f), bits(2.25f), f) == bits(3.75f));
    CHECK(fsub(bits(1.0f), bits(3.0f), f) == bits(-2.0f));
    CHECK(fmul(bits(-1.5f), bits(4.0f), f) == bits(-6.0f));
    CHECK(fmac(bits(1.0f), bits(2.0f), bits(3.0f), f) == bits(7.0f));
    CHECK(fmsc(bits(1.0f), bits(2.0f), bits(3.0f), f) == bits(-5.0f));
    CHECK(f == 0);
}

TEST_CASE("MPU float: round to nearest even", "[mpu][float]")
{
    u32 f = 0;
    // 1 + 2^-24 is a tie between 1 and 1 + 2^-23: goes to 1 (even)
    CHECK(fadd(bits(1.0f), bits(0x1p-24f), f) == bits(1.0f));
    // 1 + 2^-23 + 2^-24 is a tie: goes to 1 + 2^-22 (even)
    CHECK(fadd(bits(1.0f + 0x1p-23f), bits(0x1p-24f), f) == bits(1.0f + 0x1p-22f));
}

TEST_CASE("MPU float: fmac rounds once", "[mpu][float]")
{
    // a = b = 1 + 2^-12: a * b = 1 + 2^-11 + 2^-24. With d = -(1 + 2^-11), the fused result is
    // 2^-24; rounding the product first loses the 2^-24 and gives 0
    u32 f = 0;
    u32 a = bits(1.0f + 0x1p-12f);
    u32 d = bits(-(1.0f + 0x1p-11f));
    CHECK(fmac(d, a, a, f) == bits(0x1p-24f));
    CHECK(fadd(d, fmul(a, a, f), f) == POS_ZERO);
    CHECK(f == 0);
}

TEST_CASE("MPU float: signed zeros", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fadd(POS_ZERO, NEG_ZERO, f) == POS_ZERO);
    CHECK(fadd(NEG_ZERO, NEG_ZERO, f) == NEG_ZERO);
    CHECK(fsub(bits(1.0f), bits(1.0f), f) == POS_ZERO);
    CHECK(fmul(NEG_ZERO, bits(5.0f), f) == NEG_ZERO);
    CHECK(f == 0);
}

TEST_CASE("MPU float: infinities and NaN", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fadd(POS_INF, bits(1.0f), f) == POS_INF);
    CHECK(fmul(NEG_INF, bits(2.0f), f) == NEG_INF);
    CHECK(f == 0);                              // an infinite input is no overflow

    f = 0;
    CHECK(fmul(POS_ZERO, POS_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fadd(POS_INF, NEG_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fmac(POS_INF, bits(1.0f), NEG_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);

    // every NaN input gives the canonical NaN and NV, whatever its sign or payload
    for (u32 nan : { SIG_NAN, QNAN_PAYLOAD, CANONICAL_NAN }) {
        f = 0;
        CHECK(fadd(nan, bits(1.0f), f) == CANONICAL_NAN);
        CHECK(fmul(bits(1.0f), nan, f) == CANONICAL_NAN);
        CHECK(fmac(nan, bits(1.0f), bits(1.0f), f) == CANONICAL_NAN);
        CHECK(ffloor(nan, f) == CANONICAL_NAN);
        CHECK(f == SR_NV);
    }
}

TEST_CASE("MPU float: overflow", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fmul(MAX_FLOAT, bits(2.0f), f) == POS_INF);
    CHECK(f == SR_OF);
    f = 0;
    CHECK(fadd(fneg(MAX_FLOAT), fneg(MAX_FLOAT), f) == NEG_INF);
    CHECK(f == SR_OF);
}

TEST_CASE("MPU float: flush to zero", "[mpu][float]")
{
    u32 f = 0;
    // a subnormal input reads as a zero of the same sign
    CHECK(fadd(SUBNORMAL, POS_ZERO, f) == POS_ZERO);
    CHECK(fadd(SUBNORMAL | NEG_ZERO, NEG_ZERO, f) == NEG_ZERO);
    CHECK(fmul(SUBNORMAL, bits(0x1p100f), f) == POS_ZERO);
    // a subnormal result is a zero of the same sign
    CHECK(fmul(MIN_NORMAL, bits(0.5f), f) == POS_ZERO);
    CHECK(fmul(MIN_NORMAL, bits(-0.5f), f) == NEG_ZERO);
    CHECK(fsub(bits(0x1.000002p-126f), MIN_NORMAL, f) == POS_ZERO);
    CHECK(f == 0);
}

TEST_CASE("MPU float: tininess after rounding", "[mpu][float]")
{
    u32 f = 0;
    // (2^-63 - 2^-87) * 2^-63 = 2^-126 - 2^-150: the host rounds it up to 2^-126 (a tie on its
    // subnormal grid), but with an unbounded exponent it is exact and below 2^-126: tiny, flushed
    u32 just_below = bits(0x1p-63f - 0x1p-87f);
    CHECK(fmul(just_below, bits(0x1p-63f), f) == POS_ZERO);
    // fma: 2^-126 - 2^-151 is a tie between 2^-126 - 2^-150 (odd) and 2^-126 (even): kept
    u32 d = MIN_NORMAL;
    CHECK(fmac(d, bits(-0x1p-75f), bits(0x1p-76f), f) == MIN_NORMAL);
    // 2^-126 - 2^-151 - 2^-170: below the tie, tiny: flushed (the host would give 2^-126)
    CHECK(fmac(d, bits(-(0x1p-75f + 0x1p-94f)), bits(0x1p-76f), f) == POS_ZERO);
    // 2^-126 - 2^-150: largest value the host rounds up through its subnormals; tiny when exact
    CHECK(fmac(d, bits(-0x1p-75f), bits(0x1p-75f), f) == POS_ZERO);
    CHECK(fmac(fneg(d), bits(0x1p-75f), bits(0x1p-75f), f) == NEG_ZERO);
    CHECK(f == 0);
}

TEST_CASE("MPU float: bit operations", "[mpu][float]")
{
    CHECK(fneg(QNAN_PAYLOAD) == (QNAN_PAYLOAD ^ 0x8000'0000));
    CHECK(fabs(SUBNORMAL | NEG_ZERO) == SUBNORMAL);
    CHECK(fneg(POS_ZERO) == NEG_ZERO);
    CHECK(fpack(0x1234'ABCD, 0x5678'00EF) == 0x00EF'ABCD);
}

TEST_CASE("MPU float: min, max, compare", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fmin(POS_ZERO, NEG_ZERO, f) == NEG_ZERO);
    CHECK(fmin(NEG_ZERO, POS_ZERO, f) == NEG_ZERO);
    CHECK(fmax(NEG_ZERO, POS_ZERO, f) == POS_ZERO);
    CHECK(fmax(bits(-3.0f), bits(2.0f), f) == bits(2.0f));
    CHECK(fmin(SUBNORMAL, NEG_ZERO, f) == NEG_ZERO);  // the subnormal reads as +0
    CHECK(f == 0);
    CHECK(fmin(CANONICAL_NAN, bits(1.0f), f) == CANONICAL_NAN);
    CHECK(f == SR_NV);

    f = 0;
    CHECK(fcmp(bits(1.0f), bits(2.0f), f) == SR_N);
    CHECK(fcmp(bits(2.0f), bits(2.0f), f) == SR_Z);
    CHECK(fcmp(POS_ZERO, NEG_ZERO, f) == SR_Z);
    CHECK(fcmp(bits(3.0f), bits(2.0f), f) == 0);
    CHECK(f == 0);
    CHECK(fcmp(SIG_NAN, bits(2.0f), f) == SR_U);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: floor and frac", "[mpu][float]")
{
    u32 f = 0;
    CHECK(ffloor(bits(-1.5f), f) == bits(-2.0f));
    CHECK(ffloor(bits(2.75f), f) == bits(2.0f));
    CHECK(ffloor(NEG_ZERO, f) == NEG_ZERO);
    CHECK(ffrac(bits(-1.25f), f) == bits(0.75f));
    CHECK(ffrac(bits(5.5f), f) == bits(0.5f));
    // a tiny negative number: -2^-30 - (-1) = 1 - 2^-30 rounds to 1.0
    CHECK(ffrac(bits(-0x1p-30f), f) == bits(1.0f));
    CHECK(f == 0);
    CHECK(ffrac(POS_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: conversions to fixed-point", "[mpu][float]")
{
    u32 f = 0;
    CHECK(fcvtX16(bits(1.5f), 8, f) == 0x0180);                     // 8.8
    CHECK(fcvtX16(bits(-1.5f), 8, f) == 0xFFFF'FE80);               // sign-extended
    CHECK(fcvtX16(bits(0.25f), 12, f) == 0x0400);                   // 4.12
    CHECK(fcvtX32(bits(1.5f), 16, f) == 0x0001'8000);               // 16.16
    CHECK(fcvtX32(bits(-7.0f), 0, f) == static_cast<u32>(-7));      // integer
    // round to nearest even
    CHECK(fcvtX32(bits(2.5f), 0, f) == 2);
    CHECK(fcvtX32(bits(3.5f), 0, f) == 4);
    CHECK(fcvtX32(bits(-2.5f), 0, f) == static_cast<u32>(-2));
    CHECK(fcvtX16(bits(0x1p-9f), 8, f) == 0);                       // 0.5 lsb: even 0
    CHECK(fcvtX16(bits(0x3p-9f), 8, f) == 2);                       // 1.5 lsb: even 2
    CHECK(f == 0);

    // clamping sets NV
    CHECK(fcvtX16(bits(9.7f), 12, f) == 0x7FFF);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fcvtX16(bits(-9.7f), 12, f) == 0xFFFF'8000);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fcvtX32(POS_INF, 0, f) == 0x7FFF'FFFF);
    CHECK(fcvtX32(NEG_INF, 31, f) == 0x8000'0000);
    CHECK(f == SR_NV);
    // -2^31 fits exactly: no clamp
    f = 0;
    CHECK(fcvtX32(bits(-0x1p31f), 0, f) == 0x8000'0000);
    CHECK(fcvtX16(bits(-1.0f), 15, f) == 0xFFFF'8000);
    CHECK(f == 0);
    // NaN gives 0 and NV
    CHECK(fcvtX32(QNAN_PAYLOAD, 4, f) == 0);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: conversions from fixed-point", "[mpu][float]")
{
    CHECK(fcvtF32(0x0001'8000, 16) == bits(1.5f));
    CHECK(fcvtF32(0xFFFF'FFFF, 0) == bits(-1.0f));
    CHECK(fcvtF32(0x7FFF'FFFF, 0) == bits(0x1p31f));                // rounded
    CHECK(fcvtF32(0x8000'0000, 31) == bits(-1.0f));
    CHECK(fcvtF16(0xABCD'0180, 8) == bits(1.5f));                   // low half
    CHECK(fcvtF16(0x0000'FE80, 8) == bits(-1.5f));
    CHECK(fcvtF16h(0x0400'FFFF, 12) == bits(0.25f));                // high half
    CHECK(fcvtF16h(0x8000'0000, 15) == bits(-1.0f));
    CHECK(fcvtF32(0, 5) == POS_ZERO);
}

TEST_CASE("MPU float: fdiv", "[mpu][float][special]")
{
    u32 f = 0;
    CHECK(fdiv(bits(7.5f), bits(2.5f), f) == bits(3.0f));
    CHECK(fdiv(bits(1.0f), bits(3.0f), f) == bits(1.0f / 3.0f));      // correctly rounded
    CHECK(fdiv(bits(-2.0f), bits(8.0f), f) == bits(-0.25f));
    CHECK(fdiv(POS_ZERO, bits(-5.0f), f) == NEG_ZERO);
    CHECK(fdiv(bits(3.0f), POS_INF, f) == POS_ZERO);
    CHECK(f == 0);

    // x / 0 with x finite and nonzero: DZ, signed infinity; a subnormal divisor reads as 0
    CHECK(fdiv(bits(1.0f), POS_ZERO, f) == POS_INF);
    CHECK(f == SR_DZ);
    f = 0;
    CHECK(fdiv(bits(-1.0f), SUBNORMAL, f) == NEG_INF);
    CHECK(f == SR_DZ);
    // inf / 0 = inf, no DZ, no OF (step 4 ruling)
    f = 0;
    CHECK(fdiv(POS_INF, NEG_ZERO, f) == NEG_INF);
    CHECK(f == 0);
    // 0 / 0, inf / inf, NaN: canonical NaN and NV
    CHECK(fdiv(POS_ZERO, POS_ZERO, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fdiv(POS_INF, NEG_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fdiv(SIG_NAN, bits(1.0f), f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    // overflow: finite / finite rounded to inf
    f = 0;
    CHECK(fdiv(MAX_FLOAT, bits(0.5f), f) == POS_INF);
    CHECK(f == SR_OF);
}

TEST_CASE("MPU float: fdiv tininess after rounding", "[mpu][float][special]")
{
    u32 f = 0;
    // 2^-126 exactly is kept
    CHECK(fdiv(bits(0x1p-100f), bits(0x1p26f), f) == MIN_NORMAL);
    // below 2^-126: flushed to a zero of the same sign
    CHECK(fdiv(bits(0x1p-100f), bits(0x1p27f), f) == POS_ZERO);
    CHECK(fdiv(bits(-0x1p-100f), bits(0x1p27f), f) == NEG_ZERO);
    // 2^-126 - 2^-150 is binary32 with an unbounded exponent, so it is tiny and flushed; the host
    // rounds it to 2^-126 through its subnormals (a tie, to even)
    CHECK(fdiv(bits(0x1p-100f * (1.0f - 0x1p-24f)), bits(0x1p26f), f) == POS_ZERO);
    CHECK(fdiv(bits(-0x1p-100f * (1.0f - 0x1p-24f)), bits(0x1p26f), f) == NEG_ZERO);
    // 3 * 2^-127 / (1.5 * (1 + 2^-23)): just below 2^-126, a host subnormal, flushed
    CHECK(fdiv(bits(0x3p-127f), bits(1.5f * (1.0f + 0x1p-23f)), f) == POS_ZERO);
    CHECK(f == 0);
}

TEST_CASE("MPU float: frcp", "[mpu][float][special]")
{
    u32 f = 0;
    CHECK(frcp(bits(4.0f), f) == bits(0.25f));
    CHECK(frcp(bits(-3.0f), f) == bits(1.0f / -3.0f));
    CHECK(frcp(NEG_INF, f) == NEG_ZERO);
    CHECK(frcp(bits(0x1p126f), f) == MIN_NORMAL);
    CHECK(frcp(bits(0x1p127f), f) == POS_ZERO);                   // 2^-127: flushed
    CHECK(f == 0);
    CHECK(frcp(NEG_ZERO, f) == NEG_INF);
    CHECK(f == SR_DZ);
    f = 0;
    CHECK(frcp(QNAN_PAYLOAD, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: fsqrt", "[mpu][float][special]")
{
    u32 f = 0;
    CHECK(fsqrt(bits(9.0f), f) == bits(3.0f));
    CHECK(fsqrt(bits(2.0f), f) == bits(1.41421356f));               // correctly rounded
    CHECK(fsqrt(NEG_ZERO, f) == NEG_ZERO);
    CHECK(fsqrt(SUBNORMAL, f) == POS_ZERO);
    CHECK(fsqrt(POS_INF, f) == POS_INF);
    CHECK(fsqrt(MIN_NORMAL, f) == bits(0x1p-63f));
    CHECK(f == 0);
    CHECK(fsqrt(bits(-1.0f), f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fsqrt(NEG_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: frsqrt is round(1 / round(sqrt(a)))", "[mpu][float][special]")
{
    u32 f = 0;
    CHECK(frsqrt(bits(4.0f), f) == bits(0.5f));
    CHECK(frsqrt(POS_INF, f) == POS_ZERO);
    // two roundings, not the correctly rounded 1 / sqrt(a)
    for (float a : { 2.0f, 3.0f, 5.0f, 0.1f, 1234.5f, 7e-30f, 3e30f }) {
        float s = std::bit_cast<float>(fsqrt(bits(a), f));
        CHECK(frsqrt(bits(a), f) == bits(1.0f / s));
    }
    CHECK(f == 0);
    CHECK(frsqrt(POS_ZERO, f) == POS_INF);
    CHECK(f == SR_DZ);
    f = 0;
    CHECK(frsqrt(NEG_ZERO, f) == NEG_INF);
    CHECK(f == SR_DZ);
    f = 0;
    CHECK(frsqrt(bits(-4.0f), f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: fsin / fcos at table points and quadrants", "[mpu][float][special]")
{
    u32 f = 0;
    CHECK(fsin(POS_ZERO, f) == POS_ZERO);
    CHECK(fsin(NEG_ZERO, f) == POS_ZERO);                          // u = 0: T[0]
    CHECK(fcos(POS_ZERO, f) == bits(1.0f));
    // the table: T[1] and T[512] reached at u = 1/4096 and u = 1/8 (exact turns through fcos of
    // t = u - 0.25 is not exact, so check through the step 3 path with a = u * 2pi rounded)
    CHECK(MPU_SIN_TABLE[0] == 0);
    CHECK(MPU_SIN_TABLE[512] == 0x3F35'04F3);
    CHECK(MPU_SIN_TABLE[1024] == bits(1.0f));
    // the four quadrants: sign and size
    const float pi = 3.14159265f;
    CHECK(std::bit_cast<float>(fsin(bits(pi / 4), f)) == Catch::Approx(0.70710678f).margin(2e-6));
    CHECK(std::bit_cast<float>(fsin(bits(3 * pi / 4), f)) == Catch::Approx(0.70710678f).margin(2e-6));
    CHECK(std::bit_cast<float>(fsin(bits(5 * pi / 4), f)) == Catch::Approx(-0.70710678f).margin(2e-6));
    CHECK(std::bit_cast<float>(fsin(bits(7 * pi / 4), f)) == Catch::Approx(-0.70710678f).margin(2e-6));
    CHECK(std::bit_cast<float>(fcos(bits(pi), f)) == Catch::Approx(-1.0f).margin(2e-6));
    // negative and large angles
    CHECK(std::bit_cast<float>(fsin(bits(-pi / 2), f)) == Catch::Approx(-1.0f).margin(2e-6));
    CHECK(std::bit_cast<float>(fsin(bits(100.0f), f)) == Catch::Approx(-0.50636564f).margin(2e-5));
    CHECK(fsin(bits(0x1p30f), f) == POS_ZERO);                     // t >= 2^24: whole turns
    CHECK(f == 0);
    // NaN and infinities: canonical NaN and NV
    CHECK(fsin(POS_INF, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
    f = 0;
    CHECK(fcos(SIG_NAN, f) == CANONICAL_NAN);
    CHECK(f == SR_NV);
}

TEST_CASE("MPU float: fsin / fcos reference vectors", "[mpu][float][special]")
{
    // tests/libvc/mpu_sin_vectors.h, from the math/big model of tools/n32sintab: bit for bit
    for (const auto& v : test::SIN_VECTORS) {
        CAPTURE(v.a);
        u32 fs = 0, fc = 0;
        CHECK(fsin(v.a, fs) == v.sin);
        CHECK(fcos(v.a, fc) == v.cos);
        CHECK((fs == SR_NV) == v.nv);
        CHECK((fc == SR_NV) == v.nv);
        CHECK((fs & ~SR_NV) == 0);
    }
}
