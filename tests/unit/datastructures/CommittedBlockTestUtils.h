// Helpers for tests that build committed blocks and look at their serialized
// bytes. They work in BITE and non-BITE builds, whose block framing differs.

#pragma once

#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "SkaleCommon.h"
#include "Log.h"

#include "datastructures/CommittedBlock.h"
#include "datastructures/Transaction.h"
#include "datastructures/TransactionList.h"
#include "tests/unit/datastructures/BlockHeaderTestVectors.h"
#include "thirdparty/catch.hpp"

#ifdef BITE
#include <flatbuffers/flatbuffers.h>

#include "crypto/DecryptedAESKeyList.h"
#include "flatb/committed_bloc_generated.h"
#include "tests/unit/bite/BiteTestUtils.h"
#endif

namespace committed_block_test_utils {

constexpr uint64_t BLOCK_TIME_STAMP = 1797609600;

// The values of a committed block that the tests vary.
struct BlockValues {
    uint64_t proposerIndex = 1;
    uint64_t proposerNodeID = 1;
    uint64_t timeStamp = BLOCK_TIME_STAMP;
    std::string signature;
    std::string thresholdSig;
    // used in BITE builds only
    std::optional< std::string > reencryptionThresholdSig;
    std::string daSig;
#ifdef BITE
    ptr< DecryptedAESKeyList > aesKeys = make_shared< DecryptedAESKeyList >();
#endif
};

inline ptr< TransactionList > transactionListOf(
    const std::vector< std::vector< uint8_t > >& _transactions ) {
    auto transactions = make_shared< vector< ptr< Transaction > > >();
    for ( const auto& bytes : _transactions ) {
        bool includesPartialHash = false;
        transactions->push_back( make_shared< Transaction >(
            make_shared< vector< uint8_t > >( bytes ), includesPartialHash ) );
    }
    return make_shared< TransactionList >( transactions );
}

inline ptr< TransactionList > twoTransactions() {
#ifdef BITE
    // reading a block back parses its transactions, so they must be real ones
    std::vector< std::vector< uint8_t > > transactions;
    for ( uint8_t marker : { 0x11, 0x22 } ) {
        auto plainTx = EthTransactionEncoder::generateSampleTx();
        plainTx->to = std::vector< uint8_t >( ADDRESS_SIZE, marker );  // non-BITE address
        plainTx->data = { marker, marker };
        transactions.push_back( *EthTransactionEncoder::signAndEncodeTx( plainTx ) );
    }
    return transactionListOf( transactions );
#else
    return transactionListOf( { { 0x11, 0x12, 0x13 }, { 0x22 } } );
#endif
}

// values whose signatures have the text shapes a real chain writes
inline BlockValues realShapedValues() {
    BlockValues values;
    values.signature = block_header_test_vectors::ECDSA_SIGNATURE;
    values.thresholdSig = block_header_test_vectors::BLS_SIGNATURE;
    values.daSig = block_header_test_vectors::daSignatureText( 11 );
    return values;
}

inline ptr< CommittedBlock > makeCommittedBlock(
    const BlockValues& _values, const ptr< TransactionList >& _transactions ) {
    schain_id schainID = 1;
    block_id blockID = 100;
    u256 stateRoot = 0xabcdef;
    uint32_t timeStampMs = 123;

    return CommittedBlock::make( schainID, node_id( _values.proposerNodeID ), blockID,
#ifdef BITE
        epoch_id( 10 ),
#endif
        schain_index( _values.proposerIndex ), _transactions, stateRoot, _values.timeStamp,
        timeStampMs, _values.signature, _values.thresholdSig,
#ifdef BITE
        _values.reencryptionThresholdSig,
#endif
        _values.daSig
#ifdef BITE
        ,
        _values.aesKeys, DecryptedTransactions()
#endif
    );
}

// the header bytes inside a serialized committed block
inline std::string headerBytesOf( const vector< uint8_t >& _serializedBlock ) {
#ifdef BITE
    auto header =
        flatbuffers::GetRoot< skale_fb::CommittedBlock >( _serializedBlock.data() )->block_header();
    CATCH_REQUIRE( header );
    return std::string( header->begin(), header->end() );
#else
    // [8-byte header length][header]<transactions>
    uint64_t headerLen = 0;
    CATCH_REQUIRE( _serializedBlock.size() > sizeof( headerLen ) );
    std::memcpy( &headerLen, _serializedBlock.data(), sizeof( headerLen ) );
    CATCH_REQUIRE( headerLen < _serializedBlock.size() - sizeof( headerLen ) );
    auto header = _serializedBlock.begin() + sizeof( headerLen );
    return std::string( header, header + headerLen );
#endif
}

}  // namespace committed_block_test_utils
