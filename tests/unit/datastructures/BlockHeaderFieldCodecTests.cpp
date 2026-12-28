#include "headers/BlockHeaderFieldCodec.h"
#include "thirdparty/catch.hpp"

#include "BlockHeaderTestVectors.h"

#include <numeric>
#include <string>

using namespace block_header_test_vectors;

namespace {

template < size_t N >
std::array< uint8_t, N > countingBytes( uint8_t _first ) {
    std::array< uint8_t, N > bytes{};
    std::iota( bytes.begin(), bytes.end(), _first );
    return bytes;
}
}  // namespace

CATCH_TEST_CASE(
    "Block hash converts between hex and bytes", "[unit][datastructures][block-header-codec]" ) {
    const std::string hex = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";

    auto hash = BlockHeaderFieldCodec::hexToHash( hex );

    CATCH_REQUIRE( hash == countingBytes< 32 >( 0 ) );
    CATCH_REQUIRE( BlockHeaderFieldCodec::hashToHex( *hash ) == hex );
}

CATCH_TEST_CASE( "Block hash in another spelling is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::hexToHash( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::hexToHash( std::string( 62, 'a' ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::hexToHash( std::string( 66, 'a' ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::hexToHash( std::string( 64, 'A' ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::hexToHash( std::string( 1000000, 'a' ) ) );
}

CATCH_TEST_CASE( "State root converts between decimal and 32 bytes",
    "[unit][datastructures][block-header-codec]" ) {
    StateRootBytes one{};
    one.back() = 1;
    StateRootBytes max{};
    max.fill( 0xff );

    CATCH_REQUIRE( BlockHeaderFieldCodec::decimalToStateRoot( "0" ) == StateRootBytes{} );
    CATCH_REQUIRE( BlockHeaderFieldCodec::decimalToStateRoot( "1" ) == one );
    CATCH_REQUIRE( BlockHeaderFieldCodec::decimalToStateRoot( UINT256_MAX_DECIMAL ) == max );

    CATCH_REQUIRE( BlockHeaderFieldCodec::stateRootToDecimal( StateRootBytes{} ) == "0" );
    CATCH_REQUIRE( BlockHeaderFieldCodec::stateRootToDecimal( one ) == "1" );
    CATCH_REQUIRE( BlockHeaderFieldCodec::stateRootToDecimal( max ) == UINT256_MAX_DECIMAL );
}

CATCH_TEST_CASE( "State root that is malformed or too large is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::decimalToStateRoot( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::decimalToStateRoot( "01" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::decimalToStateRoot( "0x1" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::decimalToStateRoot( UINT256_OVERFLOW_DECIMAL ) );
}

CATCH_TEST_CASE( "ECDSA signature converts between sgxwallet text and bytes",
    "[unit][datastructures][block-header-codec]" ) {
    auto signature = BlockHeaderFieldCodec::textToEcdsaSignature( ECDSA_SIGNATURE );

    CATCH_REQUIRE( signature );
    CATCH_REQUIRE( signature->v == 1 );
    CATCH_REQUIRE( signature->r.front() == 0x01 );
    CATCH_REQUIRE( signature->r.back() == 0x20 );
    CATCH_REQUIRE( signature->s.front() == 0xff );
    CATCH_REQUIRE( signature->s.back() == 0x00 );
    CATCH_REQUIRE( BlockHeaderFieldCodec::ecdsaSignatureToText( *signature ) == ECDSA_SIGNATURE );
}

CATCH_TEST_CASE( "ECDSA signature in another spelling is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    const std::string r( 64, 'a' );
    const std::string s( 64, 'b' );

    CATCH_REQUIRE( BlockHeaderFieldCodec::textToEcdsaSignature( "0:" + r + ":" + s ) );

    // zero-padded r, which sgxwallet never writes
    CATCH_REQUIRE_FALSE(
        BlockHeaderFieldCodec::textToEcdsaSignature( "0:0" + r.substr( 1 ) + ":" + s ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "0:0x" + r + ":" + s ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "0:" + r + "a:" + s ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "256:" + r + ":" + s ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "01:" + r + ":" + s ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "0:" + r ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( "0:" + r + ":" + s + ":" ) );
    // the mock signature of non-SGX runs is the hash in hex
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToEcdsaSignature( r ) );
}

CATCH_TEST_CASE(
    "ECDSA signature with small numbers converts", "[unit][datastructures][block-header-codec]" ) {
    auto signature = BlockHeaderFieldCodec::textToEcdsaSignature( "27:0:1" );

    CATCH_REQUIRE( signature );
    CATCH_REQUIRE( signature->v == 27 );
    CATCH_REQUIRE( signature->r == Uint256Bytes{} );
    CATCH_REQUIRE( signature->s.back() == 1 );
    CATCH_REQUIRE( BlockHeaderFieldCodec::ecdsaSignatureToText( *signature ) == "27:0:1" );
}

CATCH_TEST_CASE(
    "An empty list of DA shares has no text form", "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE( BlockHeaderFieldCodec::daSignatureToText( {} ) == "" );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSignature( "" ) );
}

CATCH_TEST_CASE( "BLS signature converts between libBLS text and bytes",
    "[unit][datastructures][block-header-codec]" ) {
    auto signature = BlockHeaderFieldCodec::textToBlsSignature( BLS_SIGNATURE );

    Uint256Bytes y{};
    y[31] = 0xff;
    Uint256Bytes hintValue{};
    hintValue[30] = 0x01;

    CATCH_REQUIRE( signature );
    CATCH_REQUIRE( signature->x == countingBytes< 32 >( 1 ) );
    CATCH_REQUIRE( signature->y == y );
    CATCH_REQUIRE( signature->hintValue == hintValue );
    CATCH_REQUIRE( signature->hintCounter == 1 );
    CATCH_REQUIRE( BlockHeaderFieldCodec::blsSignatureToText( *signature ) == BLS_SIGNATURE );
}

