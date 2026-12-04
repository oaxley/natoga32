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
 * @brief	Tests - MPU decoder against the encoding vectors shared with n32mpu (11 step 8)
 */

#include <catch2/catch_all.hpp>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/mpu/mpu_decode.h"

using namespace vc;
using namespace vc::mpu;

namespace
{

struct Vector
{
    int line = 0;
    u64 word = 0;
    bool illegal = false;
    std::string text;                       //< the instruction, or the note of an illegal word
};

std::vector<Vector> loadVectors()
{
    std::ifstream f(VC_MPU_VECTORS_PATH);
    REQUIRE(f.good());
    std::vector<Vector> out;
    std::string line;
    for (int n = 1; std::getline(f, line); ++n) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream in(line);
        std::string word;
        in >> word;
        Vector v;
        v.line = n;
        v.word = std::stoull(word, nullptr, 16);
        std::getline(in >> std::ws, v.text);
        v.illegal = !v.text.empty() && v.text[0] == '!';
        out.push_back(v);
    }
    return out;
}

// mnemonic of the vector text: its first word ("fcvt.x16", "jlt", "move")
std::string mnemonic(const std::string& text) { return text.substr(0, text.find(' ')); }

} // namespace


TEST_CASE("MPU decoder agrees with the shared encoding vectors (11 step 8)", "[mpu]") {
    const auto vectors = loadVectors();
    REQUIRE(vectors.size() > 100);
    int legal = 0;
    for (const Vector& v : vectors) {
        CAPTURE(v.line, v.text);
        const Instr in = decode(v.word);
        REQUIRE(in.legal == !v.illegal);
        if (v.illegal) {
            continue;
        }
        ++legal;
        // the decoded opcode is the one of the word, and its mnemonic family matches the text
        REQUIRE(in.op == static_cast<u8>(v.word >> 56));
        const std::string m = mnemonic(v.text);
        if (in.op == OP_JCC) {
            REQUIRE(m.size() == 3);
            REQUIRE(m[0] == 'j');
        } else if (in.op >= OP_MOVE && in.op <= OP_STORE_Y) {
            REQUIRE(m == "move");
        }
    }
    REQUIRE(legal > 80);
}
