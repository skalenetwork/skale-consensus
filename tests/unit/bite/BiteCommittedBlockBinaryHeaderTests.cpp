// Reading BITE committed blocks with a binary header.
// Tests of writing are in tests/unit/datastructures/CommittedBlockHeaderWriterTests.cpp.

#include "thirdparty/catch.hpp"

#ifdef BITE

#include <flatbuffers/flatbuffers.h>

#include "bite/BiteCommittedBlockSerializer.h"
#include "bite/serde/BiteAESKeySerializer.h"
#include "crypto/DecryptedAESKeyList.h"
#include "datastructures/BlockProposal.h"
#include "datastructures/CommittedBlock.h"
#include "datastructures/TransactionList.h"
#include "exceptions/ParsingException.h"
#include "flatb/committed_bloc_generated.h"
#include "flatb/common_structures_generated.h"
#include "headers/BlockHeaderEncoding.h"
#include "headers/BlockProposalHeader.h"
#include "headers/CommittedBlockHeader.h"

#include "BiteTestUtils.h"
#include "tests/unit/datastructures/CommittedBlockTestUtils.h"

using namespace std;
using namespace BiteTestUtils;
using namespace committed_block_test_utils;

namespace {

string_view asView( const vector< uint8_t >& _bytes ) {
    return string_view( reinterpret_cast< const char* >( _bytes.data() ), _bytes.size() );
}

vector< uint8_t > binaryHeaderOf( CommittedBlock& _block ) {
    CommittedBlockHeader header( _block );
    auto bytes = BlockHeaderEncoding::encodeBinary( header );
    CATCH_REQUIRE( bytes.has_value() );
    return *bytes;
}

// The serialized committed block, with the given bytes as its header. Mirrors
// BiteCommittedBlockSerializer::serializeTransactionsAndCompleteSerialization.
ptr< vector< uint8_t > > serializeCommittedBlockWithHeaderBytes(
    const vector< uint8_t >& _headerBytes, const TransactionList& _transactions ) {
    flatbuffers::FlatBufferBuilder builder;

    std::vector< flatbuffers::Offset< skale_fb::Transaction > > transactionOffsets;
    for ( const auto& tx : *_transactions.getItems() ) {
        auto txData = builder.CreateVector( tx->getData()->data(), tx->getData()->size() );
        transactionOffsets.emplace_back( skale_fb::CreateTransaction( builder, txData ) );
    }

    auto headerOffset = builder.CreateVector( _headerBytes );
    auto transactionsOffset = builder.CreateVector( transactionOffsets );
    auto aesKeys = BiteAESKeySerializer::serialize( DecryptedAESKeyList() );
    auto aesKeysOffset = builder.CreateVectorOfStructs( aesKeys );
    auto emptyVec = builder.CreateVector( std::vector< uint8_t >{} );

    builder.Finish( skale_fb::CreateCommittedBlock(
        builder, headerOffset, transactionsOffset, emptyVec, emptyVec, aesKeysOffset ) );

    return make_shared< vector< uint8_t > >(
        builder.GetBufferPointer(), builder.GetBufferPointer() + builder.GetSize() );
}

}  // namespace

CATCH_TEST_CASE( "Header of a real block survives the binary round trip",
    "[unit][bite][block-header-encoding]" ) {
    auto transactions = twoTransactions();

    for ( const std::optional< string >& reencryptionThresholdSig :
        { std::optional< string >(), std::optional< string >( "7:8:9:0" ) } ) {
        auto values = realShapedValues();
        values.reencryptionThresholdSig = reencryptionThresholdSig;
        auto block = makeCommittedBlock( values, transactions );
        CommittedBlockHeader header( *block );
        string json = header.serializeToString();

        auto binary = binaryHeaderOf( *block );
        auto parsed = CommittedBlock::parseBlockHeader( asView( binary ) );

        CATCH_REQUIRE( parsed->serializeToString() == json );
        CATCH_REQUIRE( parsed->getReencryptionThresholdSig() == reencryptionThresholdSig );
        CATCH_REQUIRE( CommittedBlock::parseBlockHeader( json )->serializeToString() == json );
    }
}

