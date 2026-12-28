#include "utils/TextCodec.h"
#include "thirdparty/catch.hpp"

#include <span>
#include <string>

using Bytes = TextCodec::Bytes;

namespace {

std::string hexOf( const Bytes& _bytes ) {
    return TextCodec::bytesToHex( _bytes );
}

std::string base64Of( const std::string& _text ) {
    return TextCodec::bytesToBase64(
        std::span( reinterpret_cast< const uint8_t* >( _text.data() ), _text.size() ) );
}

std::string decimalOf( const Bytes& _bytes ) {
    return TextCodec::bytesToDecimal( _bytes );
}

const std::string UINT256_MAX_DECIMAL =
    "115792089237316195423570985008687907853269984665640564039457584007913129639935";
const std::string UINT256_OVERFLOW_DECIMAL =
    "115792089237316195423570985008687907853269984665640564039457584007913129639936";

}  // namespace

CATCH_TEST_CASE( "TextCodec converts hex in both directions", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE( hexOf( {} ) == "" );
    CATCH_REQUIRE( hexOf( { 0x00, 0x0f, 0xa5, 0xff } ) == "000fa5ff" );

    CATCH_REQUIRE( TextCodec::hexToBytes( "" ) == Bytes{} );
    CATCH_REQUIRE( TextCodec::hexToBytes( "000fa5ff" ) == Bytes{ 0x00, 0x0f, 0xa5, 0xff } );
}

CATCH_TEST_CASE( "TextCodec rejects hex with another spelling", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE_FALSE( TextCodec::hexToBytes( "abc" ) );
    CATCH_REQUIRE_FALSE( TextCodec::hexToBytes( "AB" ) );
    CATCH_REQUIRE_FALSE( TextCodec::hexToBytes( "0x12" ) );
    CATCH_REQUIRE_FALSE( TextCodec::hexToBytes( "zz" ) );
    CATCH_REQUIRE_FALSE( TextCodec::hexToBytes( " 12" ) );
}

CATCH_TEST_CASE(
    "TextCodec writes shortest hex without leading zeros", "[unit][utils][text-codec]" ) {
    const Bytes zero{ 0x00, 0x00 };
    const Bytes small{ 0x00, 0x0a, 0xbc };
    const Bytes full{ 0xab, 0xcd };

    CATCH_REQUIRE( TextCodec::bytesToShortestHex( zero ) == "0" );
    CATCH_REQUIRE( TextCodec::bytesToShortestHex( small ) == "abc" );
    CATCH_REQUIRE( TextCodec::bytesToShortestHex( full ) == "abcd" );
}

CATCH_TEST_CASE( "TextCodec reads shortest hex into a fixed size", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE( TextCodec::shortestHexToBytes( "abc", 3 ) == Bytes{ 0x00, 0x0a, 0xbc } );
    CATCH_REQUIRE( TextCodec::shortestHexToBytes( "0", 3 ) == Bytes{ 0x00, 0x00, 0x00 } );
    CATCH_REQUIRE( TextCodec::shortestHexToBytes( "ffffff", 3 ) == Bytes{ 0xff, 0xff, 0xff } );
}

