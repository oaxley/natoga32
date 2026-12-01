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
 * @brief	Virtual Console - Exceptions values
 */

#pragma once

// program-specific includes
#include "vc/types.h"


namespace vc
{

// CPU Exceptions (mcause bit 31 = 0)
constexpr u32 CPU_INSTRUCTION_ADDRESS_MISALIGNED = 0;
constexpr u32 CPU_INSTRUCTION_ACCESS_FAULT      = 1;
constexpr u32 CPU_BREAKPOINT                    = 3;
constexpr u32 CPU_LOAD_ADDRESS_MISALIGNED       = 4;
constexpr u32 CPU_LOAD_ACCESS_FAULT             = 5;
constexpr u32 CPU_STORE_ADDRESS_MISALIGNED      = 6;
constexpr u32 CPU_STORE_ACCESS_FAULT            = 7;
constexpr u32 CPU_ECALL_FROM_U_MODE             = 8;
constexpr u32 CPU_ECALL_FROM_M_MODE             = 11;

constexpr u32 CPU_THREAD_MAIN_EXIT_ERROR        = 24;
constexpr u32 CPU_THREAD_SPAWN_ERROR            = 25;
constexpr u32 CPU_THREAD_STACK_OVERFLOW_ERROR   = 26;
constexpr u32 CPU_THREAD_DEADLOCK               = 27;

constexpr u32 CPU_MAIN_ILLEGAL_INSTRUCTION      = 2;

// CPU Interrupts (mcause bit 31 = 1): built, never raised in this version (04 3.6)
constexpr u32 CPU_INT_M_SOFTWARE                = 3;
constexpr u32 CPU_INT_M_TIMER                   = 7;
constexpr u32 CPU_INT_M_EXTERNAL                = 11;

} // namespace vc