CATCH_TEST_CASE( "BLS signature with hint counter zero converts",
    "[unit][datastructures][block-header-codec]" ) {
    // libBLS starts the counter at zero, so many real signatures end in ":0"
    auto signature = BlockHeaderFieldCodec::textToBlsSignature( "7:8:9:0" );

    CATCH_REQUIRE( signature );
    CATCH_REQUIRE( signature->hintCounter == 0 );
    CATCH_REQUIRE( BlockHeaderFieldCodec::blsSignatureToText( *signature ) == "7:8:9:0" );
}

CATCH_TEST_CASE( "BLS signature in another spelling is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "1:2:3" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "1:2:3:4:5" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "01:2:3:4" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "1:2::4" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "1:2:3:a" ) );
    // a hint received from a peer may keep leading zeros; such a signature stays text
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToBlsSignature( "1:2:03:4" ) );
    CATCH_REQUIRE_FALSE(
        BlockHeaderFieldCodec::textToBlsSignature( "1:2:3:18446744073709551616" ) );
    CATCH_REQUIRE_FALSE(
        BlockHeaderFieldCodec::textToBlsSignature( UINT256_OVERFLOW_DECIMAL + ":2:3:4" ) );
}

CATCH_TEST_CASE( "Session public key converts between OpenSSL PEM and raw bytes",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE( BlockHeaderFieldCodec::pemToEd25519PublicKey( SESSION_KEY_PEM ) == SESSION_KEY );
    CATCH_REQUIRE( BlockHeaderFieldCodec::ed25519PublicKeyToPem( SESSION_KEY ) == SESSION_KEY_PEM );
}

CATCH_TEST_CASE( "Session public key in another PEM form is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    const std::string body = "MCowBQYDK2VwAyEAyOcESKPc4fVjsa+34maI4BQRdxA9pPDfkqrP5RxApLo=";

    // no newline after the footer
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey(
        "-----BEGIN PUBLIC KEY-----\n" + body + "\n-----END PUBLIC KEY-----" ) );
    // Windows line ends
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey(
        "-----BEGIN PUBLIC KEY-----\r\n" + body + "\r\n-----END PUBLIC KEY-----\r\n" ) );
    // another key type label
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey(
        "-----BEGIN ED25519 PUBLIC KEY-----\n" + body + "\n-----END ED25519 PUBLIC KEY-----\n" ) );
    // DER of the right length that is not an Ed25519 key (first byte changed)
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey(
        "-----BEGIN PUBLIC KEY-----\nNCowBQYDK2VwAyEAyOcESKPc4fVjsa+34maI4BQRdxA9pPDfkqrP5RxApLo="
        "\n-----END PUBLIC KEY-----\n" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::pemToEd25519PublicKey(
        "-----BEGIN PUBLIC KEY-----\n-----END PUBLIC KEY-----\n" ) );
}

CATCH_TEST_CASE( "DA signature share converts between text and bytes",
    "[unit][datastructures][block-header-codec]" ) {
    const std::string text = daSigShareText( "16" );

    auto share = BlockHeaderFieldCodec::textToDaSigShare( text );

    CATCH_REQUIRE( share );
    CATCH_REQUIRE( share->signerIndex == 16 );
    CATCH_REQUIRE( share->sessionSignature == countingBytes< 64 >( 0 ) );
    CATCH_REQUIRE( share->sessionPublicKey == SESSION_KEY );
    CATCH_REQUIRE( share->sessionKeySignature ==
                   *BlockHeaderFieldCodec::textToEcdsaSignature( ECDSA_SIGNATURE ) );
    CATCH_REQUIRE( BlockHeaderFieldCodec::daSigShareToText( *share ) == text );
}

CATCH_TEST_CASE( "DA signature share in another spelling is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare( daSigShareText( "016" ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare( daSigShareText( "" ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare( daSigShareText( "16" ) + ";" ) );
    // session signature of the wrong length
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare(
        "16;Zm9v;" + SESSION_KEY_PEM + ";" + ECDSA_SIGNATURE ) );
    // the mock share of non-SGX runs is the hash in hex
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSigShare( std::string( 64, 'a' ) ) );
}

CATCH_TEST_CASE( "DA signature converts a list of shares in order",
    "[unit][datastructures][block-header-codec]" ) {
    const std::string text =
        daSigShareText( "3" ) + "*" + daSigShareText( "1" ) + "*" + daSigShareText( "11" );

    auto shares = BlockHeaderFieldCodec::textToDaSignature( text );

    CATCH_REQUIRE( shares );
    CATCH_REQUIRE( shares->size() == 3 );
    CATCH_REQUIRE( shares->at( 0 ).signerIndex == 3 );
    CATCH_REQUIRE( shares->at( 1 ).signerIndex == 1 );
    CATCH_REQUIRE( shares->at( 2 ).signerIndex == 11 );
    CATCH_REQUIRE( BlockHeaderFieldCodec::daSignatureToText( *shares ) == text );
}

CATCH_TEST_CASE( "DA signature with any malformed share is not converted",
    "[unit][datastructures][block-header-codec]" ) {
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSignature( "" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSignature( daSigShareText( "1" ) + "*" ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSignature( "*" + daSigShareText( "1" ) ) );
    CATCH_REQUIRE_FALSE( BlockHeaderFieldCodec::textToDaSignature(
        daSigShareText( "1" ) + "*" + daSigShareText( "02" ) ) );
}
