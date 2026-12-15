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
 * @brief	Virtual Console - memory card image formatting (13 3.9, docs/console/memory-card/format.md)
 */
#pragma once

// standard library headers
#include <span>
#include <string_view>

// program-specific headers
#include "vc/types.h"


namespace vc {

/// Write a fresh card into `image` (16, 32, 64 or 128 MiB), the same bytes as `n32card format`.
/// false on a bad size, serial bits 31-30 not 0, or a label of more than 32 bytes (image untouched)
bool formatMemcardImage(std::span<u8> image, u32 serial, std::string_view label, u32 date);

/// Pack a 5-character base62 serial (0-9, A-Z, a-z), first character in bits 29-24; 0xFFFF_FFFF if invalid
u32 packMemcardSerial(std::string_view text);

}
