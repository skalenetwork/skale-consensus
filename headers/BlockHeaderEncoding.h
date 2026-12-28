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

    @file BlockHeaderEncoding.h
*/

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "HeaderEncoding.h"
#include "SkaleCommon.h"
#include "thirdparty/json.hpp"

class CommittedBlockHeader;

// The one place that knows which encodings of a block header exist and how to
// tell them apart. Everything else asks here.
//
// Proposal headers are always JSON. Committed block headers may use any known
// encoding; all of them give the same CommittedBlockHeader.
//
// To add a binary layout: write its class next to BinaryBlockHeaderV1, add a
// value to HeaderEncoding, extend encodingOfFirstByte(), parseCommitted() and
// encodeBinary() below, and let Schain::headerEncodingFor() return it.
class BlockHeaderEncoding {
public:
    [[nodiscard]] static HeaderEncoding encodingOfFirstByte( uint8_t _firstByte );

    // Returns the encoding, judged by the first byte. Unknown if the header is empty.
    [[nodiscard]] static HeaderEncoding encodingOf( std::string_view _header );

    // Throws if the bytes are not a JSON header.
    [[nodiscard]] static nlohmann::json parseJson( std::string_view _header );

    // Throws if the bytes are not a committed block header in a known encoding.
    [[nodiscard]] static ptr< CommittedBlockHeader > parseCommitted( std::string_view _header );

    // Returns the header bytes in the current binary layout, or nullopt if it has
    // no binary form: a text cannot be rebuilt exactly from bytes, or the header
    // is over the limits of the layout. The caller then writes JSON.
    [[nodiscard]] static std::optional< std::vector< uint8_t > > encodeBinary(
        const CommittedBlockHeader& _header );

    // Returns the header as text that is safe to log: printable JSON unchanged,
    // anything else as hex. Long headers are cut.
    [[nodiscard]] static std::string toPrintable( std::string_view _header );
};
