/*
    Copyright (C) 2026-Present SKALE Labs

    This file is part of skale-consensus.

    skale-consensus is free software: you can redistribute it and/or modify
    it under the terms of the GNU Affero General Public License as published
    by the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    skale-consensus is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License
    along with skale-consensus.  If not, see <https://www.gnu.org/licenses/>.

    @file BinaryWriter.h
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Builds a byte sequence field by field. BinaryReader reads it back.
//
// Two kinds of fields exist:
//  - raw bytes of a size both sides know, written as they are;
//  - unsigned integers, written as a varint.
//
// A varint holds the number seven bits per byte, lowest bits first. The top bit
// of each byte says whether another byte follows. Examples:
//       0  ->  00
//     127  ->  7f
//     128  ->  80 01
//     300  ->  ac 02
// A number is always written in the fewest bytes possible, and BinaryReader
// rejects any longer form, so every number has exactly one encoding.
class BinaryWriter {
    std::vector< uint8_t > bytes;

public:
    void writeByte( uint8_t _byte );

    // Raw bytes, without a length. The reader must know how many to expect.
    void writeBytes( std::span< const uint8_t > _bytes );

    void writeVarint( uint64_t _value );

    // Reserves room for bytes about to be written; only saves reallocations.
    void reserve( size_t _len );

    // Hands over everything written so far and leaves the writer empty.
    [[nodiscard]] std::vector< uint8_t > takeBytes();
};
