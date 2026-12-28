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

    @file BlockHeaderEncoding.cpp
*/

#include <algorithm>
#include <span>

#include "SkaleCommon.h"
#include "Log.h"
#include "exceptions/InvalidArgumentException.h"

#include "BinaryBlockHeaderV1.h"
#include "CommittedBlockHeader.h"
// CommittedBlockHeader has a constructor from CommittedBlock; overload resolution needs the type
#include "datastructures/CommittedBlock.h"
#include "utils/TextCodec.h"

#include "BlockHeaderEncoding.h"

namespace {

std::span< const uint8_t > bytesOf( std::string_view _header ) {
    return { reinterpret_cast< const uint8_t* >( _header.data() ), _header.size() };
}

bool isPrintableAscii( char _c ) {
    return _c >= 0x20 && _c <= 0x7E;
}

// enough to recognise a header without letting a peer fill the log
constexpr size_t MAX_PRINTED_JSON_CHARS = 8 * 1024;
constexpr size_t MAX_PRINTED_BINARY_BYTES = 256;

}  // namespace

HeaderEncoding BlockHeaderEncoding::encodingOfFirstByte( uint8_t _firstByte ) {
    switch ( _firstByte ) {
    case '{':
        return HeaderEncoding::Json;
    case BinaryBlockHeaderV1::VERSION_BYTE:
        return HeaderEncoding::BinaryV1;
    default:
        return HeaderEncoding::Unknown;
    }
}

HeaderEncoding BlockHeaderEncoding::encodingOf( std::string_view _header ) {
    if ( _header.empty() )
        return HeaderEncoding::Unknown;
    return encodingOfFirstByte( static_cast< uint8_t >( _header.front() ) );
}

nlohmann::json BlockHeaderEncoding::parseJson( std::string_view _header ) {
    CHECK_ARGUMENT( _header.size() > 2 );
    CHECK_ARGUMENT2( _header.front() == '{', "Block header does not start with {" );
    CHECK_ARGUMENT2( _header.back() == '}', "Block header does not end with }" );

    return nlohmann::json::parse( _header.data(), _header.data() + _header.size() );
}

ptr< CommittedBlockHeader > BlockHeaderEncoding::parseCommitted( std::string_view _header ) {
    switch ( encodingOf( _header ) ) {
    case HeaderEncoding::BinaryV1: {
        auto header = BinaryBlockHeaderV1::read( bytesOf( _header ) );
        CHECK_ARGUMENT2( header, "Invalid binary block header" );
        return header;
    }
    case HeaderEncoding::Json:
    case HeaderEncoding::Unknown:
        break;
    }

    // not JSON either: parseJson() reports it
    auto json = parseJson( _header );
    return make_shared< CommittedBlockHeader >( json );
}

// Checks the layout that encodeBinary() writes. It is here and not in the layout's own file, which
// is frozen.
static_assert( BinaryBlockHeaderV1::MAX_TRANSACTIONS >= MAX_TRANSACTIONS_PER_BLOCK,
    "The binary layout cannot hold a full block any more; write a new layout" );

std::optional< std::vector< uint8_t > > BlockHeaderEncoding::encodeBinary(
    const CommittedBlockHeader& _header ) {
    return BinaryBlockHeaderV1::write( _header );
}

std::string BlockHeaderEncoding::toPrintable( std::string_view _header ) {
    std::string totalLen = std::to_string( _header.size() );

    if ( encodingOf( _header ) == HeaderEncoding::Json &&
         std::all_of( _header.begin(), _header.end(), isPrintableAscii ) ) {
        if ( _header.size() <= MAX_PRINTED_JSON_CHARS )
            return std::string( _header );
        return std::string( _header.substr( 0, MAX_PRINTED_JSON_CHARS ) ) + "... (" + totalLen +
               " characters in total)";
    }

    size_t shownLen = std::min( _header.size(), MAX_PRINTED_BINARY_BYTES );
    return "hex of first " + std::to_string( shownLen ) + " of " + totalLen +
           " bytes:" + TextCodec::bytesToHex( bytesOf( _header ).first( shownLen ) );
}