CATCH_TEST_CASE(
    "TextCodec rejects hex that is not the shortest form", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE_FALSE( TextCodec::shortestHexToBytes( "", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::shortestHexToBytes( "0abc", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::shortestHexToBytes( "00", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::shortestHexToBytes( "ABC", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::shortestHexToBytes( "12345", 2 ) );
}

CATCH_TEST_CASE( "TextCodec converts base64 in both directions", "[unit][utils][text-codec]" ) {
    // test vectors of RFC 4648
    CATCH_REQUIRE( base64Of( "" ) == "" );
    CATCH_REQUIRE( base64Of( "f" ) == "Zg==" );
    CATCH_REQUIRE( base64Of( "fo" ) == "Zm8=" );
    CATCH_REQUIRE( base64Of( "foo" ) == "Zm9v" );
    CATCH_REQUIRE( base64Of( "foobar" ) == "Zm9vYmFy" );

    CATCH_REQUIRE( TextCodec::base64ToBytes( "" ) == Bytes{} );
    CATCH_REQUIRE( TextCodec::base64ToBytes( "Zg==" ) == Bytes{ 'f' } );
    CATCH_REQUIRE( TextCodec::base64ToBytes( "Zm8=" ) == Bytes{ 'f', 'o' } );
    CATCH_REQUIRE( TextCodec::base64ToBytes( "Zm9v" ) == Bytes{ 'f', 'o', 'o' } );
    CATCH_REQUIRE( TextCodec::base64ToBytes( "+/8=" ) == Bytes{ 0xfb, 0xff } );
}

CATCH_TEST_CASE( "TextCodec rejects base64 with another spelling", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zg" ) );        // padding missing
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zh==" ) );      // unused bits set
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zm9=" ) );      // unused bits set
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zg==Zm9v" ) );  // padding in the middle
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Z===" ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "====" ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zm9\n" ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zm9v\n\n\n\n" ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "    Zm9v" ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "    " ) );
    CATCH_REQUIRE_FALSE( TextCodec::base64ToBytes( "Zm-_" ) );  // URL alphabet
}

CATCH_TEST_CASE( "TextCodec converts decimals in both directions", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE( decimalOf( {} ) == "0" );
    CATCH_REQUIRE( decimalOf( { 0x00, 0x00 } ) == "0" );
    CATCH_REQUIRE( decimalOf( { 0x00, 0xff } ) == "255" );
    CATCH_REQUIRE( decimalOf( { 0xff } ) == "255" );
    CATCH_REQUIRE( decimalOf( { 0x01, 0x00 } ) == "256" );
    CATCH_REQUIRE( decimalOf( Bytes( 32, 0xff ) ) == UINT256_MAX_DECIMAL );

    CATCH_REQUIRE( TextCodec::decimalToBytes( "0", 32 ) == Bytes{} );
    CATCH_REQUIRE( TextCodec::decimalToBytes( "255", 32 ) == Bytes{ 0xff } );
    CATCH_REQUIRE( TextCodec::decimalToBytes( "256", 32 ) == Bytes{ 0x01, 0x00 } );
    CATCH_REQUIRE( TextCodec::decimalToBytes( UINT256_MAX_DECIMAL, 32 ) == Bytes( 32, 0xff ) );
}

CATCH_TEST_CASE(
    "TextCodec rejects decimals that are malformed or too large", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "01", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "00", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "-1", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "+1", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "1a", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "0x10", 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( " 1", 32 ) );

    CATCH_REQUIRE( TextCodec::decimalToBytes( "65535", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( "65536", 2 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( UINT256_OVERFLOW_DECIMAL, 32 ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToBytes( std::string( 10000, '9' ), 32 ) );
}

CATCH_TEST_CASE( "TextCodec reads unsigned 64-bit decimals", "[unit][utils][text-codec]" ) {
    CATCH_REQUIRE( TextCodec::decimalToUint64( "0" ) == 0 );
    CATCH_REQUIRE( TextCodec::decimalToUint64( "16" ) == 16 );
    CATCH_REQUIRE( TextCodec::decimalToUint64( "18446744073709551615" ) == UINT64_MAX );

    CATCH_REQUIRE_FALSE( TextCodec::decimalToUint64( "18446744073709551616" ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToUint64( "99999999999999999999999" ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToUint64( "" ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToUint64( "007" ) );
    CATCH_REQUIRE_FALSE( TextCodec::decimalToUint64( "-7" ) );
}

CATCH_TEST_CASE( "TextCodec split keeps empty parts", "[unit][utils][text-codec]" ) {
    using Parts = std::vector< std::string_view >;

    CATCH_REQUIRE( TextCodec::split( "a:b:c", ':' ) == Parts{ "a", "b", "c" } );
    CATCH_REQUIRE( TextCodec::split( "abc", ':' ) == Parts{ "abc" } );
    CATCH_REQUIRE( TextCodec::split( "", ':' ) == Parts{ "" } );
    CATCH_REQUIRE( TextCodec::split( ":a::b:", ':' ) == Parts{ "", "a", "", "b", "" } );
}
