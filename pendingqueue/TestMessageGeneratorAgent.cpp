/*
    Copyright (C) 2018-2019 SKALE Labs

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

    @file TestMessageGeneratorAgent.cpp
    @author Stan Kladko
    @date 2018
*/

#include <array>
#include <random>
#include "thirdparty/json.hpp"
#include "Log.h"
#include "PendingTransactionsAgent.h"
#include "SkaleCommon.h"
#include "chains/Schain.h"
#include "chains/SchainTest.h"
#include "datastructures/Transaction.h"
#ifndef FAIR
#include "oracle/OracleClient.h"
#include "oracle/OracleRequestSpec.h"
#endif
#ifdef BITE
#include "node/Node.h"
#include "rlp/EthTransactionEncoder.h"
#include "tests/TestHooks.h"
#endif
#include "utils/Time.h"
#include "pendingqueue/TestMessageGeneratorAgent.h"


TestMessageGeneratorAgent::TestMessageGeneratorAgent( Schain& _sChain_ )
    : Agent( _sChain_, false ) {
    CHECK_STATE( _sChain_.getNodeCount() > 0 );

    // Initialize a random number generator
    std::mt19937 rng(std::random_device{}());

    // Define the distribution to generate numbers in the byte range (0 to 255)
    std::uniform_int_distribution<std::mt19937::result_type> dist(0, 255);

    // Fill the array with random bytes
    for(auto& byte : randomBytes) {
        byte = static_cast<uint8_t>(dist(rng));
    }

}


ConsensusExtFace::Transactions TestMessageGeneratorAgent::pendingTransactions(
    size_t _limit ) {
    // test oracle for the first block

    ConsensusExtFace::Transactions result;

    auto test = sChain->getBlockProposerTest();

    CHECK_STATE( !test.empty() );

    if ( test == SchainTest::NONE )
        return result;

    for ( uint64_t i = 0; i < _limit; i++ ) {
        vector< uint8_t > transaction( TEST_MESSAGE_SIZE );
        std::copy_n(randomBytes.begin() + position, TEST_MESSAGE_SIZE, transaction.begin());
        result.pushBackRegular( transaction );
        counter++;
        position = (position + randomBytes.at(position)) % (RANDOM_TEST_ARRAY_LEN - TEST_MESSAGE_SIZE - 1);
    }

    static atomic< uint64_t > iterations = 0;
    // send oracle test once from schain index 1


#ifndef FAIR
    if ( getSchain()->getNode()->isTestNet() && getSchain()->getSchainIndex() == 1 ) {
        if ( iterations.fetch_add( 1 ) == 2 ) {
            CONS_LOG( info, "Sending Oracle test eth_call " );
            sendTestRequestEthCall();
            CONS_LOG( info, "Sent Oracle eth_call request" );
        }
    }

#endif
    return result;
};


#ifndef FAIR
void TestMessageGeneratorAgent::sendTestRequestGet() {
    string uri = "https://worldtimeapi.org/api/timezone/Europe/Kiev";
    vector< string > jsps{ "/unixtime", "/day_of_year", "/xxx" };
    vector< uint64_t > trims{ 1, 1, 1 };
    string post = "";
    string encoding = "json";

    auto cid = ( uint64_t ) getSchain()->getSchainID();
    auto time = Time::getCurrentTimeMs();
    auto os = OracleRequestSpec::makeWebSpec( cid, uri, jsps, trims, post, encoding, time );

    getSchain()->getOracleClient()->sendTestRequestAndWaitForResult( os );
}


void TestMessageGeneratorAgent::sendTestRequestPost() {
    try {
        string _receipt;
        string uri = "https://reqres.in/api/users";
        vector< string > jsps = { "/id" };
        string post = "haha";
        string encoding = "json";
        auto cid = ( uint64_t ) getSchain()->getSchainID();
        auto time = Time::getCurrentTimeMs();
        auto os = OracleRequestSpec::makeWebSpec( cid, uri, jsps, {}, post, encoding, time );

        getSchain()->getOracleClient()->sendTestRequestAndWaitForResult( os );

    } catch ( ... ) {
        throw_with_nested( InvalidStateException( __FUNCTION__, __CLASS_NAME__ ) );
    }
}


void TestMessageGeneratorAgent::sendTestRequestEthCall() {
    try {
        string _receipt;
        string uri = "http://127.0.0.1:8545/";
        string from = "0x9876543210987654321098765432109876543210";
        string to = "0x5FbDB2315678afecb367f032d93F642f64180aa3";
        string data = "0x893d20e8";
        string gas = "0x100000";
        string block = "latest";
        string encoding = "json";

        auto _cid = ( uint64_t ) getSchain()->getSchainID();

        auto time = Time::getCurrentTimeMs();

        auto os = OracleRequestSpec::makeEthCallSpec(
            _cid, uri, from, to, data, gas, block, encoding, time );

        getSchain()->getOracleClient()->sendTestRequestAndWaitForResult( os );

    } catch ( exception& e ) {
        throw_with_nested( InvalidStateException( __FUNCTION__, __CLASS_NAME__ ) );
    }
}

#endif

#ifdef BITE

