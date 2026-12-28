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

    @file BinaryBlockHeaderSwitchTests.cpp
*/

#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "chains/Schain.h"
#include "datastructures/CommittedBlock.h"
#include "datastructures/CommittedBlockList.h"
#include "datastructures/TransactionList.h"
#include "db/BlockDB.h"
#include "headers/BlockHeaderEncoding.h"
#include "node/ConsensusEngine.h"
#include "node/Node.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"
#include "tests/harness/consensus/ConsensusStartup.h"
#include "utils/Time.h"

#ifdef BITE
#include <flatbuffers/flatbuffers.h>
#include "flatb/committed_bloc_generated.h"
#endif

#include <algorithm>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

namespace BinaryBlockHeaderSwitchTests {

using E2EHelper = E2ETestUtils::E2ETestHelper;
using TestAccess = ConsensusEngineTestAccess;

// time for the chain to commit blocks with a JSON header before the patch starts
static constexpr uint64_t PATCH_DELAY_S = 40;
static constexpr uint64_t BLOCKS_AFTER_PATCH = 3;
static constexpr uint64_t WAIT_TIMEOUT_MS = 120000;
// blocks on each side of the switch that are read the way catchup reads them
static constexpr uint64_t CATCHUP_BLOCKS_PER_SIDE = 3;

bool waitFor( const std::function< bool() >& _condition, uint64_t _timeoutMs ) {
    auto deadline = Time::getCurrentTimeMs() + _timeoutMs;
    while ( Time::getCurrentTimeMs() < deadline ) {
        if ( _condition() )
            return true;
        usleep( 200 * 1000 );
    }
    return _condition();
}

// the header encoding of a committed block as it is stored in the block database
HeaderEncoding headerEncodingOf( const vector< uint8_t >& _serializedBlock ) {
#ifdef BITE
    auto header =
        flatbuffers::GetRoot< skale_fb::CommittedBlock >( _serializedBlock.data() )->block_header();
    CATCH_REQUIRE( header );
    return BlockHeaderEncoding::encodingOf(
        std::string_view( reinterpret_cast< const char* >( header->data() ), header->size() ) );
#else
    // [8-byte header length][header]<transactions>
    CATCH_REQUIRE( _serializedBlock.size() > sizeof( uint64_t ) );
    return BlockHeaderEncoding::encodingOfFirstByte( _serializedBlock.at( sizeof( uint64_t ) ) );
#endif
}

// a committed block as one node stores it: the bytes in its block database, and those bytes decoded
struct StoredBlock {
    ptr< vector< uint8_t > > bytes;
    ptr< CommittedBlock > block;
};

StoredBlock readStoredBlock( const ptr< Node >& _node, uint64_t _blockId ) {
    StoredBlock stored;
    stored.bytes = _node->getBlockDB()->getSerializedBlockFromLevelDB( _blockId );
    CATCH_REQUIRE( stored.bytes );
    auto chain = _node->getSchain();
    bool verifySig = false;
    stored.block = CommittedBlock::deserialize( stored.bytes, chain->getCryptoManager(),
#ifdef BITE
        chain->getBiteManager(),
#endif
        verifySig );
    CATCH_REQUIRE( stored.block );
    return stored;
}

// The blocks as a catchup server sends them, read by another node the way a catchup client
// reads them, with signature checks.
ptr< vector< ptr< CommittedBlock > > > readBlocksLikeCatchup( const ptr< Node >& _server,
    const ptr< Node >& _client, uint64_t _firstBlockId, uint64_t _lastBlockId ) {
    auto sizes = make_shared< list< uint64_t > >();
    auto serializedBlocks =
        _server->getBlockDB()->getSerializedBlocksFromLevelDB( _firstBlockId, _lastBlockId, sizes );
    CATCH_REQUIRE( serializedBlocks );
    CATCH_REQUIRE( sizes->size() == _lastBlockId - _firstBlockId + 1 );

    auto clientChain = _client->getSchain();
    auto blockList = CommittedBlockList::deserialize( clientChain->getCryptoManager(),
#ifdef BITE
        clientChain->getBiteManager(),
#endif
        make_shared< vector< uint64_t > >( sizes->begin(), sizes->end() ), serializedBlocks, 0 );
    CATCH_REQUIRE( blockList );
    return blockList->getBlocks();
}

vector< ptr< Node > > nodesOf( ConsensusEngine& _engine ) {
    vector< ptr< Node > > nodes;
    for ( auto nodeId : _engine.getNodeIDs() ) {
        auto node = TestAccess::getNode( _engine, nodeId );
        CATCH_INFO( "SGX test keys are required (run_sgx_test/sgx_data); node "
                    << nodeId << " uses mock signatures" );
        CATCH_REQUIRE( node->isSgxEnabled() );
        nodes.push_back( node );
    }
    CATCH_REQUIRE( nodes.size() == 4 );
    return nodes;
}

uint64_t lastBlockIdCommittedByAll( const vector< ptr< Node > >& _nodes ) {
    uint64_t committedByAll = uint64_t( -1 );
    for ( auto& node : _nodes ) {
        committedByAll =
            std::min( committedByAll, ( uint64_t ) node->getSchain()->getLastCommittedBlockID() );
    }
    return committedByAll;
}

// Stands in for skaled after a restart: keeps what consensus passes to it for every block.
class BlockRecordingExtFace : public ConsensusExtFace {
    struct PassedBlock {
        uint64_t blockId;
        uint64_t timeStamp;
        uint32_t timeStampMs;
        uint64_t proposerIndex;
        size_t transactionCount;
        u256 stateRoot;
    };

