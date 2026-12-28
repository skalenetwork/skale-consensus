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

    @file TextCodec.h
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Strict conversions between bytes and the text forms consensus uses for them.
//
// Every text form has exactly one accepted spelling per value, so a successful
// parse followed by the matching format call returns the input text unchanged.
// Parse functions never throw on malformed input; they report it in the result.
class TextCodec {
public:
    using Bytes = std::vector< uint8_t >;

    // Lowercase hex, two digits per byte.
    static std::string bytesToHex( std::span< const uint8_t > _bytes );
    static std::optional< Bytes > hexToBytes( std::string_view _hex );

    // Lowercase hex of an unsigned big-endian number without leading zeros; zero is "0".
    // This is what mpz_get_str( base 16 ) prints.
    static std::string bytesToShortestHex( std::span< const uint8_t > _bytes );
    // Returns the number as exactly _len bytes, filled with zero bytes on the left, or
    // nullopt if the text is not shortest hex or needs more than _len bytes.
    static std::optional< Bytes > shortestHexToBytes( std::string_view _hex, size_t _len );

    // Standard base64 alphabet with '=' padding and no line breaks.
    static std::string bytesToBase64( std::span< const uint8_t > _bytes );
    static std::optional< Bytes > base64ToBytes( std::string_view _base64 );

    // Decimal number without leading zeros; zero is "0". The bytes are unsigned
    // big-endian without leading zero bytes; zero is the empty sequence.
    static std::string bytesToDecimal( std::span< const uint8_t > _bytes );
    // nullopt if the text is not a shortest decimal or needs more than _maxBytes.
    static std::optional< Bytes > decimalToBytes( std::string_view _decimal, size_t _maxBytes );

    // Shortest decimal of an unsigned 64-bit number, e.g. a node index.
    static std::optional< uint64_t > decimalToUint64( std::string_view _decimal );

    // Splits on every separator and keeps empty parts, so the part count is exact.
    static std::vector< std::string_view > split( std::string_view _text, char _separator );
};
