/*
    Copyright (C) 2026 SKALE Labs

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

    @author SKALE Labs
    @date 2026
*/

#ifdef BITE

#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "datastructures/BooleanProposalVector.h"
#include "datastructures/CommittedBlock.h"
#include "db/ProposalVectorDB.h"
#include "node/Node.h"
#include "tests/TestHooks.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"
#include "tests/harness/transport/SocketIO.h"

#include <chrono>
#include <cstdint>
#include <map>

namespace LateBootstrapTests {

using namespace std::chrono_literals;
using E2EHelper = E2ETestUtils::E2ETestHelper;
using TestAccess = ConsensusEngineTestAccess;
using Chain = E2ETestUtils::FourNodeTestChain;
using E2ETestUtils::WaitResult;
using E2ETestUtils::deadlineIn;
using E2ETestUtils::waitUntil;

// A normal exit waits up to 30 seconds for the next block. That is as long as the proposal timeout,
// so the nodes could still commit a default block while exiting. Without skaled this exits at once.
void exitAllNodesImmediately( ConsensusEngine& _engine ) {
    for ( auto nodeId : _engine.getNodeIDs() )
        TestAccess::getNode( _engine, nodeId )
            ->initiateApplicationExitOnFatalConsensusError( "Test exit" );
    _engine.testExitGracefullyBlocking();
}

// A restarted node takes part in consensus before its bootstrap completes. Three of four
// signatures are needed for a block, so with two nodes bootstrapped the next block can only be
// committed if a node that is still starting signs it correctly.
CATCH_TEST_CASE( "Nodes sign the next block correctly before their bootstrap completes",
    "[bite][bite2][restart-bootstrap][end-to-end]" ) {
    E2ETestUtils::ScopedTestEnvVar transactionsPerBlockEnv( "TEST_TRANSACTIONS_PER_BLOCK", "8" );
    E2EHelper::configureTestEnvironment( true, Chain::CONFIG_DIR );

    constexpr auto POLL_INTERVAL = 20ms;

    // BITE2 is on from block 2, since it depends on the timestamp of the previous block
    const std::map< string, uint64_t > patchTimestamps = { { "bite2PatchTimestamp", 1 } };
    const uint64_t LAST_BLOCK_BEFORE_RESTART = 2;
    const block_id NEXT_BLOCK( LAST_BLOCK_BEFORE_RESTART + 1 );
    const auto ALL_NODES = { Chain::NODE_1, Chain::NODE_2, Chain::NODE_3, Chain::NODE_4 };
    const auto EARLY_NODES = { Chain::NODE_1, Chain::NODE_2 };
    const auto LATE_NODES = { Chain::NODE_3, Chain::NODE_4 };

    ConsensusEngine* engine = nullptr;
    E2ETestUtils::ScopedEngineShutdown engineShutdown( engine );

    // No proposal is accepted after the last block before the restart, so the next block can only
    // be a default block, which needs the proposal timeout.
    TestHooks::BlockProposalAdmissionHook::Scope holdProposalsScope(
        [&]( node_id, node_id, block_id blockId, schain_index, bool& retryLater ) {
            if ( ( uint64_t ) blockId > LAST_BLOCK_BEFORE_RESTART )
                retryLater = true;
        } );

    E2EHelper::startEngine( engine, 0, patchTimestamps );
    CATCH_REQUIRE( waitUntil(
                       [&] {
                           return TestAccess::haveAllCommitted(
                               *engine, ALL_NODES, block_id( LAST_BLOCK_BEFORE_RESTART ) );
                       },
                       deadlineIn( 60s ), POLL_INTERVAL ) == WaitResult::Satisfied );
    const auto timestampBeforeRestart =
        TestAccess::getCurrentLastCommittedBlockTimeStampForNode( *engine, Chain::NODE_1 )
            .getLinuxTimeMs();
    exitAllNodesImmediately( *engine );

    // the restart below needs all nodes at the same block, with no consensus started for the next
    for ( auto nodeId : ALL_NODES ) {
        CATCH_CAPTURE( nodeId );
        auto node = TestAccess::getNode( *engine, nodeId );
        CATCH_REQUIRE( node->getSchain()->readLastCommittedBlockIDFromDb() ==
                       block_id( LAST_BLOCK_BEFORE_RESTART ) );
        CATCH_REQUIRE( node->getProposalVectorDB()->getVector( NEXT_BLOCK ) == nullptr );
    }
    E2EHelper::stopEngineGracefully( engine );

    E2EHelper::setupEngine( engine, 0, patchTimestamps );
    engine->startAll();

    // Until every node is bootstrapped only non-throwing checks are used: some threads wait for
    // bootstrap without checking for exit, so the engine could not be stopped.
    for ( auto nodeId : ALL_NODES ) {
        CATCH_CAPTURE( nodeId );
        CATCH_CHECK( TestAccess::getCurrentLastCommittedBlockIDForNode( *engine, nodeId ) ==
                     block_id( LAST_BLOCK_BEFORE_RESTART ) );
        CATCH_CHECK( TestAccess::getCurrentLastCommittedBlockTimeStampForNode( *engine, nodeId )
                         .getLinuxTimeMs() == timestampBeforeRestart );
    }

    auto bootstrapNode = [&]( node_id nodeId ) {
        // bootstrap reads the timestamp of the block from the database
        TestAccess::getNode( *engine, nodeId )
            ->getSchain()
            ->bootstrap( block_id( LAST_BLOCK_BEFORE_RESTART ), 0, 0 );
    };

    for ( auto nodeId : EARLY_NODES )
        bootstrapNode( nodeId );

    // the proposal timeout starts consensus on a node whether it is bootstrapped or not
    for ( auto nodeId : ALL_NODES )
        TestAccess::forceEarlyTimeout( *engine, nodeId );

    const auto committedBeforeLateBootstrap = waitUntil(
        [&] { return TestAccess::haveAllCommitted( *engine, EARLY_NODES, NEXT_BLOCK ); },
        deadlineIn( 60s ), POLL_INTERVAL );

    for ( auto nodeId : LATE_NODES )
        bootstrapNode( nodeId );

    CATCH_REQUIRE( committedBeforeLateBootstrap == WaitResult::Satisfied );
    CATCH_REQUIRE(
        waitUntil( [&] { return TestAccess::haveAllCommitted( *engine, ALL_NODES, NEXT_BLOCK ); },
            deadlineIn( 60s ), POLL_INTERVAL ) == WaitResult::Satisfied );

    for ( auto nodeId : ALL_NODES ) {
        auto block = TestAccess::getCommittedBlockForBlockIdForNode(
            *engine, ( uint64_t ) NEXT_BLOCK, nodeId );
        CATCH_REQUIRE( block->getReencryptionThresholdSig().has_value() );
    }

    exitAllNodesImmediately( *engine );
    E2EHelper::stopEngineGracefully( engine );
}

}  // namespace LateBootstrapTests

#endif  // BITE
