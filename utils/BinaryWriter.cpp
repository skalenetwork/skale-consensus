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

    @file BinaryWriter.cpp
*/

#include "BinaryWriter.h"

#include <utility>

void BinaryWriter::writeByte( uint8_t _byte ) {
    bytes.push_back( _byte );
}

void BinaryWriter::writeBytes( std::span< const uint8_t > _bytes ) {
    bytes.insert( bytes.end(), _bytes.begin(), _bytes.end() );
}

void BinaryWriter::reserve( size_t _len ) {
    bytes.reserve( bytes.size() + _len );
}

void BinaryWriter::writeVarint( uint64_t _value ) {
    constexpr uint8_t LOW_SEVEN_BITS = 0x7F;
    constexpr uint8_t MORE_BYTES_FOLLOW = 0x80;

    while ( _value > LOW_SEVEN_BITS ) {
        writeByte( ( _value & LOW_SEVEN_BITS ) | MORE_BYTES_FOLLOW );
        _value >>= 7;
    }
    writeByte( static_cast< uint8_t >( _value ) );
}

std::vector< uint8_t > BinaryWriter::takeBytes() {
    return std::exchange( bytes, {} );
}