ConsensusExtFace::Transactions TestMessageGeneratorAgent::pendingTransactionsBITE(
    size_t _limit ) {
    // pre-built pool sizes — large enough to avoid repetition within a single block
    static constexpr size_t numTotalRegularTxs = 1000;
    static constexpr size_t numTotalCTXTxs     = 200;

    static size_t txIdxInPrecomputedBatchRegular = 0;
    static size_t txIdxInPrecomputedBatchCTX     = 0;

    struct TxPools {
        // pool of regular txs: BITE-encrypted and unencrypted, interleaved by proportion
        ConsensusExtFace::Transactions onlyRegularTxs;
        // pool of CTX txs: non-empty and empty CTXs, scattered throughout the pool
        ConsensusExtFace::Transactions onlyCTXs;
        std::once_flag initFlag;
    };

    // one pair of pools per GeneratedEncryption value, each built when first used
    static std::array<TxPools, 3> poolsByEncryption;

    auto encryption = TestHooks::GeneratedEncryption::V0;
    TestHooks::GeneratedEncryptionHook::fire( sChain->getNode()->getNodeID(), encryption );
    auto& pools = poolsByEncryption.at( static_cast<size_t>( encryption ) );

    // encryption version of the _index-th encrypted transaction in a pool
    auto versionOf = [encryption]( size_t _index ) {
        const bool isV1 = encryption == TestHooks::GeneratedEncryption::V1 ||
                          ( encryption == TestHooks::GeneratedEncryption::Mixed && _index % 2 == 1 );
        return isV1 ? libBLS::EncryptionVersion::V1 : libBLS::EncryptionVersion::V0;
    };

    // Target proportions per block
    static double CTXsProportion       = 0.2;
    static double BITEProportion        = 0.5;
    static double UnencryptedProportion = 1 - CTXsProportion - BITEProportion;

    // Build both pools once (includes encrypting transactions).
    std::call_once(pools.initFlag, [this, &pools, &versionOf] () {
        ConsensusExtFace::Transactions tmpOnlyRegularTxs;
        ConsensusExtFace::Transactions tmponlyCTXs;

        // Build the regular pool with BITE and unencrypted txs interleaved according to
        // their relative proportions (BITEProportion : UnencryptedProportion).
        // Bresenham-style tracking ensures they are evenly scattered rather than bunched.
        size_t biteBuilt = 0, unencBuilt = 0;
        for ( uint64_t i = 0; i < numTotalRegularTxs; i++ ) {
            auto tx = EthTransactionEncoder::generateSampleTx();
            bool isBITE = ( biteBuilt * UnencryptedProportion <= unencBuilt * BITEProportion );
            if ( isBITE ) {
                EthTransactionEncoder::encryptRegularTransaction(
                    tx, sChain->getBiteManager(), versionOf( biteBuilt ) );
                biteBuilt++;
            } else {
                unencBuilt++;
            }
            auto signedTx = EthTransactionEncoder::signAndEncodeTx( tx );
            tmpOnlyRegularTxs.emplaceBackRegular( std::move(*signedTx) );
        }
        pools.onlyRegularTxs = std::move(tmpOnlyRegularTxs);

        // Build the CTX pool with ~10% empty CTXs scattered evenly throughout.
        for ( uint64_t i = 0; i < numTotalCTXTxs; i++ ) {
            auto tx = EthTransactionEncoder::generateSampleTx();
            if ( i % 10 == 0 ) {
                // empty CTX: no encrypted arguments
                EthTransactionEncoder::encryptEmptyCTXTransaction( tx, sChain->getBiteManager() );
            } else {
                EthTransactionEncoder::encryptCTXTransaction(
                    tx, sChain->getBiteManager(), versionOf( i ) );
            }
            auto signedTx = EthTransactionEncoder::signAndEncodeTx( tx );
            tmponlyCTXs.emplaceBackCTX( std::move(*signedTx) );
        }
        pools.onlyCTXs = std::move(tmponlyCTXs);
    });

    ConsensusExtFace::Transactions selectedTxs;

    auto test = sChain->getBlockProposerTest();
    CHECK_STATE( !test.empty() );
    if ( test == SchainTest::NONE )
        return selectedTxs;

    // CTXs must occupy the front of the Transactions vector (data structure invariant).
    // Both pools are pre-built with their types scattered, so pulling sequentially from
    // each pool naturally distributes empty CTXs within the CTX section and
    // BITE/unencrypted txs within the regular section.
    const size_t numCTXs       = static_cast<size_t>( CTXsProportion * _limit );
    const size_t numRegularTxs = _limit - numCTXs;

    size_t ctxIdx = txIdxInPrecomputedBatchCTX;
    for ( size_t i = 0; i < numCTXs; i++ ) {
        ctxIdx = (ctxIdx + 1) % numTotalCTXTxs;
        selectedTxs.emplaceBackCTX( pools.onlyCTXs.at(ctxIdx) );
    }
    txIdxInPrecomputedBatchCTX = ctxIdx;

    size_t regularIdx = txIdxInPrecomputedBatchRegular;
    for ( size_t i = 0; i < numRegularTxs; i++ ) {
        regularIdx = (regularIdx + 1) % numTotalRegularTxs;
        selectedTxs.emplaceBackRegular( pools.onlyRegularTxs.at(regularIdx) );
    }
    txIdxInPrecomputedBatchRegular = regularIdx;

    return selectedTxs;
};
#endif
