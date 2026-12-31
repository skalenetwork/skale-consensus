#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "datastructures/BooleanProposalVector.h"
#include "db/ProposalVectorDB.h"
#include "node/Node.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"

#include <folly/ScopeGuard.h>

#include <chrono>

namespace {
using E2EHelper = E2ETestUtils::E2ETestHelper;

constexpr auto COMMIT_TIMEOUT = std::chrono::seconds( 60 );
constexpr auto POLL_INTERVAL = std::chrono::milliseconds( 50 );

string firstBlockProposalVector( const ConsensusEngine& _engine, node_id _node ) {
    auto db = ConsensusEngineTestAccess::getNode( _engine, _node )->getProposalVectorDB();
    auto vector = db->getVector( block_id( 1 ) );
    CATCH_REQUIRE( vector );
    return vector->toString();
}
}  // namespace

// exactly 2t + 1 of 4 nodes run; a timeout forced before the chain starts makes one vote before
// any DA proof arrives
CATCH_TEST_CASE( "Decide a block after a split vote", "[end-to-end][consensus-split-vote]" ) {
    E2EHelper::configureTestEnvironment(
        true, string( CONSENSUS_TEST_SOURCE_ROOT ) + "/test/three_out_of_four" );

    auto engine = E2EHelper::setupEngine();
    auto shutdown = folly::makeGuard(
        [&] { ConsensusEngineTestAccess::exitAndJoinBlockDownloadThreads( *engine ); } );
    auto nodeIds = ConsensusEngineTestAccess::getNodeIds( *engine );
    CATCH_REQUIRE( nodeIds.size() == 3 );

    ConsensusEngineTestAccess::forceEarlyTimeout( *engine, nodeIds[0] );
    engine->slowStartBootStrapTest();

    // every node has to commit: one that still downloads the block cannot exit cleanly
    CATCH_REQUIRE( E2ETestUtils::becomesTrueWithin( COMMIT_TIMEOUT, POLL_INTERVAL, [&] {
        return ConsensusEngineTestAccess::getLastBlockCommittedByAll( *engine ) > 0;
    } ) );

    auto earlyVector = firstBlockProposalVector( *engine, nodeIds[0] );
    auto regularVector = firstBlockProposalVector( *engine, nodeIds[1] );
    CATCH_REQUIRE( earlyVector != regularVector );
}
