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

    @file BinaryReader.cpp
*/

#include "BinaryReader.h"

#include <algorithm>

BinaryReader::BinaryReader( std::span< const uint8_t > _bytes ) : bytes( _bytes ) {}

bool BinaryReader::canRead( size_t _count ) {
    if ( _count > remaining() )
        fail();
    return !failed;
}

uint8_t BinaryReader::readByte() {
    if ( !canRead( 1 ) )
        return 0;
    return bytes[pos++];
}

void BinaryReader::readBytes( std::span< uint8_t > _out ) {
    if ( !canRead( _out.size() ) ) {
        std::fill( _out.begin(), _out.end(), 0 );
        return;
    }
    std::copy_n( bytes.begin() + pos, _out.size(), _out.begin() );
    pos += _out.size();
}

uint64_t BinaryReader::readVarint() {
    constexpr uint8_t LOW_SEVEN_BITS = 0x7F;
    constexpr uint8_t MORE_BYTES_FOLLOW = 0x80;
    // 64 bits need at most ten groups of seven bits; the tenth holds one bit
    constexpr unsigned MAX_VARINT_BYTES = 10;
    constexpr uint8_t MAX_TENTH_BYTE = 0x01;

    uint64_t value = 0;
    for ( unsigned byteIndex = 0; byteIndex < MAX_VARINT_BYTES; byteIndex++ ) {
        uint8_t byte = readByte();
        if ( failed )
            return 0;

        bool isLastAllowedByte = ( byteIndex == MAX_VARINT_BYTES - 1 );
        if ( isLastAllowedByte && byte > MAX_TENTH_BYTE )
            break;  // more than 64 bits

        value |= static_cast< uint64_t >( byte & LOW_SEVEN_BITS ) << ( 7 * byteIndex );

        if ( ( byte & MORE_BYTES_FOLLOW ) == 0 ) {
            // a zero in the last byte means the number had a shorter form
            bool isShortestForm = ( byte != 0 || byteIndex == 0 );
            if ( !isShortestForm )
                break;
            return value;
        }
    }

    fail();
    return 0;
}

uint64_t BinaryReader::readVarintUpTo( uint64_t _max ) {
    uint64_t value = readVarint();
    if ( value > _max ) {
        fail();
        return 0;
    }
    return value;
}

size_t BinaryReader::readCount( size_t _minItemLen, size_t _maxCount ) {
    uint64_t count = readVarint();
    if ( _minItemLen == 0 || count > _maxCount || count > remaining() / _minItemLen ) {
        fail();
        return 0;
    }
    return static_cast< size_t >( count );
}

size_t BinaryReader::remaining() const {
    return failed ? 0 : bytes.size() - pos;
}

bool BinaryReader::hasFailed() const {
    return failed;
}

bool BinaryReader::hasReadEverything() const {
    return !failed && pos == bytes.size();
}

void BinaryReader::fail() {
    failed = true;
}
