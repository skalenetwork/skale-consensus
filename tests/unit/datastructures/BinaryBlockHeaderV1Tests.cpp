#include "SkaleCommon.h"
#include "Log.h"

#include "datastructures/CommittedBlock.h"
#include "headers/BinaryBlockHeaderV1.h"
#include "headers/BlockHeaderFieldCodec.h"
#include "headers/CommittedBlockHeader.h"
#include "thirdparty/catch.hpp"

#include <numeric>
#include <random>
#include <vector>

using Bytes = std::vector< uint8_t >;
using Codec = BlockHeaderFieldCodec;
// The tests describe a header by its JSON object. It holds every field.
using Json = nlohmann::json;

namespace {

std::optional< Bytes > write( Json _header ) {
    return BinaryBlockHeaderV1::write( CommittedBlockHeader( _header ) );
}

Bytes written( const Json& _header ) {
    auto bytes = write( _header );
    CATCH_REQUIRE( bytes.has_value() );
    return *bytes;
}

std::optional< Json > read( const Bytes& _bytes ) {
    auto header = BinaryBlockHeaderV1::read( _bytes );
    if ( !header )
        return std::nullopt;
    return Json::parse( header->serializeToString() );
}

template < size_t N >
std::array< uint8_t, N > countingBytes( uint8_t _first ) {
    std::array< uint8_t, N > bytes{};
    std::iota( bytes.begin(), bytes.end(), _first );
    return bytes;
}

void append( Bytes& _bytes, std::initializer_list< uint8_t > _more ) {
    _bytes.insert( _bytes.end(), _more );
}

template < size_t N >
void append( Bytes& _bytes, const std::array< uint8_t, N >& _more ) {
    _bytes.insert( _bytes.end(), _more.begin(), _more.end() );
}

#ifdef BITE
// every BITE header has an epoch
constexpr uint8_t BASE_FLAGS = BinaryBlockHeaderV1::FLAG_EPOCH_ID;
constexpr size_t EPOCH_ID_LEN = 1;
constexpr uint8_t ALL_FLAGS_OF_BUILD = BinaryBlockHeaderV1::ALL_FLAGS;
#else
constexpr uint8_t BASE_FLAGS = 0;
constexpr size_t EPOCH_ID_LEN = 0;
constexpr uint8_t ALL_FLAGS_OF_BUILD =
    BinaryBlockHeaderV1::FLAG_SIGNATURE | BinaryBlockHeaderV1::FLAG_DA_SIG;
#endif

// A header with small values and no optional field but the signature, so that
// its bytes can be written out by hand.
Json smallHeader() {
    Json header;
    header["type"] = "Blck";
    header["schainID"] = 1U;
    header["proposerIndex"] = 3U;
    header["proposerNodeID"] = 127U;
    header["blockID"] = 300U;
#ifdef BITE
    header["epochID"] = 9U;
#endif
    header["timeStamp"] = 128U;
    header["timeStampMs"] = 0U;
    header["hash"] = Codec::hashToHex( countingBytes< 32 >( 0x00 ) );
    header["sr"] = Codec::stateRootToDecimal( countingBytes< 32 >( 0x20 ) );
    header["sig"] = Codec::ecdsaSignatureToText(
        { 27, countingBytes< 32 >( 0x40 ), countingBytes< 32 >( 0x60 ) } );
    header["thrSig"] = Codec::blsSignatureToText( { countingBytes< 32 >( 0x80 ),
        countingBytes< 32 >( 0xA0 ), countingBytes< 32 >( 0xC0 ), 5 } );
    header["sizes"] = std::vector< uint64_t >{ 110, 128 };
    return header;
}

// the bytes of smallHeader(), field by field
Bytes smallHeaderBytes() {
    Bytes bytes;
    append( bytes, { 0x01 } );  // version
#ifdef BITE
    append( bytes, { 0x03 } );  // flags: epoch and signature
#else
    append( bytes, { 0x02 } );  // flags: only the signature
#endif
    append( bytes, { 0x01 } );        // schainID 1
    append( bytes, { 0x03 } );        // proposerIndex 3
    append( bytes, { 0x7F } );        // proposerNodeID 127
    append( bytes, { 0xAC, 0x02 } );  // blockID 300
#ifdef BITE
    append( bytes, { 0x09 } );  // epochID 9
#endif
    append( bytes, { 0x80, 0x01 } );               // timeStamp 128
    append( bytes, { 0x00 } );                     // timeStampMs 0
    append( bytes, countingBytes< 32 >( 0x00 ) );  // hash
    append( bytes, countingBytes< 32 >( 0x20 ) );  // stateRoot
    append( bytes, { 27 } );                       // signature v
    append( bytes, countingBytes< 32 >( 0x40 ) );  // signature r
    append( bytes, countingBytes< 32 >( 0x60 ) );  // signature s
    append( bytes, countingBytes< 32 >( 0x80 ) );  // thresholdSig x
    append( bytes, countingBytes< 32 >( 0xA0 ) );  // thresholdSig y
    append( bytes, countingBytes< 32 >( 0xC0 ) );  // thresholdSig hintValue
    append( bytes, { 0x05 } );                     // thresholdSig hintCounter 5
    append( bytes, { 0x02 } );                     // two transactions
    append( bytes, { 0x6E } );                     // size 110
    append( bytes, { 0x80, 0x01 } );               // size 128
    return bytes;
}

// offsets into smallHeaderBytes()
constexpr size_t FLAGS_OFFSET = 1;
constexpr size_t PROPOSER_INDEX_OFFSET = 3;
constexpr size_t BLOCK_ID_OFFSET = 5;
constexpr size_t EPOCH_ID_OFFSET = 7;
constexpr size_t TIME_STAMP_OFFSET = EPOCH_ID_OFFSET + EPOCH_ID_LEN;
constexpr size_t TIME_STAMP_MS_OFFSET = TIME_STAMP_OFFSET + 2;
constexpr size_t HASH_OFFSET = TIME_STAMP_MS_OFFSET + 1;
constexpr size_t SIGNATURE_OFFSET = HASH_OFFSET + 32 + 32;
constexpr size_t ECDSA_SIGNATURE_LEN = 1 + 32 + 32;
constexpr size_t SMALL_BLS_SIGNATURE_LEN = 3 * 32 + 1;
constexpr size_t DA_SIG_SHARE_LEN = 1 + 64 + 32 + ECDSA_SIGNATURE_LEN;
constexpr size_t TRANSACTION_COUNT_OFFSET =
    SIGNATURE_OFFSET + ECDSA_SIGNATURE_LEN + SMALL_BLS_SIGNATURE_LEN;

DaSigShareBytes smallDaSigShare( uint8_t _signerIndex ) {
    return { _signerIndex, countingBytes< 64 >( _signerIndex ), countingBytes< 32 >( 0x02 ),
        { 28, countingBytes< 32 >( 0x03 ), countingBytes< 32 >( 0x04 ) } };
}

std::string smallDaSig( size_t _shareCount ) {
    std::vector< DaSigShareBytes > shares;
    for ( size_t i = 1; i <= _shareCount; i++ )
        shares.push_back( smallDaSigShare( static_cast< uint8_t >( i ) ) );
    return Codec::daSignatureToText( shares );
}

// smallHeader() with every field a header of this build can have
Json smallHeaderWithAllFields() {
    Json header = smallHeader();
#ifdef BITE
    header["reencryptionThrSig"] = Codec::blsSignatureToText( { countingBytes< 32 >( 0x10 ),
        countingBytes< 32 >( 0x11 ), countingBytes< 32 >( 0x12 ), 0 } );
#endif
    header["daSig"] = smallDaSig( 2 );
    return header;
}

// smallHeader() as a default block has it: without a signature
Json smallHeaderWithoutSignature() {
    Json header = smallHeader();
    header["sig"] = "EMPTY";
    return header;
}

}  // namespace