CATCH_TEST_CASE(
    "Proposal header parser accepts JSON only", "[unit][bite][block-header-encoding]" ) {
    auto block = makeCommittedBlock( realShapedValues(), twoTransactions() );
    BlockProposalHeader header( *block );
    auto binary = binaryHeaderOf( *block );

    CATCH_REQUIRE_NOTHROW( BlockProposal::parseBlockHeader( header.serializeToString() ) );
    CATCH_REQUIRE_THROWS( BlockProposal::parseBlockHeader( asView( binary ) ) );
}

CATCH_TEST_CASE( "Committed block with a binary header deserializes to the same block",
    "[unit][bite][serializer][committed][block-header-encoding]" ) {
    ConsensusEngine engine( 0, 100000000 );
    std::shared_ptr< Schain > chain;
    std::shared_ptr< Node > node;
    auto cryptoManager = createTestCryptoManager( chain, node, engine );
    auto biteManager = createTestBiteManager( chain );

    auto transactions = twoTransactions();
    auto block = makeCommittedBlock( realShapedValues(), transactions );
    auto jsonSerialized = block->serialize();
    auto binarySerialized =
        serializeCommittedBlockWithHeaderBytes( binaryHeaderOf( *block ), *transactions );

    // the helper builds the same bytes as the real serializer
    string jsonHeader = CommittedBlockHeader( *block ).serializeToString();
    CATCH_REQUIRE( *serializeCommittedBlockWithHeaderBytes(
                       vector< uint8_t >( jsonHeader.begin(), jsonHeader.end() ), *transactions ) ==
                   *jsonSerialized );
    CATCH_REQUIRE( binarySerialized->size() < jsonSerialized->size() );
    CATCH_REQUIRE_NOTHROW( CommittedBlock::serializedSanityCheck( binarySerialized ) );

    bool verifySig = false;
    ptr< CommittedBlock > deserialized;
    CATCH_REQUIRE_NOTHROW( deserialized = BiteCommittedBlockSerializer::deserialize(
                               binarySerialized, cryptoManager, biteManager, verifySig ) );

    CATCH_REQUIRE( deserialized->getHash().toHex() == block->getHash().toHex() );
    CATCH_REQUIRE( deserialized->getThresholdSig() == block->getThresholdSig() );
    CATCH_REQUIRE( deserialized->getDaSig() == block->getDaSig() );
    CATCH_REQUIRE( deserialized->getSignature() == block->getSignature() );
    CATCH_REQUIRE( deserialized->getStateRoot() == block->getStateRoot() );
    CATCH_REQUIRE( deserialized->getTransactionList()->size() == 2 );
    // this chain has no patch time: the block is stored and served with a JSON header,
    // not with the binary bytes it was received in
    CATCH_REQUIRE( *deserialized->serialize() == *jsonSerialized );
}

CATCH_TEST_CASE( "Committed block with a damaged binary header is rejected",
    "[unit][bite][serializer][committed][block-header-encoding][error]" ) {
    ConsensusEngine engine( 0, 100000000 );
    std::shared_ptr< Schain > chain;
    std::shared_ptr< Node > node;
    auto cryptoManager = createTestCryptoManager( chain, node, engine );
    auto biteManager = createTestBiteManager( chain );

    auto transactions = twoTransactions();
    auto block = makeCommittedBlock( realShapedValues(), transactions );
    auto binaryHeader = binaryHeaderOf( *block );

    auto truncated = binaryHeader;
    truncated.pop_back();
    auto unknownVersion = binaryHeader;
    unknownVersion.front() = 0x02;

    for ( const auto& headerBytes : { truncated, unknownVersion } ) {
        auto serialized = serializeCommittedBlockWithHeaderBytes( headerBytes, *transactions );
        CATCH_REQUIRE_THROWS_AS( BiteCommittedBlockSerializer::deserialize(
                                     serialized, cryptoManager, biteManager, false ),
            ParsingException );
    }
}

#endif
