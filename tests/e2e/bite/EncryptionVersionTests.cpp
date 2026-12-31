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

    @file EncryptionVersionTests.cpp
    @author Sidnei Teixeira
    @date 2026
*/

#ifdef BITE

#include "thirdparty/catch.hpp"
#include "SkaleCommon.h"
#include "bite/BiteCiphertext.h"
#include "bite/BiteEngine.h"
#include "datastructures/CommittedBlock.h"
#include "datastructures/Transaction.h"
#include "datastructures/TransactionList.h"
#include "node/ConsensusEngine.h"
#include "tests/TestHooks.h"
#include "tests/e2e/ConsensusEngineTestAccess.h"
#include "tests/e2e/E2ETestHelper.h"
#include "utils/Time.h"

#include <chrono>
#include <cstdint>
#include <memory>

namespace EncryptionVersionTests {

using namespace std::chrono_literals;
using E2EHelper = E2ETestUtils::E2ETestHelper;
using Chain = E2ETestUtils::FourNodeTestChain;
using TestHooks::GeneratedEncryption;

static constexpr auto RUN_TIMEOUT = 150s;
static constexpr auto POLL_INTERVAL = 100ms;

// Seconds from chain start until the patch turns on.
static constexpr uint64_t ACTIVATION_DELAY_S = 30;
// Blocks every node commits at or after activation before the checks start.
static constexpr uint64_t BLOCKS_AFTER_ACTIVATION = 6;

// Number of ciphertexts of each version.
struct VersionCount {
    uint64_t v0 = 0;
    uint64_t v1 = 0;

    void add( const BiteCiphertext& _ciphertext ) {
        ( _ciphertext.getVersion() == libBLS::TEVersion::V0 ? v0 : v1 )++;
    }
};

struct BlockVersions {
    VersionCount regular;
    VersionCount ctx;
};

// Counts the ciphertexts of _block, and requires every transaction that has one to be decrypted.
// CTXs are decrypted only with BITE2, which the first blocks do not have: there they only must not
// have version 1 before activation.
static void countAndRequireDecrypted(
    const ptr< CommittedBlock >& _block, bool _active, BlockVersions& _versions ) {
    const auto decrypted = _block->getDecryptedTransactions();
    const auto txs = _block->getTransactionList()->getItems();
    // The checks below must see version 1 also where the chain would reject it.
    const bool acceptV1 = true;
    // Only blocks with BITE2 have a reencryption signature.
    const bool hasBite2 = _block->getReencryptionThresholdSig().has_value();

    for ( uint64_t i = 0; i < txs->size(); i++ ) {
        CATCH_INFO( "transaction " << i );
        const auto& tx = txs->at( i );

        if ( auto args = BiteEngine::tryGetEncryptedCTXArgs( tx, _block->getEpochID(), acceptV1 ) ) {
            VersionCount count;
            for ( const auto& arg : *args )
                count.add( *arg );
            if ( !_active )
                CATCH_REQUIRE( count.v1 == 0 );
            if ( !hasBite2 )
                continue;
            CATCH_REQUIRE( decrypted.ctxTxsMap->count( i ) == 1 );
            CATCH_REQUIRE( decrypted.ctxTxsMap->at( i ).has_value() );
            CATCH_REQUIRE( decrypted.ctxTxsMap->at( i )->args.size() == args->size() );
            _versions.ctx.v0 += count.v0;
            _versions.ctx.v1 += count.v1;
        } else if ( auto ciphertext = BiteEngine::tryGetEncryptedRegularTxFields(
                        tx, _block->getEpochID(), acceptV1 ) ) {
            _versions.regular.add( *ciphertext );
            CATCH_REQUIRE( decrypted.regularTxsMap->count( i ) == 1 );
            CATCH_REQUIRE( decrypted.regularTxsMap->at( i ).has_value() );
        }
    }
}

}  // namespace EncryptionVersionTests

using namespace EncryptionVersionTests;


CATCH_TEST_CASE( "Blocks have encryption version 1 only after activation and version 0 always",
    "[bite][sgx][encryption-version][end-to-end]" ) {
    E2EHelper::configureTestEnvironment( true, Chain::CONFIG_DIR );

    // Every node generates both versions during the whole run. Before activation the proposer has
    // to leave version 1 out of its proposal.
    TestHooks::GeneratedEncryptionHook::Scope encryptionScope(
        []( node_id, GeneratedEncryption& encryption ) { encryption = GeneratedEncryption::Mixed; } );

    // Now plus ACTIVATION_DELAY_S, rounded up to a whole second.
    const uint64_t activationS =
        ( Time::getCurrentTimeMs() + ACTIVATION_DELAY_S * 1000 + 999 ) / 1000;
    auto engine = E2EHelper::startEngine(
        {
            .patchTimestamps = {
                { "bite2PatchTimestamp", 1 },
                { "protocolHardeningV1PatchTimestamp", activationS }
            },
            .requireSgx = true
        }
    );

    // Timestamps never decrease, so if this block is at or after activation, so are the later ones.
    uint64_t lastBlock = 0;
    CATCH_REQUIRE( E2ETestUtils::becomesTrueWithin( RUN_TIMEOUT, POLL_INTERVAL, [&] {
        lastBlock = ConsensusEngineTestAccess::getLastBlockCommittedByAll( *engine );
        if ( lastBlock < BLOCKS_AFTER_ACTIVATION )
            return false;
        return ConsensusEngineTestAccess::getCommittedBlockForBlockIdForNode(
                   *engine, lastBlock - BLOCKS_AFTER_ACTIVATION + 1, Chain::NODE_1 )
                   ->getTimeStampS() >= activationS;
    } ) );

    for ( auto nodeId : Chain::ALL_NODES ) {
        BlockVersions before;
        BlockVersions after;
        for ( uint64_t blockId = 1; blockId <= lastBlock; blockId++ ) {
            CATCH_INFO( "node " << nodeId << " block " << blockId );
            auto block = ConsensusEngineTestAccess::getCommittedBlockForBlockIdForNode(
                *engine, blockId, nodeId );
            const bool active = block->getTimeStampS() >= activationS;
            countAndRequireDecrypted( block, active, active ? after : before );
        }

        CATCH_INFO( "node " << nodeId << ", activation " << activationS );
        // If there is no version 0, no block came before activation: raise ACTIVATION_DELAY_S.
        CATCH_REQUIRE( before.regular.v0 > 0 );
        CATCH_REQUIRE( before.ctx.v0 > 0 );
        CATCH_REQUIRE( before.regular.v1 == 0 );

        CATCH_REQUIRE( after.regular.v0 > 0 );
        CATCH_REQUIRE( after.regular.v1 > 0 );
        CATCH_REQUIRE( after.ctx.v0 > 0 );
        CATCH_REQUIRE( after.ctx.v1 > 0 );
    }

    CATCH_SUCCEED();
}

#endif  // BITE