CATCH_TEST_CASE(
    "Binary header layout 1, byte by byte", "[unit][datastructures][binary-block-header]" ) {
    CATCH_REQUIRE( smallHeaderBytes().at( BLOCK_ID_OFFSET ) == 0xAC );
    CATCH_REQUIRE( smallHeaderBytes().at( TRANSACTION_COUNT_OFFSET ) == 0x02 );

    CATCH_REQUIRE( written( smallHeader() ) == smallHeaderBytes() );
    CATCH_REQUIRE( read( smallHeaderBytes() ) == smallHeader() );
}

CATCH_TEST_CASE( "Binary header layout 1 without a signature, byte by byte",
    "[unit][datastructures][binary-block-header]" ) {
    // the same bytes with the flag off and the signature left out
    Bytes bytes = smallHeaderBytes();
    bytes.at( FLAGS_OFFSET ) = BASE_FLAGS;
    auto signatureStart = bytes.begin() + SIGNATURE_OFFSET;
    bytes.erase( signatureStart, signatureStart + ECDSA_SIGNATURE_LEN );

    CATCH_REQUIRE( written( smallHeaderWithoutSignature() ) == bytes );
    CATCH_REQUIRE( read( bytes ) == smallHeaderWithoutSignature() );
}

CATCH_TEST_CASE( "Binary header layout 1 with the optional fields, byte by byte",
    "[unit][datastructures][binary-block-header]" ) {
    Bytes bytes = smallHeaderBytes();
    bytes.at( FLAGS_OFFSET ) = ALL_FLAGS_OF_BUILD;
#ifdef BITE
    Bytes reencryptionSig;
    append( reencryptionSig, countingBytes< 32 >( 0x10 ) );  // x
    append( reencryptionSig, countingBytes< 32 >( 0x11 ) );  // y
    append( reencryptionSig, countingBytes< 32 >( 0x12 ) );  // hintValue
    append( reencryptionSig, { 0x00 } );                     // hintCounter 0
    bytes.insert(
        bytes.begin() + TRANSACTION_COUNT_OFFSET, reencryptionSig.begin(), reencryptionSig.end() );
#endif
    append( bytes, { 0x02 } );  // two DA shares
    for ( uint8_t signerIndex : { 1, 2 } ) {
        append( bytes, { signerIndex } );
        append( bytes, countingBytes< 64 >( signerIndex ) );  // sessionSignature
        append( bytes, countingBytes< 32 >( 0x02 ) );         // sessionPublicKey
        append( bytes, { 28 } );                              // sessionKeySignature v
        append( bytes, countingBytes< 32 >( 0x03 ) );         // sessionKeySignature r
        append( bytes, countingBytes< 32 >( 0x04 ) );         // sessionKeySignature s
    }

    CATCH_REQUIRE( written( smallHeaderWithAllFields() ) == bytes );
    CATCH_REQUIRE( read( bytes ) == smallHeaderWithAllFields() );
}

