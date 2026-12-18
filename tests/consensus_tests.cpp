//
// Created by kladko on 17.06.20.
//

#include "thirdparty/catch.hpp"
#include "Consensust.h"
#include "protocols/blockconsensus/BlockConsensusAgent.h"
#include "tests/e2e/E2ETestHelper.h"

#include <cstdlib>

// Block size for the load test. Other tests use small blocks.
static constexpr const char* LOAD_TEST_TRANSACTIONS_PER_BLOCK = "1000";

CATCH_TEST_CASE_METHOD( StartFromScratch, "Run basic consensus", "[consensus-basic][end-to-end]" ) {
    // This is a load test, so it uses large blocks unless the caller set a block size.
    const char* callerBlockSize = std::getenv( "TEST_TRANSACTIONS_PER_BLOCK" );
    E2ETestUtils::ScopedTestEnvVar blockSize( "TEST_TRANSACTIONS_PER_BLOCK",
        callerBlockSize ? callerBlockSize : LOAD_TEST_TRANSACTIONS_PER_BLOCK );
    basicRun();
    CATCH_SUCCEED();
}

// meant for test/three_out_of_four, where exactly 2t + 1 nodes are alive
CATCH_TEST_CASE_METHOD(
    StartFromScratch, "Decide blocks after split votes", "[consensus-split-vote][end-to-end]" ) {
    auto splitVotesBefore = BlockConsensusAgent::getSplitVotesForTest();
    setenv( "SPLIT_VOTE_TEST", "1", 1 );
    basicRun();
    unsetenv( "SPLIT_VOTE_TEST" );
    CATCH_REQUIRE( BlockConsensusAgent::getSplitVotesForTest() > splitVotesBefore );
}

CATCH_TEST_CASE_METHOD(
    DontCleanup, "Run basic consensus without cleanup", "[consensus-basic-no-cleanup][end-to-end][legacy]" ) {
    basicRun();
    CATCH_SUCCEED();
}

CATCH_TEST_CASE_METHOD(
    DontCleanup, "Continue running basic consensus where stopped", "[consensus-basic-continue][end-to-end][legacy]" ) {
    basicRun( -1 );
    CATCH_SUCCEED();
}


CATCH_TEST_CASE_METHOD( StartFromScratch, "Run two engines", "[consensus-two-engines][end-to-end][legacy]" ) {
    auto lastId = basicRun();
    basicRun( ( int64_t )( uint64_t ) lastId );
    CATCH_SUCCEED();
}

CATCH_TEST_CASE_METHOD( StartFromScratch, "Change schain index", "[change-schain-index][end-to-end][legacy]" ) {
    uint64_t lastId = ( uint64_t ) basicRun();
    Consensust::useCorruptConfigs();
    CATCH_REQUIRE_THROWS( basicRun( lastId ) );
    CATCH_SUCCEED();
}


CATCH_TEST_CASE_METHOD(
    StartFromScratch, "Use finalization download only", "[consensus-finalization-download][end-to-end][legacy]" ) {
    setenv( "TEST_FINALIZATION_DOWNLOAD_ONLY", "1", 1 );

    engine = new ConsensusEngine( 0, 100000000 );
    engine->parseTestConfigsAndCreateAllNodes( Consensust::getConfigDirPath() );
    engine->slowStartBootStrapTest();
    usleep( 1000 * Consensust::getRunningTimeS() ); /* Flawfinder: ignore */

    CATCH_REQUIRE( engine->nodesCount() > 0 );
    CATCH_REQUIRE( engine->getLargestCommittedBlockID() > 0 );
    engine->testExitGracefullyBlocking();
    delete engine;
    CATCH_SUCCEED();
}


CATCH_TEST_CASE_METHOD( StartFromScratch, "Get consensus to stuck", "[consensus-stuck][end-to-end][legacy]" ) {
    testLog( "Parsing configs" );
    std::thread timer( exit_check );
    try {
        auto startTime = time( NULL );
        engine = new ConsensusEngine( 0, 100000000 );
        engine->parseTestConfigsAndCreateAllNodes( Consensust::getConfigDirPath() );
        engine->slowStartBootStrapTest();
        auto finishTime = time( NULL );
        if ( finishTime - startTime < STUCK_TEST_TIME ) {
            printf( "Consensus did not get stuck" );
            CATCH_REQUIRE( false );
        }
    } catch ( ... ) {
        timer.join();
    }
    engine->testExitGracefullyBlocking();
    delete engine;
    CATCH_SUCCEED();
}

CATCH_TEST_CASE_METHOD(
    StartFromScratch, "Issue different proposals to different nodes", "[corrupt-proposal][end-to-end][legacy]" ) {
    setenv( "CORRUPT_PROPOSAL_TEST", "1", 1 );

    try {
        engine = new ConsensusEngine( 0, 1000000000 );
        engine->parseTestConfigsAndCreateAllNodes( Consensust::getConfigDirPath() );
        engine->slowStartBootStrapTest();
        usleep( 1000 * Consensust::getRunningTimeS() ); /* Flawfinder: ignore */

        CATCH_REQUIRE( engine->nodesCount() > 0 );
        CATCH_REQUIRE( engine->getLargestCommittedBlockID() == 0 );
        engine->testExitGracefullyBlocking();
        delete engine;
    } catch ( SkaleException& e ) {
        SkaleException::logNested( e );
        throw;
    }

    unsetenv( "CORRUPT_PROPOSAL_TEST" );
    CATCH_SUCCEED();
}
