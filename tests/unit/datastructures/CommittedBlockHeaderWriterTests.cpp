// Which header encoding a committed block is written with, and what happens to
// a block that was received in the other one.

#include "SkaleCommon.h"
#include "Log.h"

#include "chains/Schain.h"
#include "crypto/CryptoManager.h"
#include "datastructures/CommittedBlock.h"
#include "datastructures/TransactionList.h"
#include "exceptions/ParsingException.h"
#include "headers/BlockHeaderEncoding.h"
#include "headers/CommittedBlockHeader.h"
#include "node/ConsensusEngine.h"
#include "node/Node.h"
#include "tests/TestUtils.h"
#include "thirdparty/catch.hpp"

#include "BlockHeaderTestVectors.h"
#include "CommittedBlockTestUtils.h"

#ifdef BITE
#include "bite/BiteManager.h"
#include "tests/unit/bite/BiteTestUtils.h"
#endif

#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace block_header_test_vectors;
using namespace committed_block_test_utils;

namespace {

// A test chain whose binary header patch starts at the given time (0 = never,
// nullopt = the config has no such key).
// One per test case: two consensus engines do not live side by side in a test.
struct TestChain {
    ConsensusEngine engine{ 0, 100000000 };
    std::shared_ptr< Schain > chain;
    std::shared_ptr< Node > node;
    std::shared_ptr< CryptoManager > cryptoManager;

    explicit TestChain( std::optional< uint64_t > _binaryBlockHeaderPatchTimestamp ) {
        std::map< string, uint64_t > patchTimestamps;
        if ( _binaryBlockHeaderPatchTimestamp )
            patchTimestamps["binaryBlockHeaderPatchTimestamp"] = *_binaryBlockHeaderPatchTimestamp;
        engine.setTestPatchTimestamps( patchTimestamps );
        TestUtils::createTestNodeAndSchain( node, chain, engine );
        cryptoManager = std::make_shared< CryptoManager >( *chain );
    }

    ptr< CommittedBlock > deserialize( const ptr< vector< uint8_t > >& _serialized ) {
        bool verifySig = false;
        return CommittedBlock::deserialize( _serialized, cryptoManager,
#ifdef BITE
            std::make_shared< BiteManager >( *chain ),
#endif
            verifySig );
    }
};

HeaderEncoding headerEncodingOf( const vector< uint8_t >& _serializedBlock ) {
    return BlockHeaderEncoding::encodingOf( headerBytesOf( _serializedBlock ) );
}

struct BlockInBothEncodings {
    ptr< vector< uint8_t > > json;
    ptr< vector< uint8_t > > binary;

    BlockInBothEncodings() {
        auto transactions = twoTransactions();
        json = makeCommittedBlock( realShapedValues(), transactions )->serialize();
        auto binaryBlock = makeCommittedBlock( realShapedValues(), transactions );
        binaryBlock->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );
        binary = binaryBlock->serialize();
    }
};

}  // namespace

CATCH_TEST_CASE( "Binary header patch starts at its timestamp",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain atBlockTime( BLOCK_TIME_STAMP );

    CATCH_REQUIRE( atBlockTime.chain->headerEncodingFor( 0 ) == HeaderEncoding::Json );
    CATCH_REQUIRE(
        atBlockTime.chain->headerEncodingFor( BLOCK_TIME_STAMP - 1 ) == HeaderEncoding::Json );
    CATCH_REQUIRE(
        atBlockTime.chain->headerEncodingFor( BLOCK_TIME_STAMP ) == HeaderEncoding::BinaryV1 );
    CATCH_REQUIRE(
        atBlockTime.chain->headerEncodingFor( BLOCK_TIME_STAMP + 1 ) == HeaderEncoding::BinaryV1 );
}

CATCH_TEST_CASE( "Binary header patch is off when its timestamp is zero",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain never( 0 );

    CATCH_REQUIRE( never.chain->headerEncodingFor( 0 ) == HeaderEncoding::Json );
    CATCH_REQUIRE( never.chain->headerEncodingFor( BLOCK_TIME_STAMP ) == HeaderEncoding::Json );
}

CATCH_TEST_CASE( "Binary header patch is off when it is not configured",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain notConfigured( std::nullopt );

    CATCH_REQUIRE( notConfigured.chain->headerEncodingFor( 0 ) == HeaderEncoding::Json );
    CATCH_REQUIRE(
        notConfigured.chain->headerEncodingFor( BLOCK_TIME_STAMP ) == HeaderEncoding::Json );
}