CATCH_TEST_CASE(
    "Binary header flags keep their values", "[unit][datastructures][binary-block-header]" ) {
    // they are part of the stored bytes, so they must never change
    CATCH_REQUIRE( BinaryBlockHeaderV1::FLAG_EPOCH_ID == 0x01 );
    CATCH_REQUIRE( BinaryBlockHeaderV1::FLAG_SIGNATURE == 0x02 );
    CATCH_REQUIRE( BinaryBlockHeaderV1::FLAG_REENCRYPTION_THRESHOLD_SIG == 0x04 );
    CATCH_REQUIRE( BinaryBlockHeaderV1::FLAG_DA_SIG == 0x08 );
}

CATCH_TEST_CASE( "Binary header flags follow the optional fields that are set",
    "[unit][datastructures][binary-block-header]" ) {
    Json withoutOptionalFields = smallHeaderWithoutSignature();
    Json withDaSig = withoutOptionalFields;
    withDaSig["daSig"] = smallDaSig( 1 );

    CATCH_REQUIRE( written( withoutOptionalFields ).at( FLAGS_OFFSET ) == BASE_FLAGS );
    CATCH_REQUIRE( written( smallHeader() ).at( FLAGS_OFFSET ) ==
                   ( BASE_FLAGS | BinaryBlockHeaderV1::FLAG_SIGNATURE ) );
    CATCH_REQUIRE( written( withDaSig ).at( FLAGS_OFFSET ) ==
                   ( BASE_FLAGS | BinaryBlockHeaderV1::FLAG_DA_SIG ) );
    CATCH_REQUIRE( read( written( withDaSig ) ) == withDaSig );

#ifdef BITE
    Json withReencryptionSig = withoutOptionalFields;
    withReencryptionSig["reencryptionThrSig"] = smallHeader()["thrSig"];
    CATCH_REQUIRE( written( withReencryptionSig ).at( FLAGS_OFFSET ) ==
                   ( BASE_FLAGS | BinaryBlockHeaderV1::FLAG_REENCRYPTION_THRESHOLD_SIG ) );
    CATCH_REQUIRE( read( written( withReencryptionSig ) ) == withReencryptionSig );
#endif
}

