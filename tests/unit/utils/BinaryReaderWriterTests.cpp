#include "utils/BinaryReader.h"
#include "utils/BinaryWriter.h"
#include "thirdparty/catch.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

using Bytes = std::vector< uint8_t >;

namespace {

Bytes varintOf( uint64_t _value ) {
    BinaryWriter out;
    out.writeVarint( _value );
    return out.takeBytes();
}

}  // namespace

CATCH_TEST_CASE( "Varint is written in the fewest bytes", "[unit][utils][binary-io]" ) {
    CATCH_REQUIRE( varintOf( 0 ) == Bytes{ 0x00 } );
    CATCH_REQUIRE( varintOf( 1 ) == Bytes{ 0x01 } );
    CATCH_REQUIRE( varintOf( 127 ) == Bytes{ 0x7F } );
    CATCH_REQUIRE( varintOf( 128 ) == Bytes{ 0x80, 0x01 } );
    CATCH_REQUIRE( varintOf( 300 ) == Bytes{ 0xAC, 0x02 } );
    CATCH_REQUIRE( varintOf( 16383 ) == Bytes{ 0xFF, 0x7F } );
    CATCH_REQUIRE( varintOf( 16384 ) == Bytes{ 0x80, 0x80, 0x01 } );
    CATCH_REQUIRE( varintOf( std::numeric_limits< uint64_t >::max() ) ==
                   Bytes{ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01 } );
}

CATCH_TEST_CASE( "Varint reads back to the same number", "[unit][utils][binary-io]" ) {
    for ( uint64_t value : { uint64_t( 0 ), uint64_t( 1 ), uint64_t( 127 ), uint64_t( 128 ),
              uint64_t( 16383 ), uint64_t( 16384 ), uint64_t( 1 ) << 32, uint64_t( 1 ) << 63,
              std::numeric_limits< uint64_t >::max() } ) {
        Bytes bytes = varintOf( value );
        BinaryReader in( bytes );

        CATCH_REQUIRE( in.readVarint() == value );
        CATCH_REQUIRE( in.hasReadEverything() );
    }
}

CATCH_TEST_CASE( "Varint in a longer form than needed is rejected", "[unit][utils][binary-io]" ) {
    for ( const Bytes& bytes : {
              Bytes{ 0x80, 0x00 },        // zero in two bytes
              Bytes{ 0x85, 0x00 },        // five in two bytes
              Bytes{ 0xFF, 0x80, 0x00 },  // 127 in three bytes
          } ) {
        BinaryReader in( bytes );

        CATCH_REQUIRE( in.readVarint() == 0 );
        CATCH_REQUIRE( in.hasFailed() );
    }
}

CATCH_TEST_CASE( "Varint beyond 64 bits is rejected", "[unit][utils][binary-io]" ) {
    for ( const Bytes& bytes : {
              // 65 bits
              Bytes{ 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02 },
              // eleven bytes
              Bytes{ 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01 },
              // never ends
              Bytes( 100, 0xFF ),
          } ) {
        BinaryReader in( bytes );

        CATCH_REQUIRE( in.readVarint() == 0 );
        CATCH_REQUIRE( in.hasFailed() );
    }
}

CATCH_TEST_CASE( "Varint cut off in the middle is rejected", "[unit][utils][binary-io]" ) {
    Bytes bytes{ 0x80 };
    BinaryReader in( bytes );

    CATCH_REQUIRE( in.readVarint() == 0 );
    CATCH_REQUIRE( in.hasFailed() );
}