CATCH_TEST_CASE( "Committed block is written with a JSON header unless binary is enabled",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    auto transactions = twoTransactions();

    auto jsonBlock = makeCommittedBlock( realShapedValues(), transactions );
    auto jsonSerialized = jsonBlock->serialize();

    auto binaryBlock = makeCommittedBlock( realShapedValues(), transactions );
    binaryBlock->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );
    auto binarySerialized = binaryBlock->serialize();

    CATCH_REQUIRE( headerEncodingOf( *jsonSerialized ) == HeaderEncoding::Json );
    CATCH_REQUIRE( headerEncodingOf( *binarySerialized ) == HeaderEncoding::BinaryV1 );
    CATCH_REQUIRE( binarySerialized->size() < jsonSerialized->size() );
    CATCH_REQUIRE_NOTHROW( CommittedBlock::serializedSanityCheck( binarySerialized ) );

    // the header is the binary form of this block's header
    CommittedBlockHeader header( *binaryBlock );
    auto expectedHeader = BlockHeaderEncoding::encodeBinary( header );
    CATCH_REQUIRE( expectedHeader.has_value() );
    CATCH_REQUIRE( headerBytesOf( *binarySerialized ) ==
                   std::string( expectedHeader->begin(), expectedHeader->end() ) );

#ifndef BITE
    // [8-byte header length][header]<transactions>: only the header part differs
    auto transactionsOf = []( const vector< uint8_t >& _block ) {
        return vector< uint8_t >(
            _block.begin() + sizeof( uint64_t ) + headerBytesOf( _block ).size(), _block.end() );
    };
    CATCH_REQUIRE( transactionsOf( *binarySerialized ) == transactionsOf( *jsonSerialized ) );
    CATCH_REQUIRE( transactionsOf( *binarySerialized ) == *transactions->serialize( true ) );
#endif
}

CATCH_TEST_CASE( "Block written with a binary header reads back as the same block",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain chain( BLOCK_TIME_STAMP );
    auto transactions = twoTransactions();
    auto withReencryptionSig = realShapedValues();
    withReencryptionSig.reencryptionThresholdSig = "7:8:9:0";

    for ( const BlockValues& values : { realShapedValues(), withReencryptionSig } ) {
        auto block = makeCommittedBlock( values, transactions );
        block->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );
        auto serialized = block->serialize();

        auto deserialized = chain.deserialize( serialized );

        CATCH_REQUIRE( deserialized->getHash().toHex() == block->getHash().toHex() );
        CATCH_REQUIRE( deserialized->getThresholdSig() == block->getThresholdSig() );
#ifdef BITE
        CATCH_REQUIRE(
            deserialized->getReencryptionThresholdSig() == values.reencryptionThresholdSig );
#endif
        CATCH_REQUIRE( deserialized->getDaSig() == block->getDaSig() );
        CATCH_REQUIRE( deserialized->getSignature() == block->getSignature() );
        CATCH_REQUIRE( deserialized->getStateRoot() == block->getStateRoot() );
        CATCH_REQUIRE( deserialized->getTransactionList()->size() == 2 );
        // stored and served as it was received
        CATCH_REQUIRE( *deserialized->serialize() == *serialized );
        // BITE builds may keep the received bytes: drop them, so that it is really written again
        deserialized->setCachedSerializedBlock( nullptr );
        CATCH_REQUIRE( *deserialized->serialize() == *serialized );
    }
}

CATCH_TEST_CASE( "Block without a binary header form is written with a JSON header",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain chain( BLOCK_TIME_STAMP );
    // a mock threshold signature, as in runs without SGX
    auto values = realShapedValues();
    values.thresholdSig = BLOCK_HASH_HEX;
    auto block = makeCommittedBlock( values, twoTransactions() );
    block->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );

    auto serialized = block->serialize();

    CATCH_REQUIRE( headerEncodingOf( *serialized ) == HeaderEncoding::Json );

    // it is read back, and written again as the same bytes
    auto deserialized = chain.deserialize( serialized );
    CATCH_REQUIRE( deserialized->getThresholdSig() == BLOCK_HASH_HEX );
    CATCH_REQUIRE( *deserialized->serialize() == *serialized );
}

CATCH_TEST_CASE( "Block without a proposer is written with a binary header",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    TestChain chain( BLOCK_TIME_STAMP );
    // a default block: proposer index 0, no ECDSA signature, no DA signature
    BlockValues values;
    values.proposerIndex = 0;
    values.proposerNodeID = 0;
    values.signature = "EMPTY";
    values.thresholdSig = BLS_SIGNATURE;
    auto block = makeCommittedBlock( values, transactionListOf( {} ) );
    block->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );

    auto serialized = block->serialize();

    CATCH_REQUIRE( headerEncodingOf( *serialized ) == HeaderEncoding::BinaryV1 );

    auto deserialized = chain.deserialize( serialized );
    CATCH_REQUIRE( deserialized->getSignature() == "EMPTY" );
    CATCH_REQUIRE( deserialized->getHash().toHex() == block->getHash().toHex() );
    // drop the received bytes the block may have kept, so that it is really written again
    deserialized->setCachedSerializedBlock( nullptr );
    CATCH_REQUIRE( *deserialized->serialize() == *serialized );
}