CATCH_TEST_CASE( "Binary header with extreme values reads back unchanged",
    "[unit][datastructures][binary-block-header]" ) {
    constexpr uint64_t MAX_U64 = std::numeric_limits< uint64_t >::max();
    const Uint256Bytes zero{};
    Uint256Bytes maxNumber;
    maxNumber.fill( 0xFF );
    auto daSigOf = []( uint64_t _signerIndex, const Uint256Bytes& _number ) {
        DaSigShareBytes share = smallDaSigShare( 1 );
        share.signerIndex = _signerIndex;
        share.sessionSignature.fill( _number.front() );
        share.sessionPublicKey = _number;
        share.sessionKeySignature = { _number.front(), _number, _number };
        return Codec::daSignatureToText( { share } );
    };

    Json largest = smallHeaderWithAllFields();
    for ( const char* field :
        { "schainID", "proposerIndex", "proposerNodeID", "blockID", "timeStamp" } )
        largest[field] = MAX_U64;
    largest["timeStampMs"] = std::numeric_limits< uint32_t >::max();
    largest["hash"] = Codec::hashToHex( maxNumber );
    largest["sr"] = Codec::stateRootToDecimal( maxNumber );
    largest["sig"] = Codec::ecdsaSignatureToText( { 255, maxNumber, maxNumber } );
    largest["thrSig"] = Codec::blsSignatureToText( { maxNumber, maxNumber, maxNumber, MAX_U64 } );
    largest["sizes"] = std::vector< uint64_t >{ 0, MAX_U64 };
    largest["daSig"] = daSigOf( MAX_U64, maxNumber );

    Json smallest = smallHeaderWithAllFields();
    for ( const char* field :
        { "schainID", "proposerIndex", "proposerNodeID", "blockID", "timeStampMs" } )
        smallest[field] = 0U;
    smallest["timeStamp"] = 1U;  // non-BITE headers always need one
    smallest["hash"] = Codec::hashToHex( zero );
    smallest["sr"] = Codec::stateRootToDecimal( zero );
    smallest["sig"] = Codec::ecdsaSignatureToText( { 0, zero, zero } );
    smallest["thrSig"] = Codec::blsSignatureToText( { zero, zero, zero, 0 } );
    smallest["sizes"] = Json::array();
    smallest["daSig"] = daSigOf( 0, zero );

#ifdef BITE
    largest["epochID"] = MAX_U64;
    largest["reencryptionThrSig"] = largest["thrSig"];
    smallest["epochID"] = 0U;
    smallest["reencryptionThrSig"] = smallest["thrSig"];
#endif

    CATCH_REQUIRE( read( written( largest ) ) == largest );
    CATCH_REQUIRE( read( written( smallest ) ) == smallest );
}

CATCH_TEST_CASE( "Binary header needs a timestamp if the block has a proposer",
    "[unit][datastructures][binary-block-header]" ) {
    // timeStamp 128 is 80 01; the shortest form of 0 is 00
    Bytes withoutTimeStamp = smallHeaderBytes();
    withoutTimeStamp.at( TIME_STAMP_OFFSET ) = 0x00;
    withoutTimeStamp.erase( withoutTimeStamp.begin() + TIME_STAMP_OFFSET + 1 );
    CATCH_REQUIRE_FALSE( read( withoutTimeStamp ) );

    // the same bytes for proposer index 0
    withoutTimeStamp.at( PROPOSER_INDEX_OFFSET ) = 0x00;
#ifdef BITE
    auto header = read( withoutTimeStamp );
    CATCH_REQUIRE( header.has_value() );
    CATCH_REQUIRE( write( *header ) == withoutTimeStamp );
#else
    CATCH_REQUIRE_FALSE( read( withoutTimeStamp ) );
#endif
}