CATCH_TEST_CASE( "Raw bytes and single bytes are read in order", "[unit][utils][binary-io]" ) {
    BinaryWriter out;
    out.writeByte( 0xAA );
    out.writeBytes( std::array< uint8_t, 3 >{ 1, 2, 3 } );
    out.writeVarint( 300 );
    Bytes bytes = out.takeBytes();

    CATCH_REQUIRE( bytes == Bytes{ 0xAA, 1, 2, 3, 0xAC, 0x02 } );
    CATCH_REQUIRE( out.takeBytes().empty() );

    BinaryReader in( bytes );
    CATCH_REQUIRE( in.remaining() == 6 );
    CATCH_REQUIRE( in.readByte() == 0xAA );
    std::array< uint8_t, 3 > three{};
    in.readBytes( three );
    CATCH_REQUIRE( three == std::array< uint8_t, 3 >{ 1, 2, 3 } );
    CATCH_REQUIRE_FALSE( in.hasReadEverything() );
    CATCH_REQUIRE( in.readVarint() == 300 );
    CATCH_REQUIRE( in.hasReadEverything() );
}

CATCH_TEST_CASE( "Reading past the end fails and keeps failing", "[unit][utils][binary-io]" ) {
    Bytes bytes{ 1, 2, 3 };
    BinaryReader in( bytes );

    std::array< uint8_t, 4 > four{ 9, 9, 9, 9 };
    in.readBytes( four );
    CATCH_REQUIRE( four == std::array< uint8_t, 4 >{} );
    CATCH_REQUIRE( in.hasFailed() );
    // the three bytes that are there are no longer handed out
    CATCH_REQUIRE( in.remaining() == 0 );
    CATCH_REQUIRE( in.readByte() == 0 );
    CATCH_REQUIRE( in.readVarint() == 0 );
    CATCH_REQUIRE_FALSE( in.hasReadEverything() );
}

CATCH_TEST_CASE( "Reader of no bytes", "[unit][utils][binary-io]" ) {
    BinaryReader empty( std::span< const uint8_t >{} );
    CATCH_REQUIRE( empty.hasReadEverything() );
    CATCH_REQUIRE( empty.readByte() == 0 );
    CATCH_REQUIRE( empty.hasFailed() );
}

CATCH_TEST_CASE( "Caller can mark the reader as failed", "[unit][utils][binary-io]" ) {
    Bytes bytes{ 1, 2 };
    BinaryReader in( bytes );

    in.fail();

    CATCH_REQUIRE( in.hasFailed() );
    CATCH_REQUIRE( in.readByte() == 0 );
}

CATCH_TEST_CASE( "Varint with an upper limit", "[unit][utils][binary-io]" ) {
    Bytes bytes = varintOf( 300 );

    BinaryReader atLimit( bytes );
    CATCH_REQUIRE( atLimit.readVarintUpTo( 300 ) == 300 );
    CATCH_REQUIRE( atLimit.hasReadEverything() );

    BinaryReader aboveLimit( bytes );
    CATCH_REQUIRE( aboveLimit.readVarintUpTo( 299 ) == 0 );
    CATCH_REQUIRE( aboveLimit.hasFailed() );
}

CATCH_TEST_CASE(
    "Count is bounded by a maximum and by the bytes left", "[unit][utils][binary-io]" ) {
    // count 3, then nine more bytes
    Bytes bytes{ 3, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

    // three items of three bytes fit exactly
    BinaryReader fits( bytes );
    CATCH_REQUIRE( fits.readCount( 3, 100 ) == 3 );
    CATCH_REQUIRE_FALSE( fits.hasFailed() );

    // three items of four bytes do not
    BinaryReader tooLong( bytes );
    CATCH_REQUIRE( tooLong.readCount( 4, 100 ) == 0 );
    CATCH_REQUIRE( tooLong.hasFailed() );

    BinaryReader aboveMaximum( bytes );
    CATCH_REQUIRE( aboveMaximum.readCount( 1, 2 ) == 0 );
    CATCH_REQUIRE( aboveMaximum.hasFailed() );

    // a count of 2^64 - 1
    Bytes huge = varintOf( std::numeric_limits< uint64_t >::max() );
    BinaryReader hugeCount( huge );
    CATCH_REQUIRE( hugeCount.readCount( 1, std::numeric_limits< size_t >::max() ) == 0 );
    CATCH_REQUIRE( hugeCount.hasFailed() );
}
