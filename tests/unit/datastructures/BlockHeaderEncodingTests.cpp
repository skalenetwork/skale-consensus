#include "SkaleCommon.h"
#include "Log.h"

#include "datastructures/CommittedBlock.h"
#include "headers/BlockHeaderEncoding.h"
#include "headers/BinaryBlockHeaderV1.h"
#include "headers/CommittedBlockHeader.h"
#include "thirdparty/catch.hpp"

#include "BlockHeaderTestVectors.h"

#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace block_header_test_vectors;

using Json = nlohmann::json;
using Bytes = std::vector< uint8_t >;

namespace {

CommittedBlockHeader headerFrom( Json _json ) {
    return CommittedBlockHeader( _json );
}

std::string_view asView( const Bytes& _bytes ) {
    return std::string_view( reinterpret_cast< const char* >( _bytes.data() ), _bytes.size() );
}

Bytes binaryOf( CommittedBlockHeader& _header ) {
    auto bytes = BlockHeaderEncoding::encodeBinary( _header );
    CATCH_REQUIRE( bytes.has_value() );
    return *bytes;
}

// a header of this build with every field set, in the binary layout
Bytes fullHeaderBinary() {
    auto header = headerFrom( fullCommittedHeaderJson() );
    return binaryOf( header );
}

}  // namespace

CATCH_TEST_CASE( "Header encoding is recognised by the first byte",
    "[unit][datastructures][block-header-encoding]" ) {
    using Encoding = BlockHeaderEncoding;

    CATCH_REQUIRE( Encoding::encodingOfFirstByte( '{' ) == HeaderEncoding::Json );
    CATCH_REQUIRE( Encoding::encodingOfFirstByte( BinaryBlockHeaderV1::VERSION_BYTE ) ==
                   HeaderEncoding::BinaryV1 );
    for ( uint8_t other : { 0x00, 0x02, 0x3C /* < */, 0x5B /* [ */, 0x7F, 0xFF } ) {
        CATCH_REQUIRE( Encoding::encodingOfFirstByte( other ) == HeaderEncoding::Unknown );
    }

    CATCH_REQUIRE( Encoding::encodingOf( "" ) == HeaderEncoding::Unknown );
    CATCH_REQUIRE( Encoding::encodingOf( "{\"a\":1}" ) == HeaderEncoding::Json );
    CATCH_REQUIRE(
        Encoding::encodingOf( asView( fullHeaderBinary() ) ) == HeaderEncoding::BinaryV1 );
}

CATCH_TEST_CASE( "Header read from its binary form is the same header",
    "[unit][datastructures][block-header-encoding]" ) {
    // Guards against a field that is added to the header classes but not to the
    // binary layout: the header read back would lose it.
    Json withoutDaSig = fullCommittedHeaderJson();
    withoutDaSig.erase( "daSig" );
    Json emptyBlock = fullCommittedHeaderJson();
    emptyBlock["sizes"] = Json::array();
    Json zeroStateRoot = fullCommittedHeaderJson();
    zeroStateRoot["sr"] = "0";
    // a default block: no proposer, so nobody signed it
    Json defaultBlock = committedHeaderJsonWithRequiredFieldsOnly();
    defaultBlock["proposerIndex"] = 0U;
    defaultBlock["proposerNodeID"] = 0U;
    defaultBlock["sig"] = "EMPTY";
    defaultBlock["sizes"] = Json::array();
    defaultBlock["sr"] = "0";

    for ( const Json& json :
        { fullCommittedHeaderJson(), committedHeaderJsonWithRequiredFieldsOnly(), withoutDaSig,
            emptyBlock, zeroStateRoot, defaultBlock } ) {
        auto header = headerFrom( json );

        Bytes binary = binaryOf( header );
        auto readBack = BlockHeaderEncoding::parseCommitted( asView( binary ) );

        CATCH_REQUIRE( readBack->serializeToString() == header.serializeToString() );
        CATCH_REQUIRE( binaryOf( *readBack ) == binary );
    }
}

CATCH_TEST_CASE( "Committed block header parses to the same header from both encodings",
    "[unit][datastructures][block-header-encoding]" ) {
    auto header = headerFrom( fullCommittedHeaderJson() );
    std::string json = header.serializeToString();
    Bytes binary = binaryOf( header );

    auto fromJson = BlockHeaderEncoding::parseCommitted( json );
    auto fromBinary = BlockHeaderEncoding::parseCommitted( asView( binary ) );

    CATCH_REQUIRE( fromJson->serializeToString() == json );
    CATCH_REQUIRE( fromBinary->serializeToString() == json );
    CATCH_REQUIRE( fromBinary->getThresholdSig() == BLS_SIGNATURE );
    CATCH_REQUIRE( fromBinary->getDaSig() == daSignatureText( 11 ) );
    CATCH_REQUIRE( fromBinary->getSignature() == ECDSA_SIGNATURE );
    CATCH_REQUIRE( fromBinary->getBlockHash() == BLOCK_HASH_HEX );
    CATCH_REQUIRE( 2 * binary.size() < json.size() );
}