CATCH_TEST_CASE( "Binary header with fields of the other build is rejected",
    "[unit][datastructures][binary-block-header]" ) {
    Bytes bytes = smallHeaderBytes();
    auto epoch = bytes.begin() + EPOCH_ID_OFFSET;
#ifdef BITE
    // a header of a non-BITE build: no epoch
    bytes.erase( epoch );
    bytes.at( FLAGS_OFFSET ) &= ~BinaryBlockHeaderV1::FLAG_EPOCH_ID;
#else
    // a header of a BITE build: with an epoch
    bytes.insert( epoch, 0x09 );
    bytes.at( FLAGS_OFFSET ) |= BinaryBlockHeaderV1::FLAG_EPOCH_ID;
#endif
    CATCH_REQUIRE_FALSE( read( bytes ) );

#ifndef BITE
    // a second BLS signature behind the first one
    Bytes withReencryptionSig = smallHeaderBytes();
    Bytes sig( withReencryptionSig.begin() + TRANSACTION_COUNT_OFFSET - SMALL_BLS_SIGNATURE_LEN,
        withReencryptionSig.begin() + TRANSACTION_COUNT_OFFSET );
    withReencryptionSig.insert(
        withReencryptionSig.begin() + TRANSACTION_COUNT_OFFSET, sig.begin(), sig.end() );
    withReencryptionSig.at( FLAGS_OFFSET ) |= BinaryBlockHeaderV1::FLAG_REENCRYPTION_THRESHOLD_SIG;
    CATCH_REQUIRE_FALSE( read( withReencryptionSig ) );
#endif
}

CATCH_TEST_CASE( "Binary header rejects bytes of another format",
    "[unit][datastructures][binary-block-header]" ) {
    Bytes wrongVersion = smallHeaderBytes();
    wrongVersion.front() = 0x02;
    Bytes json{ '{', '}' };

    CATCH_REQUIRE_FALSE( read( {} ) );
    CATCH_REQUIRE_FALSE( read( { BinaryBlockHeaderV1::VERSION_BYTE } ) );
    CATCH_REQUIRE_FALSE( read( wrongVersion ) );
    CATCH_REQUIRE_FALSE( read( json ) );
}

CATCH_TEST_CASE( "Binary header rejects truncated and extended bytes",
    "[unit][datastructures][binary-block-header]" ) {
    for ( const Bytes& bytes : { smallHeaderBytes(), written( smallHeaderWithAllFields() ) } ) {
        for ( size_t len = 0; len < bytes.size(); len++ ) {
            CATCH_REQUIRE_FALSE( BinaryBlockHeaderV1::read( { bytes.data(), len } ) );
        }

        Bytes extended = bytes;
        extended.push_back( 0x00 );
        CATCH_REQUIRE_FALSE( read( extended ) );
    }
}

CATCH_TEST_CASE( "Binary header rejects flags it does not know",
    "[unit][datastructures][binary-block-header]" ) {
    for ( uint8_t unknownFlag : { 0x10, 0x20, 0x40, 0x80 } ) {
        Bytes bytes = smallHeaderBytes();
        bytes.at( FLAGS_OFFSET ) |= unknownFlag;

        CATCH_REQUIRE_FALSE( read( bytes ) );
    }
}

CATCH_TEST_CASE( "Binary header rejects a flag whose field is missing",
    "[unit][datastructures][binary-block-header]" ) {
    for ( uint8_t flag : { BinaryBlockHeaderV1::FLAG_REENCRYPTION_THRESHOLD_SIG,
              BinaryBlockHeaderV1::FLAG_DA_SIG } ) {
        Bytes bytes = smallHeaderBytes();
        bytes.at( FLAGS_OFFSET ) |= flag;

        CATCH_REQUIRE_FALSE( read( bytes ) );
    }

    Bytes withoutSignature = written( smallHeaderWithoutSignature() );
    withoutSignature.at( FLAGS_OFFSET ) |= BinaryBlockHeaderV1::FLAG_SIGNATURE;
    CATCH_REQUIRE_FALSE( read( withoutSignature ) );
}

