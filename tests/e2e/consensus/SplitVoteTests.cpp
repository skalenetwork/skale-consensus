#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"
#include "tests/harness/transport/SocketIO.h"

#include <chrono>

namespace {
using E2EHelper = E2ETestUtils::E2ETestHelper;
using E2ETestUtils::deadlineIn;
using E2ETestUtils::waitUntil;
using E2ETestUtils::WaitResult;
}  // namespace

// three_out_of_four runs exactly 2t + 1 of 4 nodes; the hook splits the vote deciding block 1
CATCH_TEST_CASE( "Decide a block after a split vote", "[end-to-end][consensus-split-vote]" ) {
    E2EHelper::configureTestEnvironment(
        true, string( CONSENSUS_TEST_SOURCE_ROOT ) + "/test/three_out_of_four" );
    E2ETestUtils::ScopedTestEnvVar splitVote( "SPLIT_VOTE_TEST", "1" );
    auto splitVotesBefore = ConsensusEngineTestAccess::getSplitVoteCount();

    auto engine = E2EHelper::startEngine();
    auto committed = waitUntil( [&] { return engine->getLargestCommittedBlockIDInDb() > 0; },
        deadlineIn( std::chrono::seconds( 60 ) ), std::chrono::milliseconds( 250 ) );

    CATCH_REQUIRE( ConsensusEngineTestAccess::getSplitVoteCount() > splitVotesBefore );
    CATCH_REQUIRE( committed == WaitResult::Satisfied );
}
