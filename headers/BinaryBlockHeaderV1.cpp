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

    @file BinaryBlockHeaderV1.cpp
*/

#include "BinaryBlockHeaderV1.h"

#include <limits>

#include "BlockHeaderFieldCodec.h"
#include "CommittedBlockHeader.h"
#include "Log.h"
#include "datastructures/BlockProposal.h"
#include "utils/BinaryReader.h"
#include "utils/BinaryWriter.h"

// read() and write() below list the fields in the same order as the layout in
// the header file. Keep the three in step.

namespace {

using Codec = BlockHeaderFieldCodec;

// The flags every header of this build has, and the flags it can have.
#ifdef BITE
constexpr uint8_t REQUIRED_FLAGS = BinaryBlockHeaderV1::FLAG_EPOCH_ID;
constexpr uint8_t ALLOWED_FLAGS = BinaryBlockHeaderV1::ALL_FLAGS;
#else
constexpr uint8_t REQUIRED_FLAGS = 0;
constexpr uint8_t ALLOWED_FLAGS =
    BinaryBlockHeaderV1::FLAG_SIGNATURE | BinaryBlockHeaderV1::FLAG_DA_SIG;
#endif

// ---- parts that appear more than once ----

Uint256Bytes read32Bytes( BinaryReader& _in ) {
    Uint256Bytes bytes{};
    _in.readBytes( bytes );
    return bytes;
}

void writeEcdsaSignature( BinaryWriter& _out, const EcdsaSignatureBytes& _signature ) {
    _out.writeByte( _signature.v );
    _out.writeBytes( _signature.r );
    _out.writeBytes( _signature.s );
}

EcdsaSignatureBytes readEcdsaSignature( BinaryReader& _in ) {
    EcdsaSignatureBytes signature;
    signature.v = _in.readByte();
    _in.readBytes( signature.r );
    _in.readBytes( signature.s );
    return signature;
}

void writeBlsSignature( BinaryWriter& _out, const BlsSignatureBytes& _signature ) {
    _out.writeBytes( _signature.x );
    _out.writeBytes( _signature.y );
    _out.writeBytes( _signature.hintValue );
    _out.writeVarint( _signature.hintCounter );
}

BlsSignatureBytes readBlsSignature( BinaryReader& _in ) {
    BlsSignatureBytes signature;
    _in.readBytes( signature.x );
    _in.readBytes( signature.y );
    _in.readBytes( signature.hintValue );
    signature.hintCounter = _in.readVarint();
    return signature;
}

void writeDaSigShare( BinaryWriter& _out, const DaSigShareBytes& _share ) {
    _out.writeVarint( _share.signerIndex );
    _out.writeBytes( _share.sessionSignature );
    _out.writeBytes( _share.sessionPublicKey );
    writeEcdsaSignature( _out, _share.sessionKeySignature );
}

DaSigShareBytes readDaSigShare( BinaryReader& _in ) {
    DaSigShareBytes share;
    share.signerIndex = _in.readVarint();
    _in.readBytes( share.sessionSignature );
    _in.readBytes( share.sessionPublicKey );
    share.sessionKeySignature = readEcdsaSignature( _in );
    return share;
}

// ---- smallest sizes, used to bound a count by the bytes that are left ----

constexpr size_t MIN_VARINT_LEN = 1;
constexpr size_t ECDSA_SIGNATURE_LEN = 1 + 2 * std::tuple_size< Uint256Bytes >::value;
constexpr size_t MIN_DA_SIG_SHARE_LEN =
    MIN_VARINT_LEN + std::tuple_size< Ed25519SignatureBytes >::value +
    std::tuple_size< Ed25519PublicKeyBytes >::value + ECDSA_SIGNATURE_LEN;

// ---- only a hint for how much memory write() reserves ----

// Room for every field except the transaction sizes and the DA shares.
constexpr size_t OTHER_FIELDS_LEN_ESTIMATE = 512;
constexpr size_t TRANSACTION_SIZE_LEN_ESTIMATE = 2;

}  // namespace