CATCH_TEST_CASE( "Binary header rejects a signature its flags do not announce",
    "[unit][datastructures][binary-block-header]" ) {
    Bytes bytes = smallHeaderBytes();
    bytes.at( FLAGS_OFFSET ) = BASE_FLAGS;

    CATCH_REQUIRE_FALSE( read( bytes ) );
}

CATCH_TEST_CASE( "Binary header rejects a number in a longer form",
    "[unit][datastructures][binary-block-header]" ) {
    // blockID 300 as ac 82 00 instead of ac 02
    Bytes bytes = smallHeaderBytes();
    bytes.at( BLOCK_ID_OFFSET + 1 ) = 0x82;
    bytes.insert( bytes.begin() + BLOCK_ID_OFFSET + 2, 0x00 );

    CATCH_REQUIRE_FALSE( read( bytes ) );
}

CATCH_TEST_CASE( "Binary header keeps timeStampMs within 32 bits",
    "[unit][datastructures][binary-block-header]" ) {
    auto withTimeStampMs = []( std::initializer_list< uint8_t > _varint ) {
        Bytes bytes = smallHeaderBytes();
        bytes.erase( bytes.begin() + TIME_STAMP_MS_OFFSET );
        bytes.insert( bytes.begin() + TIME_STAMP_MS_OFFSET, _varint );
        return bytes;
    };

    // 2^32 - 1
    auto largest = read( withTimeStampMs( { 0xFF, 0xFF, 0xFF, 0xFF, 0x0F } ) );
    CATCH_REQUIRE( largest.has_value() );
    CATCH_REQUIRE( largest->at( "timeStampMs" ) == std::numeric_limits< uint32_t >::max() );
    // 2^32
    CATCH_REQUIRE_FALSE( read( withTimeStampMs( { 0x80, 0x80, 0x80, 0x80, 0x10 } ) ) );
}

CATCH_TEST_CASE( "Binary header rejects a DA signature without shares",
    "[unit][datastructures][binary-block-header]" ) {
    Bytes bytes = smallHeaderBytes();
    bytes.at( FLAGS_OFFSET ) |= BinaryBlockHeaderV1::FLAG_DA_SIG;
    bytes.push_back( 0x00 );  // share count

    CATCH_REQUIRE_FALSE( read( bytes ) );
}

CATCH_TEST_CASE( "Binary header rejects counts the input cannot hold",
    "[unit][datastructures][binary-block-header]" ) {
    // one more transaction than there are bytes
    Bytes oneTooMany = smallHeaderBytes();
    oneTooMany.at( TRANSACTION_COUNT_OFFSET ) = 0x04;
    CATCH_REQUIRE_FALSE( read( oneTooMany ) );

    // 2^64 - 1 transactions
    Bytes hugeCount = smallHeaderBytes();
    hugeCount.resize( TRANSACTION_COUNT_OFFSET );
    append( hugeCount, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01 } );
    CATCH_REQUIRE_FALSE( read( hugeCount ) );

    // 200 shares announced, one byte of them present
    Bytes manyShares = smallHeaderBytes();
    manyShares.at( FLAGS_OFFSET ) |= BinaryBlockHeaderV1::FLAG_DA_SIG;
    append( manyShares, { 0xC8, 0x01, 0x00 } );
    CATCH_REQUIRE_FALSE( read( manyShares ) );
}

CATCH_TEST_CASE( "Binary header limits the number of transactions",
    "[unit][datastructures][binary-block-header]" ) {
    Json full = smallHeader();
    full["sizes"] = std::vector< uint64_t >( BinaryBlockHeaderV1::MAX_TRANSACTIONS, 100 );
    CATCH_REQUIRE( read( written( full ) ) == full );

    Json overfull = full;
    overfull["sizes"].push_back( 100U );
    CATCH_REQUIRE_FALSE( write( overfull ).has_value() );

    // the same header written by hand: count 8193 = 81 40, then 8193 sizes
    Bytes overfullBytes = smallHeaderBytes();
    overfullBytes.resize( TRANSACTION_COUNT_OFFSET );
    append( overfullBytes, { 0x81, 0x40 } );
    overfullBytes.insert( overfullBytes.end(), BinaryBlockHeaderV1::MAX_TRANSACTIONS + 1, 100 );
    CATCH_REQUIRE_FALSE( read( overfullBytes ) );

    // and one transaction less is accepted, so the count is what was rejected
    Bytes fullBytes = smallHeaderBytes();
    fullBytes.resize( TRANSACTION_COUNT_OFFSET );
    append( fullBytes, { 0x80, 0x40 } );
    fullBytes.insert( fullBytes.end(), BinaryBlockHeaderV1::MAX_TRANSACTIONS, 100 );
    CATCH_REQUIRE( read( fullBytes ) == full );
}

