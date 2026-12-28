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

    @file BinaryBlockHeaderV1.h
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "SkaleCommon.h"

class CommittedBlockHeader;

// Binary layout number 1 of a committed block header.
//
// FROZEN once a chain has written it: any edit would make stored blocks
// unreadable. To change the header, add a new layout class with its own version
// byte, and teach BlockHeaderEncoding about it.
//
// The fields, in order. For varints see BinaryWriter; everything else is raw
// bytes of the size shown.
//
//     1        version, always 0x01
//     1        flags, one bit per optional field (see below)
//     varint   schainID
//     varint   proposerIndex
//     varint   proposerNodeID
//     varint   blockID
//     varint   epochID                              if FLAG_EPOCH_ID
//     varint   timeStamp
//     varint   timeStampMs, at most 2^32 - 1
//     32       hash
//     32       stateRoot, big-endian number
//     65       signature: v, r, s                   if FLAG_SIGNATURE
//     BLS      thresholdSig
//     BLS      reencryptionThresholdSig             if FLAG_REENCRYPTION_THRESHOLD_SIG
//     varint   number of transactions, at most MAX_TRANSACTIONS
//     varint   size of each transaction
//     varint   number of DA shares, 1 to MAX_DA_SIG_SHARES    if FLAG_DA_SIG
//     SHARE    each DA share                                  if FLAG_DA_SIG
//
// epochID and reencryptionThresholdSig exist only in BITE builds, where epochID
// is always there.
//
//     BLS   = 32 x, 32 y, 32 hintValue (big-endian numbers), varint hintCounter
//     SHARE = varint signerIndex, 64 sessionSignature, 32 sessionPublicKey,
//             65 sessionKeySignature (v, r, s)
//
// Each header has exactly one valid byte sequence: unused flag bits are zero,
// varints use their shortest form, and nothing follows the last field.
class BinaryBlockHeaderV1 {
public:
    // First byte of a header in this layout.
    static constexpr uint8_t VERSION_BYTE = 0x01;

    // In the order of the fields they stand for.
    static constexpr uint8_t FLAG_EPOCH_ID = 1 << 0;
    static constexpr uint8_t FLAG_SIGNATURE = 1 << 1;
    static constexpr uint8_t FLAG_REENCRYPTION_THRESHOLD_SIG = 1 << 2;
    static constexpr uint8_t FLAG_DA_SIG = 1 << 3;
    static constexpr uint8_t ALL_FLAGS =
        FLAG_EPOCH_ID | FLAG_SIGNATURE | FLAG_REENCRYPTION_THRESHOLD_SIG | FLAG_DA_SIG;

    // The default limit per block (MAX_TRANSACTIONS_PER_BLOCK). A block with more
    // has no binary form.
    static constexpr size_t MAX_TRANSACTIONS = 8 * 1024;
    // Chosen for this layout; consensus has no such limit. A chain of 16 nodes
    // needs 11 shares. A header with more than this has no binary form.
    static constexpr size_t MAX_DA_SIG_SHARES = 256;

    // Returns nullopt if the header has no binary form: a text (hash or signature)
    // cannot be rebuilt exactly from bytes, or there are more transactions or DA
    // shares than the limits above.
    [[nodiscard]] static std::optional< std::vector< uint8_t > > write(
        const CommittedBlockHeader& _header );

    // Returns nullptr if the bytes are not a valid header of this build in this
    // layout. Safe on untrusted input: work and memory are bounded by the limits above.
    [[nodiscard]] static ptr< CommittedBlockHeader > read( std::span< const uint8_t > _bytes );
};
