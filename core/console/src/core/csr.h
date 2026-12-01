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
 * @brief	Control and Status Registers definition
 */

// program specific includes
#include "vc/types.h"

namespace vc
{

// machine information (read-only, constant or computed)
constexpr u16 CSR_MVENDORID = 0xF11;     // vendor id
constexpr u16 CSR_MARCHID   = 0xF12;     // architecture id
constexpr u16 CSR_MIMPID    = 0xF13;     // implementation id
constexpr u16 CSR_MHARTID   = 0xF14;     // id of the running thread
constexpr u16 CSR_MCONFIGPTR = 0xF15;    // configuration structure pointer

// machine ISA and status
constexpr u32 MISA_VALUE   = 0x4090'1102;  // RV32 IMB + U + X (01 3.2.1, 02 3.1)
constexpr u16 CSR_MISA     = 0x301;      // ISA description, writes ignored
constexpr u16 CSR_MSTATUS  = 0x300;      // machine status (per thread)
constexpr u16 CSR_MSTATUSH = 0x310;      // machine status, high bits (constant 0)

// mstatus fields (02 3.2); every other bit reads 0
constexpr u32 MSTATUS_MIE       = 1u << 3;
constexpr u32 MSTATUS_MPIE      = 1u << 7;
constexpr u32 MSTATUS_MPP_SHIFT = 11;
constexpr u32 MSTATUS_MPP       = 3u << MSTATUS_MPP_SHIFT;
constexpr u32 MSTATUS_MPRV      = 1u << 17;
constexpr u32 MSTATUS_MASK      = MSTATUS_MIE | MSTATUS_MPIE | MSTATUS_MPP | MSTATUS_MPRV;

// mcounteren: U may read cycle, time and instret (02 3.2)
constexpr u32 MCOUNTEREN_VALUE  = 0b111;
constexpr u16 CSR_MCOUNTEREN = 0x306;    // counter enable (constant)
constexpr u16 CSR_MENVCFG  = 0x30A;      // environment configuration (constant 0)
constexpr u16 CSR_MENVCFGH = 0x31A;      // environment configuration, high bits (constant 0)

// trap handling CSRs
constexpr u16 CSR_MTVEC    = 0x305;      // Trap vector base address (shared)
constexpr u16 CSR_MEPC     = 0x341;      // Exception program counter (per thread)
constexpr u16 CSR_MCAUSE   = 0x342;      // Trap cause (per thread)
constexpr u16 CSR_MTVAL    = 0x343;      // Trap value (per thread)

// cartridge bank of the thread (removed by 01 step 4, with 07)
constexpr u16 CSR_CARTBANK = 0x7C0;

// interrupts
constexpr u16 CSR_MIE      = 0x304;      // interrupt enable (shared)
constexpr u16 CSR_MIP      = 0x344;      // interrupt pending (shared)

// mie / mip bits (04 3.6)
constexpr u32 MIX_MSI      = 1u << 3;    // machine software interrupt
constexpr u32 MIX_MTI      = 1u << 7;    // machine timer interrupt
constexpr u32 MIX_MEI      = 1u << 11;   // machine external interrupt
constexpr u32 MIX_MASK     = MIX_MSI | MIX_MTI | MIX_MEI;

// scratch register
constexpr u16 CSR_MSCRATCH = 0x340;      // scratch register (per thread)

// counters (read-only)
constexpr u16 CSR_CYCLE    = 0xC00;      // CPU global cycle counter, low 32 bits
constexpr u16 CSR_TIME     = 0xC01;      // 3 MHz timebase (cycle / 6), low 32 bits
constexpr u16 CSR_INSTRET  = 0xC02;      // completed instructions of the current thread, low 32 bits
constexpr u16 CSR_CYCLEH   = 0xC80;      // high 32 bits of cycle
constexpr u16 CSR_TIMEH    = 0xC81;      // 3 MHz timebase (cycle / 6), high 32 bits
constexpr u16 CSR_INSTRETH = 0xC82;      // high 32 bits of instret


} // namespace vc