CATCH_TEST_CASE( "Binary header limits the number of DA shares",
    "[unit][datastructures][binary-block-header]" ) {
    Json full = smallHeader();
    full["daSig"] = smallDaSig( BinaryBlockHeaderV1::MAX_DA_SIG_SHARES );
    Bytes fullBytes = written( full );
    CATCH_REQUIRE( read( fullBytes ) == full );

    Json overfull = full;
    overfull["daSig"] = smallDaSig( BinaryBlockHeaderV1::MAX_DA_SIG_SHARES + 1 );
    CATCH_REQUIRE_FALSE( write( overfull ).has_value() );

    // by hand: raise the count from 256 (80 02) to 257 (81 02) and add a share
    size_t shareCountOffset = smallHeaderBytes().size();
    CATCH_REQUIRE( fullBytes.at( shareCountOffset ) == 0x80 );
    Bytes overfullBytes = fullBytes;
    overfullBytes.at( shareCountOffset ) = 0x81;
    overfullBytes.insert(
        overfullBytes.end(), fullBytes.end() - DA_SIG_SHARE_LEN, fullBytes.end() );
    CATCH_REQUIRE_FALSE( read( overfullBytes ) );
}

CATCH_TEST_CASE( "Binary header has one byte sequence per header",
    "[unit][datastructures][binary-block-header]" ) {
    // Flip bytes of a valid header. Whatever still reads must be a different
    // header that writes back to exactly the flipped bytes.
    const Bytes valid = written( smallHeaderWithAllFields() );
    const Json original = smallHeaderWithAllFields();
    size_t stillValid = 0;

    for ( size_t i = 0; i < valid.size(); i++ ) {
        for ( uint8_t flip : { 0x01, 0x80, 0xFF } ) {
            Bytes mutated = valid;
            mutated[i] ^= flip;

            auto header = read( mutated );
            if ( !header )
                continue;

            stillValid++;
            CATCH_REQUIRE( *header != original );
            CATCH_REQUIRE( write( *header ) == mutated );
        }
    }

    // most bytes are hash and signature bytes, where every value is valid
    CATCH_REQUIRE( stillValid > valid.size() );
}

CATCH_TEST_CASE(
    "Binary header reader survives random bytes", "[unit][datastructures][binary-block-header]" ) {
    std::mt19937 random( 20261221 );
    const Bytes valid = written( smallHeaderWithAllFields() );
    size_t accepted = 0;

    for ( int round = 0; round < 50000; round++ ) {
        Bytes bytes;
        if ( round % 2 == 0 ) {
            // random bytes behind a valid version and flags byte
            bytes.resize( random() % 600 );
            for ( auto& byte : bytes )
                byte = static_cast< uint8_t >( random() );
            if ( bytes.size() >= 2 ) {
                bytes[0] = BinaryBlockHeaderV1::VERSION_BYTE;
                bytes[1] = ( bytes[1] & ALL_FLAGS_OF_BUILD ) | BASE_FLAGS;
            }
        } else {
            // a valid header with a random stretch overwritten and a random length
            bytes = valid;
            size_t start = random() % bytes.size();
            size_t len = random() % 8;
            for ( size_t i = start; i < std::min( start + len, bytes.size() ); i++ )
                bytes[i] = static_cast< uint8_t >( random() );
            if ( random() % 4 == 0 )
                bytes.resize( random() % ( bytes.size() + 1 ) );
        }

        auto header = read( bytes );
        if ( header ) {
            accepted++;
            CATCH_REQUIRE( write( *header ) == bytes );
        }
    }

    // the second kind of input is often still a valid header
    CATCH_REQUIRE( accepted > 1000 );
}
