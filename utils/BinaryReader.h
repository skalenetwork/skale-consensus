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

    @file BinaryReader.h
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// Reads the bytes BinaryWriter wrote, field by field. Safe on untrusted input.
//
// A read that fails returns zeros, and so does every read after it. So read all
// fields in a row, then check hasReadEverything() once before using them.
//
// The reader does not own the bytes; they must outlive it.
class BinaryReader {
    std::span< const uint8_t > bytes;
    size_t pos = 0;
    bool failed = false;

    // true if _count more bytes can be read; marks the reader as failed otherwise
    bool canRead( size_t _count );

public:
    explicit BinaryReader( std::span< const uint8_t > _bytes );

    [[nodiscard]] uint8_t readByte();

    // Fills _out with the next _out.size() raw bytes.
    void readBytes( std::span< uint8_t > _out );

    // See BinaryWriter for the varint format.
    [[nodiscard]] uint64_t readVarint();

    // Reads a varint that must not be above _max.
    [[nodiscard]] uint64_t readVarintUpTo( uint64_t _max );

    // Reads how many items follow. Fails if the count is above _maxCount, or if
    // the remaining bytes cannot hold that many items of at least _minItemLen
    // bytes each. The result is therefore safe to reserve memory for and to
    // loop over.
    [[nodiscard]] size_t readCount( size_t _minItemLen, size_t _maxCount );

    // number of bytes not read yet; zero once the reader has failed
    [[nodiscard]] size_t remaining() const;

    [[nodiscard]] bool hasFailed() const;

    // true if every byte was read and no read failed
    [[nodiscard]] bool hasReadEverything() const;

    // Lets the caller reject a value it has read, with the same effect as a failed read.
    void fail();
};
