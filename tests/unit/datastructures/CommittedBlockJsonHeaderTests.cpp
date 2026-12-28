// The exact JSON header bytes of a committed block. Every chain writes them
// until its binary header patch starts, and old blocks keep them forever, so
// they must not change. The expected texts were written by the code from before
// the binary header was added. This file uses only functions that code has too.

#include "SkaleCommon.h"
#include "Log.h"

#include "datastructures/CommittedBlock.h"
#include "thirdparty/catch.hpp"

#include "CommittedBlockTestUtils.h"

#include <string>
#include <vector>

using namespace committed_block_test_utils;

namespace {

// Spelled out here, not shared with other tests: a change to a shared test
// value must not silently change what this file pins.
const std::string SIGNATURE = "1:1020304050607080:ffeeddccbbaa9988";
const std::string THRESHOLD_SIGNATURE = "1234567890:255:256:1";
const std::string DA_SIGNATURE =
    "1;AAECAw==;-----BEGIN PUBLIC KEY-----\nMCow/+=\n-----END PUBLIC KEY-----\n;0:ab:cd*"
    "3;BAUGBw==;-----BEGIN PUBLIC KEY-----\nMCox/+=\n-----END PUBLIC KEY-----\n;1:ef:12";

// _expectedTransactions are the transaction bytes of a non-BITE block; BITE builds put
// transactions in a FlatBuffer, whose framing is not checked here.
void requireJsonHeader( const BlockValues& _values,
    const std::vector< std::vector< uint8_t > >& _transactions, const std::string& _expected,
    [[maybe_unused]] const std::vector< uint8_t >& _expectedTransactions ) {
    auto serialized =
        makeCommittedBlock( _values, transactionListOf( _transactions ) )->serialize();

    CATCH_REQUIRE( headerBytesOf( *serialized ) == _expected );

#ifndef BITE
    // the whole block: [8-byte header length][header]<transactions>
    uint64_t headerLen = _expected.size();
    auto headerLenBytes = reinterpret_cast< const uint8_t* >( &headerLen );
    std::vector< uint8_t > expectedBlock( headerLenBytes, headerLenBytes + sizeof( headerLen ) );
    expectedBlock.insert( expectedBlock.end(), _expected.begin(), _expected.end() );
    expectedBlock.insert(
        expectedBlock.end(), _expectedTransactions.begin(), _expectedTransactions.end() );
    CATCH_REQUIRE( *serialized == expectedBlock );
#endif
}

}  // namespace

CATCH_TEST_CASE( "JSON header of a committed block keeps its exact bytes",
    "[unit][datastructures][block-header-encoding][json-header-bytes]" ) {
    BlockValues values;
    values.proposerIndex = 3;
    values.proposerNodeID = 127;
    values.signature = SIGNATURE;
    values.thresholdSig = THRESHOLD_SIGNATURE;
    values.reencryptionThresholdSig = "7:8:9:0";
    values.daSig = DA_SIGNATURE;

    requireJsonHeader( values, { { 0x11, 0x12, 0x13 }, { 0x22 } },
#ifdef BITE
        R"({"blockID":100,"daSig":"1;AAECAw==;-----BEGIN PUBLIC KEY-----\nMCow/+=\n-----END PUBLIC KEY-----\n;0:ab:cd*3;BAUGBw==;-----BEGIN PUBLIC KEY-----\nMCox/+=\n-----END PUBLIC KEY-----\n;1:ef:12","epochID":10,"hash":"d8af5f6a99a62780c57f70a2705d2d4ec2eca18c1f3843a5d86a7a0da2b2997d","proposerIndex":3,"proposerNodeID":127,"reencryptionThrSig":"7:8:9:0","schainID":1,"sig":"1:1020304050607080:ffeeddccbbaa9988","sizes":[11,9],"sr":"11259375","thrSig":"1234567890:255:256:1","timeStamp":1797609600,"timeStampMs":123,"type":"Blck"})"
#else
        R"({"blockID":100,"daSig":"1;AAECAw==;-----BEGIN PUBLIC KEY-----\nMCow/+=\n-----END PUBLIC KEY-----\n;0:ab:cd*3;BAUGBw==;-----BEGIN PUBLIC KEY-----\nMCox/+=\n-----END PUBLIC KEY-----\n;1:ef:12","hash":"53c602ac0ebd0bfb492b641bcd2bf5c3144fb83ee75fa3b0555d2130c1f098a0","proposerIndex":3,"proposerNodeID":127,"schainID":1,"sig":"1:1020304050607080:ffeeddccbbaa9988","sizes":[11,9],"sr":"11259375","thrSig":"1234567890:255:256:1","timeStamp":1797609600,"timeStampMs":123,"type":"Blck"})"
#endif
        ,
        // each transaction is followed by the first 8 bytes of its hash
        { '<', 0x11, 0x12, 0x13, 0xf6, 0xd1, 0x87, 0x2a, 0xd7, 0x68, 0xc2, 0x08, 0x22, 0x52, 0x06,
            0x66, 0x42, 0x7b, 0xfb, 0xf3, 0x7a, '>' } );
}

CATCH_TEST_CASE( "JSON header of a default block keeps its exact bytes",
    "[unit][datastructures][block-header-encoding][json-header-bytes]" ) {
    // no proposer, no transactions, no ECDSA signature and no DA signature
    BlockValues values;
    values.proposerIndex = 0;
    values.proposerNodeID = 0;
    values.signature = "EMPTY";
    values.thresholdSig = THRESHOLD_SIGNATURE;

    requireJsonHeader( values, {},
#ifdef BITE
        R"({"blockID":100,"epochID":10,"hash":"c3434ffc9301be1a765f1429cc09f97fb2628ae3d5b575687e5d57499eb369ec","proposerIndex":0,"proposerNodeID":0,"schainID":1,"sig":"EMPTY","sizes":[],"sr":"0","thrSig":"1234567890:255:256:1","timeStamp":1797609600,"timeStampMs":123,"type":"Blck"})"
#else
        R"({"blockID":100,"hash":"8a563618f52fddb8b54984d828d82801b0f2949cf24c9bda5ca0cd0324fe1827","proposerIndex":0,"proposerNodeID":0,"schainID":1,"sig":"EMPTY","sizes":[],"sr":"0","thrSig":"1234567890:255:256:1","timeStamp":1797609600,"timeStampMs":123,"type":"Blck"})"
#endif
        ,
        { '<', '>' } );
}
