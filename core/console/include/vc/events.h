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
 * @brief	Virtual Console - Events list
 */
#pragma once

// program-specific includes
#include "vc/types.h"
#include "vc/hw.h"

namespace vc
{

/* 32-bit waitkey space
0x00000000 - 0x03FFFFFF  // RAM addresses (64 MiB)
0x10000000 - 0x1FFFFFFF  // Software events (user-defined)
0x80000000 - 0x8FFFFFFF  // Hardware events (bit 31 set)
*/

// the hardware event values (HW_*) are generated from sdk/n32hw.json (05 3.8, 3.9)


} // namespace vc