std::optional< std::vector< uint8_t > > BinaryBlockHeaderV1::write(
    const CommittedBlockHeader& _header ) {
    CHECK_STATE( _header.isComplete() );

    // 1. Convert the texts to bytes. Each result is empty if the text has no exact byte form.
    auto hash = Codec::hexToHash( _header.blockHash );
    auto stateRoot = Codec::decimalToStateRoot( _header.stateRoot.str() );
    auto thresholdSig = Codec::textToBlsSignature( _header.thresholdSig );
    if ( !hash || !stateRoot || !thresholdSig || !_header.transactionSizes )
        return std::nullopt;

    uint8_t flags = REQUIRED_FLAGS;

    std::optional< EcdsaSignatureBytes > signature;
    if ( _header.signature != BlockProposal::NO_SIGNATURE ) {
        signature = Codec::textToEcdsaSignature( _header.signature );
        if ( !signature )
            return std::nullopt;
        flags |= FLAG_SIGNATURE;
    }

#ifdef BITE
    std::optional< BlsSignatureBytes > reencryptionThresholdSig;
    if ( _header.reencryptionThresholdSig && !_header.reencryptionThresholdSig->empty() ) {
        reencryptionThresholdSig = Codec::textToBlsSignature( *_header.reencryptionThresholdSig );
        if ( !reencryptionThresholdSig )
            return std::nullopt;
        flags |= FLAG_REENCRYPTION_THRESHOLD_SIG;
    }
#endif

    std::vector< DaSigShareBytes > daSigShares;
    if ( !_header.daSig.empty() ) {
        auto shares = Codec::textToDaSignature( _header.daSig );
        if ( !shares )
            return std::nullopt;
        daSigShares = std::move( *shares );
        flags |= FLAG_DA_SIG;
    }

    const auto& transactionSizes = *_header.transactionSizes;
    if ( transactionSizes.size() > MAX_TRANSACTIONS || daSigShares.size() > MAX_DA_SIG_SHARES )
        return std::nullopt;

    // 2. Write the fields in the order of the layout.
    BinaryWriter out;
    out.reserve( OTHER_FIELDS_LEN_ESTIMATE +
                 TRANSACTION_SIZE_LEN_ESTIMATE * transactionSizes.size() +
                 MIN_DA_SIG_SHARE_LEN * daSigShares.size() );

    out.writeByte( VERSION_BYTE );
    out.writeByte( flags );

    out.writeVarint( ( uint64_t ) _header.schainID );
    out.writeVarint( ( uint64_t ) _header.proposerIndex );
    out.writeVarint( ( uint64_t ) _header.proposerNodeID );
    out.writeVarint( ( uint64_t ) _header.blockID );
#ifdef BITE
    out.writeVarint( ( uint64_t ) _header.epochID );
#endif
    out.writeVarint( _header.timeStamp );
    out.writeVarint( _header.timeStampMs );

    out.writeBytes( *hash );
    out.writeBytes( *stateRoot );
    if ( signature )
        writeEcdsaSignature( out, *signature );

    writeBlsSignature( out, *thresholdSig );
#ifdef BITE
    if ( reencryptionThresholdSig )
        writeBlsSignature( out, *reencryptionThresholdSig );
#endif

    out.writeVarint( transactionSizes.size() );
    for ( uint64_t size : transactionSizes )
        out.writeVarint( size );

    if ( !daSigShares.empty() ) {
        out.writeVarint( daSigShares.size() );
        for ( const auto& share : daSigShares )
            writeDaSigShare( out, share );
    }

    return out.takeBytes();
}

ptr< CommittedBlockHeader > BinaryBlockHeaderV1::read( std::span< const uint8_t > _bytes ) {
    BinaryReader in( _bytes );

    uint8_t version = in.readByte();
    uint8_t flags = in.readByte();
    bool hasRequiredFlags = ( flags & REQUIRED_FLAGS ) == REQUIRED_FLAGS;
    bool hasOtherFlags = ( flags & ~ALLOWED_FLAGS ) != 0;
    if ( in.hasFailed() || version != VERSION_BYTE || !hasRequiredFlags || hasOtherFlags )
        return nullptr;

    ptr< CommittedBlockHeader > header( new CommittedBlockHeader() );

    header->schainID = schain_id( in.readVarint() );
    header->proposerIndex = schain_index( in.readVarint() );
    header->proposerNodeID = node_id( in.readVarint() );
    header->blockID = block_id( in.readVarint() );
#ifdef BITE
    header->epochID = epoch_id( in.readVarint() );
#endif
    header->timeStamp = in.readVarint();
    header->timeStampMs =
        static_cast< uint32_t >( in.readVarintUpTo( std::numeric_limits< uint32_t >::max() ) );

    header->blockHash = Codec::hashToHex( read32Bytes( in ) );
    header->stateRoot = u256( Codec::stateRootToDecimal( read32Bytes( in ) ) );
    header->signature = ( flags & FLAG_SIGNATURE ) ?
                            Codec::ecdsaSignatureToText( readEcdsaSignature( in ) ) :
                            BlockProposal::NO_SIGNATURE;

    header->thresholdSig = Codec::blsSignatureToText( readBlsSignature( in ) );
#ifdef BITE
    if ( flags & FLAG_REENCRYPTION_THRESHOLD_SIG )
        header->reencryptionThresholdSig = Codec::blsSignatureToText( readBlsSignature( in ) );
#endif

    size_t transactionCount = in.readCount( MIN_VARINT_LEN, MAX_TRANSACTIONS );
    header->transactionSizes = make_shared< std::vector< uint64_t > >();
    header->transactionSizes->reserve( transactionCount );
    for ( size_t i = 0; i < transactionCount; i++ )
        header->transactionSizes->push_back( in.readVarint() );

    if ( flags & FLAG_DA_SIG ) {
        size_t shareCount = in.readCount( MIN_DA_SIG_SHARE_LEN, MAX_DA_SIG_SHARES );
        // a header without a DA signature clears the flag; it never writes zero shares
        if ( shareCount == 0 )
            in.fail();
        std::vector< DaSigShareBytes > shares;
        shares.reserve( shareCount );
        for ( size_t i = 0; i < shareCount; i++ )
            shares.push_back( readDaSigShare( in ) );
        header->daSig = Codec::daSignatureToText( shares );
    }

    // rejects truncated input, bytes after the last field, and any failed read
    if ( !in.hasReadEverything() )
        return nullptr;

#ifdef BITE
    bool canLackTimeStamp = header->proposerIndex == 0;
#else
    bool canLackTimeStamp = false;
#endif
    // the same rule as BlockProposalHeader::addFields(), so that a header that is
    // accepted here can always be written as JSON too
    if ( header->timeStamp == 0 && !canLackTimeStamp )
        return nullptr;

    header->setComplete();
    return header;
}