    std::mutex mutex;
    vector< PassedBlock > passedBlocks;

public:
    Transactions pendingTransactions( size_t, u256& _stateRoot ) override {
        _stateRoot = 0;
        return Transactions();
    }

    void createBlock( const Transactions& _transactions,
#ifdef BITE
        DecryptedTransactions,
#endif
        uint64_t _timeStamp, uint32_t _timeStampMs, uint64_t _blockID, u256 /* gas price */,
        u256 _stateRoot, uint64_t _proposerIndex ) override {
        std::lock_guard< std::mutex > lock( mutex );
        passedBlocks.push_back( { _blockID, _timeStamp, _timeStampMs, _proposerIndex,
            _transactions.size(), _stateRoot } );
    }

    // how many times exactly this block was passed; each node passes it once
    size_t timesPassed( CommittedBlock& _block ) {
        std::lock_guard< std::mutex > lock( mutex );
        return std::count_if( passedBlocks.begin(), passedBlocks.end(), [&]( const auto& _passed ) {
            return _passed.blockId == ( uint64_t ) _block.getBlockID() &&
                   _passed.timeStamp == _block.getTimeStampS() &&
                   _passed.timeStampMs == _block.getTimeStampMs() &&
                   _passed.proposerIndex == ( uint64_t ) _block.getProposerIndex() &&
                   _passed.transactionCount == _block.getTransactionList()->size() &&
                   _passed.stateRoot == _block.getStateRoot();
        } );
    }
};

}  // namespace BinaryBlockHeaderSwitchTests

using namespace BinaryBlockHeaderSwitchTests;

