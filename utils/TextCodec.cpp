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

    @file TextCodec.cpp
*/

#include "TextCodec.h"

#include <algorithm>
#include <iterator>
#include <limits>

#include <boost/multiprecision/cpp_int.hpp>
#include <boost/numeric/conversion/cast.hpp>
#include <openssl/evp.h>

namespace {

constexpr char HEX_DIGITS[] = "0123456789abcdef";

constexpr int INVALID_DIGIT = -1;

int hexDigitValue( char _c ) {
    if ( _c >= '0' && _c <= '9' )
        return _c - '0';
    if ( _c >= 'a' && _c <= 'f' )
        return _c - 'a' + 10;
    return INVALID_DIGIT;
}

bool isDecimalDigit( char _c ) {
    return _c >= '0' && _c <= '9';
}

// A number is written in its shortest form when it has no leading zero digit,
// except for zero itself, which is the single digit "0".
template < typename IsDigit >
bool isShortestNumber( std::string_view _text, IsDigit _isDigit ) {
    if ( _text.empty() )
        return false;
    if ( _text.front() == '0' && _text.size() > 1 )
        return false;
    return std::all_of( _text.begin(), _text.end(), _isDigit );
}

}  // namespace


std::string TextCodec::bytesToHex( std::span< const uint8_t > _bytes ) {
    std::string hex;
    hex.reserve( 2 * _bytes.size() );
    for ( uint8_t byte : _bytes ) {
        hex.push_back( HEX_DIGITS[byte >> 4] );
        hex.push_back( HEX_DIGITS[byte & 0x0F] );
    }
    return hex;
}

std::optional< TextCodec::Bytes > TextCodec::hexToBytes( std::string_view _hex ) {
    if ( _hex.size() % 2 != 0 )
        return std::nullopt;

    Bytes bytes;
    bytes.reserve( _hex.size() / 2 );
    for ( size_t i = 0; i < _hex.size(); i += 2 ) {
        int high = hexDigitValue( _hex[i] );
        int low = hexDigitValue( _hex[i + 1] );
        if ( high == INVALID_DIGIT || low == INVALID_DIGIT )
            return std::nullopt;
        bytes.push_back( static_cast< uint8_t >( ( high << 4 ) | low ) );
    }
    return bytes;
}

std::string TextCodec::bytesToShortestHex( std::span< const uint8_t > _bytes ) {
    std::string hex = bytesToHex( _bytes );
    size_t firstNonZero = hex.find_first_not_of( '0' );
    if ( firstNonZero == std::string::npos )
        return "0";
    return hex.substr( firstNonZero );
}

std::optional< TextCodec::Bytes > TextCodec::shortestHexToBytes(
    std::string_view _hex, size_t _len ) {
    auto isHexDigit = []( char _c ) { return hexDigitValue( _c ) != INVALID_DIGIT; };
    if ( !isShortestNumber( _hex, isHexDigit ) || _hex.size() > 2 * _len )
        return std::nullopt;

    std::string padded( 2 * _len - _hex.size(), '0' );
    padded.append( _hex );
    return hexToBytes( padded );
}

std::string TextCodec::bytesToBase64( std::span< const uint8_t > _bytes ) {
    // OpenSSL also writes a zero byte after the text
    std::vector< unsigned char > text( ( _bytes.size() + 2 ) / 3 * 4 + 1 );
    int textLen =
        EVP_EncodeBlock( text.data(), _bytes.data(), boost::numeric_cast< int >( _bytes.size() ) );
    return std::string( text.begin(), text.begin() + textLen );
}

std::optional< TextCodec::Bytes > TextCodec::base64ToBytes( std::string_view _base64 ) {
    if ( _base64.empty() )
        return Bytes{};
    if ( _base64.size() % 4 != 0 || _base64.size() > std::numeric_limits< int >::max() )
        return std::nullopt;

    Bytes bytes( _base64.size() / 4 * 3 );
    int decodedLen =
        EVP_DecodeBlock( bytes.data(), reinterpret_cast< const unsigned char* >( _base64.data() ),
            static_cast< int >( _base64.size() ) );

    // OpenSSL counts each padding character as a decoded zero byte
    int paddingLen = _base64.ends_with( "==" ) ? 2 : _base64.ends_with( "=" ) ? 1 : 0;
    if ( decodedLen < paddingLen )
        return std::nullopt;
    bytes.resize( decodedLen - paddingLen );

    // OpenSSL skips spaces around the text, and accepts misplaced padding and unused bits that
    // are not zero. None of these gives the same text back.
    if ( bytesToBase64( bytes ) != _base64 )
        return std::nullopt;
    return bytes;
}

std::string TextCodec::bytesToDecimal( std::span< const uint8_t > _bytes ) {
    // import_bits must not be given an empty range, and zero is the empty sequence
    auto firstNonZero =
        std::find_if( _bytes.begin(), _bytes.end(), []( uint8_t _b ) { return _b != 0; } );
    if ( firstNonZero == _bytes.end() )
        return "0";

    boost::multiprecision::cpp_int number;
    boost::multiprecision::import_bits( number, firstNonZero, _bytes.end(), 8 );
    return number.str();
}

std::optional< TextCodec::Bytes > TextCodec::decimalToBytes(
    std::string_view _decimal, size_t _maxBytes ) {
    // Cheap upper bound before any big-number work: a byte adds fewer than three
    // decimal digits, so a longer text cannot fit. The exact check follows.
    constexpr size_t MAX_DIGITS_PER_BYTE = 3;
    if ( !isShortestNumber( _decimal, isDecimalDigit ) ||
         _decimal.size() / MAX_DIGITS_PER_BYTE > _maxBytes )
        return std::nullopt;

    boost::multiprecision::cpp_int number{ std::string( _decimal ) };

    Bytes bytes;
    if ( number != 0 )
        boost::multiprecision::export_bits( number, std::back_inserter( bytes ), 8 );

    if ( bytes.size() > _maxBytes )
        return std::nullopt;
    return bytes;
}

std::optional< uint64_t > TextCodec::decimalToUint64( std::string_view _decimal ) {
    if ( !isShortestNumber( _decimal, isDecimalDigit ) )
        return std::nullopt;

    constexpr uint64_t MAX = std::numeric_limits< uint64_t >::max();
    uint64_t number = 0;
    for ( char c : _decimal ) {
        uint64_t digit = static_cast< uint64_t >( c - '0' );
        if ( number > ( MAX - digit ) / 10 )
            return std::nullopt;
        number = number * 10 + digit;
    }
    return number;
}

std::vector< std::string_view > TextCodec::split( std::string_view _text, char _separator ) {
    std::vector< std::string_view > parts;
    size_t start = 0;
    while ( true ) {
        size_t end = _text.find( _separator, start );
        if ( end == std::string_view::npos ) {
            parts.push_back( _text.substr( start ) );
            return parts;
        }
        parts.push_back( _text.substr( start, end - start ) );
        start = end + 1;
    }
}