CATCH_TEST_CASE( "Header whose text cannot be rebuilt from bytes has no binary form",
    "[unit][datastructures][block-header-encoding]" ) {
    // mock signatures of non-SGX runs
    Json mockSignature = fullCommittedHeaderJson();
    mockSignature["sig"] = BLOCK_HASH_HEX;
    Json mockThresholdSig = fullCommittedHeaderJson();
    mockThresholdSig["thrSig"] = BLOCK_HASH_HEX;
    Json mockDaSignature = fullCommittedHeaderJson();
    mockDaSignature["daSig"] = BLOCK_HASH_HEX;
    // a hint a peer sent with a leading zero
    Json unusualHint = fullCommittedHeaderJson();
    unusualHint["thrSig"] = "7:8:09:0";
    Json uppercaseHash = fullCommittedHeaderJson();
    uppercaseHash["hash"] = "000102030405060708090A0B0C0D0E0F101112131415161718191a1b1c1d1e1f";

    for ( const Json& json :
        { mockSignature, mockThresholdSig, mockDaSignature, unusualHint, uppercaseHash } ) {
        auto header = headerFrom( json );

        CATCH_REQUIRE_FALSE( BlockHeaderEncoding::encodeBinary( header ).has_value() );
        // it still has its JSON form
        CATCH_REQUIRE( BlockHeaderEncoding::parseCommitted( header.serializeToString() )
                           ->serializeToString() == header.serializeToString() );
    }
}

#ifdef BITE
CATCH_TEST_CASE( "Unusual reencryption signature has no binary form",
    "[unit][datastructures][block-header-encoding]" ) {
    Json json = fullCommittedHeaderJson();
    json["reencryptionThrSig"] = "7:8:09:0";
    auto header = headerFrom( json );

    CATCH_REQUIRE_FALSE( BlockHeaderEncoding::encodeBinary( header ).has_value() );
}
#endif

CATCH_TEST_CASE( "Committed header parser rejects bytes in no known encoding",
    "[unit][datastructures][block-header-encoding]" ) {
    Bytes binary = fullHeaderBinary();
    std::string valid( asView( binary ) );
    std::string truncated = valid.substr( 0, valid.size() - 1 );
    std::string trailingByte = valid + '\0';
    std::string unknownVersion = valid;
    unknownVersion.front() = 0x02;

    for ( const std::string& bytes : { std::string(), std::string( "{" ), std::string( "{}" ),
              std::string( "{\"blockID\":1" ), std::string( "[1,2,3]" ), std::string( 1, '\x01' ),
              truncated, trailingByte, unknownVersion } ) {
        CATCH_REQUIRE_THROWS( BlockHeaderEncoding::parseCommitted( bytes ) );
    }
}

CATCH_TEST_CASE( "JSON-only header parser rejects a binary header",
    "[unit][datastructures][block-header-encoding]" ) {
    auto header = headerFrom( fullCommittedHeaderJson() );
    Bytes binary = fullHeaderBinary();

    CATCH_REQUIRE_NOTHROW( BlockHeaderEncoding::parseJson( header.serializeToString() ) );
    CATCH_REQUIRE_THROWS( BlockHeaderEncoding::parseJson( asView( binary ) ) );
}

CATCH_TEST_CASE( "Printable form of a header never holds raw binary and is cut when long",
    "[unit][datastructures][block-header-encoding]" ) {
    auto header = headerFrom( fullCommittedHeaderJson() );
    std::string json = header.serializeToString();
    Bytes binary = fullHeaderBinary();

    CATCH_REQUIRE( BlockHeaderEncoding::toPrintable( json ) == json );
    CATCH_REQUIRE( BlockHeaderEncoding::toPrintable( std::string( "\x01\xa0", 2 ) ) ==
                   "hex of first 2 of 2 bytes:01a0" );
    CATCH_REQUIRE( BlockHeaderEncoding::toPrintable( "" ) == "hex of first 0 of 0 bytes:" );
    // starts like JSON but carries a newline, an escape character and a zero byte
    CATCH_REQUIRE( BlockHeaderEncoding::toPrintable( std::string( "{\n\x1b\0}", 5 ) ) ==
                   "hex of first 5 of 5 bytes:7b0a1b007d" );

    std::string printedBinary = BlockHeaderEncoding::toPrintable( asView( binary ) );
    std::string binaryPrefix = "hex of first 256 of " + std::to_string( binary.size() ) + " bytes:";
    CATCH_REQUIRE( printedBinary.substr( 0, binaryPrefix.size() ) == binaryPrefix );
    CATCH_REQUIRE( printedBinary.size() == binaryPrefix.size() + 2 * 256 );

    std::string longJson = "{" + std::string( 100000, 'a' ) + "}";
    std::string printedLongJson = BlockHeaderEncoding::toPrintable( longJson );
    CATCH_REQUIRE( printedLongJson.size() < 9000 );
    CATCH_REQUIRE( printedLongJson.find( "100002 characters in total" ) != std::string::npos );
}

CATCH_TEST_CASE( "Damaged binary header is rejected or is another header that can be written again",
    "[unit][datastructures][block-header-encoding]" ) {
    std::mt19937 random( 20261221 );
    const Bytes valid = fullHeaderBinary();
    size_t accepted = 0;

    for ( int round = 0; round < 5000; round++ ) {
        Bytes bytes = valid;
        size_t start = random() % bytes.size();
        size_t len = 1 + random() % 4;
        for ( size_t i = start; i < std::min( start + len, bytes.size() ); i++ )
            bytes[i] = static_cast< uint8_t >( random() );

        ptr< CommittedBlockHeader > header;
        try {
            header = BlockHeaderEncoding::parseCommitted( asView( bytes ) );
        } catch ( const std::exception& ) {
            continue;
        }

        accepted++;
        CATCH_REQUIRE( BlockHeaderEncoding::encodeBinary( *header ) == bytes );
        CATCH_REQUIRE_NOTHROW( header->serializeToString() );
    }

    CATCH_REQUIRE( accepted > 1000 );
}