// Needs real signatures (run_sgx_test/sgx_data and a running sgxwallet): a header with mock
// signatures has no binary form and is always written as JSON.
CATCH_TEST_CASE( "committed blocks are stored with a binary header from the patch time on",
    "[end-to-end][db][binary-header-switch]" ) {
    // used after the restart; declared first because it must outlive the engine
    BlockRecordingExtFace extFace;
    ConsensusEngine* testEngine = nullptr;
    E2ETestUtils::ScopedEngineShutdown engineShutdown( testEngine );

    E2EHelper::configureTestEnvironment( true, E2ETestUtils::FourNodeTestChain::CONFIG_DIR );

    uint64_t patchTimestampS = Time::getCurrentTimeSec() + PATCH_DELAY_S;
    auto patchTimestamps = E2ETestUtils::ConsensusStartupOptions{}.patchTimestamps;
    patchTimestamps["binaryBlockHeaderPatchTimestamp"] = patchTimestampS;
#ifdef BITE
    // on from the second block, so that headers also carry a reencryption threshold signature
    patchTimestamps["bite2PatchTimestamp"] = 1;
#endif

    E2EHelper::setupEngine( testEngine, 0, patchTimestamps );

    auto nodes = nodesOf( *testEngine );

    testEngine->slowStartBootStrapTest();

    // every node has committed some blocks from after the patch time
    uint64_t lastBlockId = 0;
    CATCH_REQUIRE( waitFor(
        [&]() {
            uint64_t committedByAll = lastBlockIdCommittedByAll( nodes );
            if ( committedByAll <= BLOCKS_AFTER_PATCH )
                return false;
            auto block = readStoredBlock( nodes.front(), committedByAll - BLOCKS_AFTER_PATCH );
            if ( block.block->getTimeStampS() < patchTimestampS )
                return false;
            lastBlockId = committedByAll;
            return true;
        },
        WAIT_TIMEOUT_MS ) );

    // Each node stores a block with the header encoding that the block's own timestamp gives.
    // With real signatures every block has a binary form, so there is no exception.
    std::optional< uint64_t > firstBlockIdAfterPatch;
    uint64_t proposedBlocksBeforePatch = 0;
    uint64_t proposedBlocksAfterPatch = 0;
    for ( uint64_t blockId = 1; blockId <= lastBlockId; blockId++ ) {
        auto reference = readStoredBlock( nodes.front(), blockId );
        bool isAfterPatch = reference.block->getTimeStampS() >= patchTimestampS;
        bool hasProposer = reference.block->getProposerIndex() != 0;
        auto expectedEncoding = isAfterPatch ? HeaderEncoding::BinaryV1 : HeaderEncoding::Json;

        for ( auto& node : nodes ) {
            CATCH_INFO( "block " << blockId << " on node " << node->getNodeID() );
            auto stored = readStoredBlock( node, blockId );
            CATCH_REQUIRE( headerEncodingOf( *stored.bytes ) == expectedEncoding );
            CATCH_REQUIRE( stored.block->getHash().toHex() == reference.block->getHash().toHex() );
        }

        if ( isAfterPatch && !firstBlockIdAfterPatch )
            firstBlockIdAfterPatch = blockId;
        if ( !isAfterPatch && hasProposer )
            proposedBlocksBeforePatch++;
        if ( isAfterPatch && hasProposer ) {
            proposedBlocksAfterPatch++;
#ifdef BITE
            CATCH_INFO( "block " << blockId << " has no reencryption threshold signature" );
            CATCH_REQUIRE( reference.block->getReencryptionThresholdSig().has_value() );
#endif
        }
    }
    {
        CATCH_INFO( "no proposed block was committed before the patch time; raise PATCH_DELAY_S" );
        CATCH_REQUIRE( proposedBlocksBeforePatch > 0 );
    }
    CATCH_REQUIRE( firstBlockIdAfterPatch.has_value() );
    CATCH_REQUIRE( proposedBlocksAfterPatch > 0 );

    // Catchup across the switch: one node serves blocks of both encodings as it stores them,
    // another node checks their signatures and writes them again as the same bytes.
    uint64_t firstCatchupBlockId = *firstBlockIdAfterPatch > CATCHUP_BLOCKS_PER_SIDE ?
                                       *firstBlockIdAfterPatch - CATCHUP_BLOCKS_PER_SIDE :
                                       1;
    uint64_t lastCatchupBlockId =
        std::min( lastBlockId, *firstBlockIdAfterPatch + CATCHUP_BLOCKS_PER_SIDE - 1 );
    auto received = readBlocksLikeCatchup(
        nodes.front(), nodes.back(), firstCatchupBlockId, lastCatchupBlockId );
    CATCH_REQUIRE( received->size() == lastCatchupBlockId - firstCatchupBlockId + 1 );
    uint64_t jsonBlocksReceived = 0;
    uint64_t binaryBlocksReceived = 0;
    for ( size_t i = 0; i < received->size(); i++ ) {
        uint64_t blockId = firstCatchupBlockId + i;
        CATCH_INFO( "catchup block " << blockId );
        auto served = nodes.front()->getBlockDB()->getSerializedBlockFromLevelDB( blockId );
        CATCH_REQUIRE( served );
        auto block = received->at( i );
        CATCH_REQUIRE( ( uint64_t ) block->getBlockID() == blockId );
        // drop the received bytes the block may have kept, so that it is really written again
        block->setCachedSerializedBlock( nullptr );
        CATCH_REQUIRE( *block->serialize() == *served );

        if ( headerEncodingOf( *served ) == HeaderEncoding::BinaryV1 )
            binaryBlocksReceived++;
        else
            jsonBlocksReceived++;
    }
    // the window holds blocks from both sides of the switch
    CATCH_REQUIRE( jsonBlocksReceived > 0 );
    CATCH_REQUIRE( binaryBlocksReceived > 0 );

    // Restart on databases that hold both encodings. skaled is behind (it asks for blocks from the
    // first one), so every node reads all of its blocks again and passes them on.
    // per node, in the order of nodes: its stored blocks 1..lastBlockId
    vector< vector< StoredBlock > > blocksBeforeRestart;
    for ( auto& node : nodes ) {
        auto& blocks = blocksBeforeRestart.emplace_back();
        for ( uint64_t blockId = 1; blockId <= lastBlockId; blockId++ )
            blocks.push_back( readStoredBlock( node, blockId ) );
    }

    // the nodes must not outlive the engine
    nodes.clear();
    E2EHelper::stopEngineGracefully( testEngine );

    E2EHelper::startEngine( testEngine, 0, patchTimestamps, &extFace );
    nodes = nodesOf( *testEngine );

    for ( uint64_t blockId = 1; blockId <= lastBlockId; blockId++ ) {
        CATCH_INFO( "block " << blockId << " after the restart" );
        CATCH_REQUIRE( extFace.timesPassed(
                           *blocksBeforeRestart.front().at( blockId - 1 ).block ) == nodes.size() );
        for ( size_t i = 0; i < nodes.size(); i++ ) {
            CATCH_REQUIRE( *readStoredBlock( nodes.at( i ), blockId ).bytes ==
                           *blocksBeforeRestart.at( i ).at( blockId - 1 ).bytes );
        }
    }

    // The chain goes on, and new blocks still get a binary header. Nodes can restart at different
    // heights, so only a block above the highest one is new and not an old one from catchup.
    uint64_t highestBlockIdAtRestart = 0;
    for ( auto& node : nodes ) {
        highestBlockIdAtRestart = std::max(
            highestBlockIdAtRestart, ( uint64_t ) node->getSchain()->getLastCommittedBlockID() );
    }
    std::optional< uint64_t > newBinaryBlockId;
    CATCH_REQUIRE( waitFor(
        [&]() {
            uint64_t committedByAll = lastBlockIdCommittedByAll( nodes );
            for ( auto blockId = highestBlockIdAtRestart + 1; blockId <= committedByAll;
                  blockId++ ) {
                if ( readStoredBlock( nodes.front(), blockId ).block->getProposerIndex() != 0 ) {
                    newBinaryBlockId = blockId;
                    return true;
                }
            }
            return false;
        },
        WAIT_TIMEOUT_MS ) );
    for ( auto& node : nodes ) {
        CATCH_INFO( "new block " << *newBinaryBlockId << " on node " << node->getNodeID() );
        CATCH_REQUIRE( headerEncodingOf( *readStoredBlock( node, *newBinaryBlockId ).bytes ) ==
                       HeaderEncoding::BinaryV1 );
    }

    nodes.clear();
    E2EHelper::stopEngineGracefully( testEngine );
}
