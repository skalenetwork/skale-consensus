#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "datastructures/BooleanProposalVector.h"
#include "db/ProposalVectorDB.h"
#include "node/Node.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"
#include "tests/harness/transport/SocketIO.h"

#include <chrono>

namespace {
using E2EHelper = E2ETestUtils::E2ETestHelper;
using E2ETestUtils::deadlineIn;
using E2ETestUtils::waitUntil;
using E2ETestUtils::WaitResult;

string firstBlockProposalVector( const ConsensusEngine& _engine, node_id _node ) {
    auto db = ConsensusEngineTestAccess::getNode( _engine, _node )->getProposalVectorDB();
    auto vector = db->getVector( block_id( 1 ) );
    CATCH_REQUIRE( vector );
    return vector->toString();
}
}  // namespace

// exactly 2t + 1 of 4 nodes run; a forced early timeout makes one vote before any DA proof arrives
CATCH_TEST_CASE( "Decide a block after a split vote", "[end-to-end][consensus-split-vote]" ) {
    E2EHelper::configureTestEnvironment(
        true, string( CONSENSUS_TEST_SOURCE_ROOT ) + "/test/three_out_of_four" );
    E2ETestUtils::ScopedTestEnvVar monitoringInterval( "monitoringIntervalMs", "5" );

    ConsensusEngine* engine = nullptr;
    E2ETestUtils::ScopedEngineShutdown shutdown( engine );
    E2EHelper::startEngine( engine, 0 );

    auto& ids = engine->getNodeIDs();
    vector< node_id > nodeIds( ids.begin(), ids.end() );
    CATCH_REQUIRE( nodeIds.size() == 3 );

    auto committed = waitUntil(
        [&] {
            ConsensusEngineTestAccess::forceEarlyTimeout( *engine, nodeIds[0] );
            return engine->getLargestCommittedBlockIDInDb() > 0;
        },
        deadlineIn( std::chrono::seconds( 60 ) ), std::chrono::milliseconds( 5 ) );

    CATCH_REQUIRE( firstBlockProposalVector( *engine, nodeIds[0] ) !=
                   firstBlockProposalVector( *engine, nodeIds[1] ) );
    CATCH_REQUIRE( committed == WaitResult::Satisfied );
}