CATCH_TEST_CASE( "Received block from before the patch is stored with a JSON header",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    BlockInBothEncodings block;
    TestChain patchAfterBlock( BLOCK_TIME_STAMP + 1 );

    CATCH_REQUIRE( *patchAfterBlock.deserialize( block.json )->serialize() == *block.json );
    CATCH_REQUIRE( *patchAfterBlock.deserialize( block.binary )->serialize() == *block.json );
}

CATCH_TEST_CASE( "Received block from after the patch is stored with a binary header",
    "[unit][datastructures][block-header-encoding][writer]" ) {
    BlockInBothEncodings block;
    TestChain patchAtBlock( BLOCK_TIME_STAMP );

    CATCH_REQUIRE( *patchAtBlock.deserialize( block.json )->serialize() == *block.binary );
    CATCH_REQUIRE( *patchAtBlock.deserialize( block.binary )->serialize() == *block.binary );
}

#ifdef BITE
CATCH_TEST_CASE( "Received block that is written again keeps its AES keys",
    "[unit][bite][block-header-encoding][writer]" ) {
    auto keyFilledWith = []( uint8_t _byte ) {
        std::array< uint8_t, BITE_AES_KEY_LEN > key;
        key.fill( _byte );
        return DecryptedAESKey( key );
    };
    BiteTestUtils::ensureLibBLSInitialized();
    uint64_t epoch = 10;  // of the blocks makeCommittedBlock makes
    auto publicKey = libBLS::TEPublicKey::random();
    std::vector< uint8_t > recipient( ADDRESS_SIZE, 0x33 );
    auto transactions = make_shared< TransactionList >(
        make_shared< vector< ptr< Transaction > > >( vector< ptr< Transaction > >{
            BiteTestUtils::buildBite2Transaction( { { 0x01 }, { 0x02 } }, {}, epoch, publicKey ),
            BiteTestUtils::buildBite1Transaction( { 0x03 }, recipient, epoch, publicKey ) } ) );

    // One key per ciphertext. They do not decrypt anything: the block then has corrupt
    // transactions, which does not matter for how it is stored.
    auto values = realShapedValues();
    values.reencryptionThresholdSig = "7:8:9:0";  // allows the first kind of transaction
    values.aesKeys->addKeys( 0, { keyFilledWith( 0x31 ), keyFilledWith( 0x32 ) } );
    values.aesKeys->addKeys( 1, { keyFilledWith( 0x33 ) } );
    auto json = makeCommittedBlock( values, transactions )->serialize();
    auto binaryBlock = makeCommittedBlock( values, transactions );
    binaryBlock->setExpectedHeaderEncoding( HeaderEncoding::BinaryV1 );
    auto binary = binaryBlock->serialize();
    CATCH_REQUIRE(
        flatbuffers::GetRoot< skale_fb::CommittedBlock >( json->data() )->aes_keys()->size() == 3 );

    TestChain patchAtBlock( BLOCK_TIME_STAMP );

    CATCH_REQUIRE( *patchAtBlock.deserialize( json )->serialize() == *binary );
}
#endif

#ifndef BITE
// makes the protected function that reads received proposals callable
struct ProposalReader : BlockProposal {
    using BlockProposal::deserialize;
};

CATCH_TEST_CASE( "Received proposal with a binary header is rejected",
    "[unit][datastructures][block-header-encoding][error]" ) {
    TestChain chain( BLOCK_TIME_STAMP );
    // proposals and committed blocks have the same layout around the header
    BlockInBothEncodings block;
    bool verifySig = false;

    CATCH_REQUIRE_NOTHROW(
        ProposalReader::deserialize( block.json, chain.cryptoManager, verifySig ) );
    CATCH_REQUIRE_THROWS(
        ProposalReader::deserialize( block.binary, chain.cryptoManager, verifySig ) );
}

// The BITE counterpart is in BiteCommittedBlockBinaryHeaderTests.cpp.
CATCH_TEST_CASE( "Committed block with a damaged binary header is rejected",
    "[unit][datastructures][block-header-encoding][error]" ) {
    TestChain chain( BLOCK_TIME_STAMP );
    BlockInBothEncodings block;
    CATCH_REQUIRE_NOTHROW( chain.deserialize( block.binary ) );

    // the first byte of the header is its version, the last one belongs to the DA signature
    size_t headerStart = sizeof( uint64_t );
    size_t headerLen = headerBytesOf( *block.binary ).size();

    auto unknownVersion = make_shared< vector< uint8_t > >( *block.binary );
    unknownVersion->at( headerStart ) = 0x02;
    CATCH_REQUIRE_THROWS( chain.deserialize( unknownVersion ) );

    auto truncated = make_shared< vector< uint8_t > >( *block.binary );
    truncated->erase( truncated->begin() + headerStart + headerLen - 1 );
    uint64_t truncatedLen = headerLen - 1;
    std::memcpy( truncated->data(), &truncatedLen, sizeof( truncatedLen ) );
    CATCH_REQUIRE_THROWS_AS( chain.deserialize( truncated ), ParsingException );
}
#endif
