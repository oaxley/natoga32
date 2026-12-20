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
 * @brief	Tests - SDK test programs (tests/sdk/test_<name>.s) run in a Console (16 5.3)
 */

#include <catch2/catch_all.hpp>
#include <string>

#include "console.h"
#include "sdk_loader.h"

using namespace vc;

namespace
{

// empty when n32asm was not built (no Go): the tests are skipped
std::string sdkPath(const std::string& name, const char* ext)
{
#ifdef VC_SDK_TESTS_DIR
    return std::string(VC_SDK_TESTS_DIR) + "/test_" + name + ext;
#else
    (void)name;
    (void)ext;
    return {};
#endif
}

// loads and runs tests/sdk/test_<name>.s; returns its result block
sdktest::Result runProgram(const std::string& name)
{
    if (sdkPath(name, ".rscv").empty()) {
        SKIP("SDK test programs not built (no n32asm)");
    }
    Console c;
    REQUIRE(c.initialize());
    auto program = sdktest::load(c, sdkPath(name, ".rscv"), sdkPath(name, ".sym"));
    return sdktest::runUntilDone(c, program);
}

// a test program that must pass: started, finished, no trap, no failed check
void runSdkTest(const std::string& name)
{
    auto r = runProgram(name);
    INFO("test_" << name << ": run " << r.run << ", failed " << r.failed);
    REQUIRE(r.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(r.done == 1);
    INFO("unexpected trap: cause " << r.cause << ", epc 0x" << std::hex << r.epc);
    REQUIRE(r.cause == 0);
    INFO("first failed check id " << std::dec << r.first);
    REQUIRE(r.failed == 0);
}

} // namespace

TEST_CASE("SDK harness", "[sdk]")
{
    runSdkTest("harness");
}

TEST_CASE("SDK harness reports failures", "[sdk]")
{
    auto r = runProgram("harness_fail");
    REQUIRE(r.magic == sdktest::T_MAGIC_VALUE);
    REQUIRE(r.done == 1);
    REQUIRE(r.run == 2);
    REQUIRE(r.first == 42);
    REQUIRE(r.cause == 8);      // ecall from U
    REQUIRE(r.epc != 0);
    REQUIRE(r.failed == 2);     // the check, then the trap
}

TEST_CASE("SDK debug", "[sdk]")
{
    runSdkTest("debug");
}

TEST_CASE("SDK debug NDEBUG", "[sdk]")
{
    runSdkTest("debug_ndebug");
}

TEST_CASE("SDK mem", "[sdk]")
{
    runSdkTest("mem");
}

TEST_CASE("SDK fmt", "[sdk]")
{
    runSdkTest("fmt");
}

TEST_CASE("SDK text", "[sdk]")
{
    runSdkTest("text");
}

TEST_CASE("SDK fixed", "[sdk]")
{
    runSdkTest("fixed");
}

TEST_CASE("SDK rand", "[sdk]")
{
    runSdkTest("rand");
}

TEST_CASE("SDK time", "[sdk]")
{
    runSdkTest("time");
}

TEST_CASE("SDK thread", "[sdk]")
{
    runSdkTest("thread");
}
