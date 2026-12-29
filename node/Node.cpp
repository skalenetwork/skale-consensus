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

    You should have received a copy of the GNU Affero General fPublic License
    along with skale-consensus.  If not, see <https://www.gnu.org/licenses/>.

    @file Node.cpp
    @author Stan Kladko
    @date 2018
*/


#include <chrono>
#include "leveldb/db.h"


#ifdef BITE
#include <folly/executors/CPUThreadPoolExecutor.h>
#endif

#include "SkaleCommon.h"
#include "Log.h"


#include "exceptions/ExitRequestedException.h"
#include "exceptions/FatalError.h"
#include "exceptions/InvalidArgumentException.h"
#include "exceptions/ParsingException.h"
#include "thirdparty/json.hpp"

#include "protocols/blockconsensus/BlockConsensusAgent.h"

#include "chains/TestConfig.h"
#include "crypto/bls_include.h"
#include "crypto/CryptoManager.h"
#include "libBLS/bls/BLSPublicKey.h"

#include "ConsensusEngine.h"
#include "ConsensusInterface.h"

#include "blockproposal/server/BlockProposalServerAgent.h"
#include "catchup/server/CatchupServerAgent.h"
#include "chains/Schain.h"
#include "datastructures/CommittedBlock.h"
#include "db/BlockDB.h"
#include "db/BlockProposalDB.h"
#include "db/BlockSigShareDB.h"
#include "db/ConsensusStateDB.h"
#include "db/DAProofDB.h"
#include "db/DASigShareDB.h"
#include "db/InternalInfoDB.h"
#include "db/MsgDB.h"
#include "db/PriceDB.h"
#include "db/ProposalHashDB.h"
#include "db/ProposalVectorDB.h"
#include "db/RandomDB.h"

#ifdef BITE
#include "db/TEDecryptionDB.h"
#endif

#include "db/SigDB.h"
#include "messages/Message.h"
#include "messages/NetworkMessageEnvelope.h"
#include "network/Sockets.h"
#include "network/TCPServerSocket.h"
#include "network/ZMQNetwork.h"
#include "network/ZMQSockets.h"
#include "json/JSONFactory.h"
#include "db/StorageLimits.h"
#include "utils/Time.h"
#include "NodeInfo.h"
#include "Node.h"
#include "protocols/blockconsensus/ConsensusSignatureDomains.h"


using namespace std;


const string& Node::getGethUrl() const {
    return gethURL;
}


Node::Node( const nlohmann::json& _cfg, ConsensusEngine* _consensusEngine, bool _useSGX,
    string _sgxURL, string _sgxSSLKeyFileFullPath, string _sgxSSLCertFileFullPath,
    string _ecdsaKeyName, ptr< vector< string > > _ecdsaPublicKeys, string _blsKeyName,
    ptr< vector< ptr< vector< string > > > > _blsPublicKeys, ptr< libBLS::BLSPublicKey > _blsPublicKey,
    string& _gethURL, ptr< map< uint64_t, ptr< libBLS::BLSPublicKey > > > _previousBlsPublicKeys,
    ptr< map< uint64_t, string > > _historicECDSAPublicKeys,
    ptr< map< uint64_t, vector< uint64_t > > > _historicNodeGroups, bool _isSyncNode,
    bool _isArchiveModeEnabled )
    : gethURL( _gethURL ), isSyncNode( _isSyncNode ), isArchiveModeEnabled( _isArchiveModeEnabled ) {
    if ( _consensusEngine ) {
        patchTimestamps = _consensusEngine->getPatchTimestamps();
    }

    historicECDSAPublicKeys = make_shared< map< uint64_t, string > >();
    historicNodeGroups = make_shared< map< uint64_t, vector< uint64_t > > >();


    // trim slash from URL
    if ( !gethURL.empty() && gethURL.at( gethURL.size() - 1 ) == '/' ) {
        gethURL = gethURL.substr( 0, gethURL.size() - 1 );
    }


    ecdsaPublicKeys = _ecdsaPublicKeys;
    blsPublicKeys = _blsPublicKeys;
    blsPublicKey = _blsPublicKey;
    previousBlsPublicKeys = _previousBlsPublicKeys;
    historicECDSAPublicKeys = _historicECDSAPublicKeys;
    historicNodeGroups = _historicNodeGroups;

    sgxEnabled = _useSGX;

    if ( sgxEnabled ) {
        CHECK_ARGUMENT( !_sgxURL.empty() )
        if ( _sgxURL.find( "https:/" ) != string::npos ) {
            CHECK_ARGUMENT( !_sgxSSLKeyFileFullPath.empty() )
            CHECK_ARGUMENT( !_sgxSSLCertFileFullPath.empty() )
        }
        CHECK_ARGUMENT( !_ecdsaKeyName.empty() && _ecdsaPublicKeys );
        CHECK_ARGUMENT( !_blsKeyName.empty() && _blsPublicKeys );
        CHECK_ARGUMENT( _blsPublicKey );
        CHECK_ARGUMENT( _previousBlsPublicKeys );
        CHECK_ARGUMENT( _historicECDSAPublicKeys );
        CHECK_ARGUMENT( _historicNodeGroups );

        CHECK_STATE( JSONFactory::splitString( _ecdsaKeyName )->size() == 2 );
        CHECK_STATE( JSONFactory::splitString( _blsKeyName )->size() == 7 );

        ecdsaKeyName = _ecdsaKeyName;

        blsKeyName = _blsKeyName;


        static string empty( "" );

        sgxURL = _sgxURL;
        sgxSSLKeyFileFullPath = _sgxSSLKeyFileFullPath;
        sgxSSLCertFileFullPath = _sgxSSLCertFileFullPath;
    }

    this->consensusEngine = _consensusEngine;
    this->nodeInfosByIndex = make_shared< map< uint64_t, ptr< NodeInfo > > >();
    this->nodeInfosById = make_shared< map< uint64_t, ptr< NodeInfo > > >();

    this->startedServers = false;
    this->startedClients = false;

    this->cfg = _cfg;

    try {
        initParamsFromConfig();
    } catch ( ... ) {
        throw_with_nested( ParsingException( "Could not parse params", __CLASS_NAME__ ) );
    }
    initLogging();
}

void Node::initLevelDBs() {
    auto dbDir = consensusEngine->getDbDir();
    string blockDBPrefix = "blocks_" + to_string( nodeID ) + ".db";
    string randomDBPrefix = "randoms_" + to_string( nodeID ) + ".db";
    string priceDBPrefix = "prices_" + to_string( nodeID ) + ".db";
    string proposalHashDBPrefix = "/proposal_hashes_" + to_string( nodeID ) + ".db";
    string proposalVectorDBPrefix = "/proposal_vectors_" + to_string( nodeID ) + ".db";
    string outgoingMsgDBPrefix = "/outgoing_msgs_" + to_string( nodeID ) + ".db";
    string incomingMsgDBPrefix = "/incoming_msgs_" + to_string( nodeID ) + ".db";
    string consensusStateDBPrefix = "/consensus_state_" + to_string( nodeID ) + ".db";
    string blockSigShareDBPrefix = "/block_sigshares_" + to_string( nodeID ) + ".db";
    string daSigShareDBPrefix = "/da_sigshares_" + to_string( nodeID ) + ".db";
    string daProofDBPrefix = "/da_proofs_" + to_string( nodeID ) + ".db";
    string blockProposalDBPrefix = "/block_proposals_" + to_string( nodeID ) + ".db";
    string internalInfoDBPrefix = "/internal_info_" + to_string( nodeID ) + ".db";
#ifdef BITE
    string teDecryptionDBPrefix = "/te_decryptshares_" + to_string( nodeID ) + ".db";

    string offchainBlockSigShareDBPrefix = "/block_sigshares_offchain_" + to_string( nodeID ) + ".db";

#endif // BITE


    blockDB =
        make_shared< BlockDB >( getSchain(), dbDir, blockDBPrefix, getNodeID(), getBlockDBSize() );
    randomDB = make_shared< RandomDB >(
        getSchain(), dbDir, randomDBPrefix, getNodeID(), getRandomDBSize() );
    priceDB =
        make_shared< PriceDB >( getSchain(), dbDir, priceDBPrefix, getNodeID(), getPriceDBSize() );
    proposalHashDB = make_shared< ProposalHashDB >(
        getSchain(), dbDir, proposalHashDBPrefix, getNodeID(), getProposalHashDBSize() );
    proposalVectorDB = make_shared< ProposalVectorDB >(
        getSchain(), dbDir, proposalVectorDBPrefix, getNodeID(), getProposalVectorDBSize() );

    outgoingMsgDB = make_shared< MsgDB >(
        getSchain(), dbDir, outgoingMsgDBPrefix, getNodeID(), getOutgoingMsgDBSize() );

    incomingMsgDB = make_shared< MsgDB >(
        getSchain(), dbDir, incomingMsgDBPrefix, getNodeID(), getIncomingMsgDBSize() );

    consensusStateDB = make_shared< ConsensusStateDB >(
        getSchain(), dbDir, consensusStateDBPrefix, getNodeID(), getConsensusStateDBSize() );


    blockSigShareDB = make_shared< BlockSigShareDB >(
        getSchain(), dbDir, blockSigShareDBPrefix, getNodeID(), getBlockSigShareDBSize() );

    daSigShareDB = make_shared< DASigShareDB >(
        getSchain(), dbDir, daSigShareDBPrefix, getNodeID(), getDaSigShareDBSize() );
    daProofDB = make_shared< DAProofDB >(
        getSchain(), dbDir, daProofDBPrefix, getNodeID(), getDaProofDBSize() );
    blockProposalDB = make_shared< BlockProposalDB >(
        getSchain(), dbDir, blockProposalDBPrefix, getNodeID(), getBlockProposalDBSize() );

    internalInfoDB = make_shared< InternalInfoDB >(
        getSchain(), dbDir, internalInfoDBPrefix, getNodeID(), getInternalInfoDBSize() );


#ifdef BITE
    teDecryptionDB = make_shared< TEDecryptionDB >(
        getSchain(), dbDir, teDecryptionDBPrefix, getNodeID(), getTEDecryptionDBSize() );

    offchainBlockSigShareDB = make_shared< BlockSigShareDB >(
        getSchain(), dbDir, offchainBlockSigShareDBPrefix, getNodeID(), getBlockSigShareDBSize(), string( blockconsensus::REENCRYPTION_RANDOM_DOMAIN ) );
    
#endif // BITE

}

void Node::initLogging() {
    log = make_shared< SkaleLog >( nodeID, getConsensusEngine() );

    if ( cfg.find( "logLevel" ) != cfg.end() ) {
        string logLevel = cfg.at( "logLevel" ).get< string >();
        log->setGlobalLogLevel( logLevel );
    }

    for ( auto&& item : log->loggers ) {
        string category = "logLevel" + item.first;
        if ( cfg.find( category ) != cfg.end() ) {
            string logLevel = cfg.at( category ).get< string >();
            CONS_LOG( info, "Setting log level:" << category << ":" << logLevel );
            log->loggers[item.first]->set_level( SkaleLog::logLevelFromString( logLevel ) );
        }
    }
}


void Node::initParamsFromConfig() {
    auto engine = getConsensusEngine();
    CHECK_STATE( engine );
    auto storageLimits = engine->getStorageLimits();
    CHECK_STATE( storageLimits );

    nodeID = cfg.at( "nodeID" ).get< uint64_t >();
    name = cfg.at( "nodeName" ).get< string >();
    bindIP = cfg.at( "bindIP" ).get< string >();
    basePort = network_port( cfg.at( "basePort" ).get< int >() );

    catchupIntervalMS = getParamUint64( "catchupIntervalMs", CATCHUP_INTERVAL_MS );
    monitoringIntervalMs = getParamUint64( "monitoringIntervalMs", MONITORING_INTERVAL_MS );
    stuckMonitoringIntervalMs =
        getParamUint64( "stuckMonitoringIntervalMs", STUCK_MONITORING_INTERVAL_MS );
    stuckRestartIntervalMs = getParamUint64( "stuckRestartIntervalMs", STUCK_RESTART_INTERVAL_MS );
    waitAfterNetworkErrorMs =
        getParamUint64( "waitAfterNetworkErrorMs", WAIT_AFTER_NETWORK_ERROR_MS );
    maxCatchupDownloadBytes =
        getParamUint64( "maxCatchupDownloadBytes", MAX_CATCHUP_DOWNLOAD_BYTES );
    maxTransactionsPerBlock =
        getParamUint64( "maxTransactionsPerBlock", MAX_TRANSACTIONS_PER_BLOCK );

    minBlockIntervalMs = getParamUint64( "minBlockIntervalMs", MIN_BLOCK_INTERVAL_MS );
    catchupTimeoutSec = getParamUint64( "catchupTimeoutSec", CATCHUP_TIMEOUT_SEC );
    syncNodeCatchupTimeoutSec =
        getParamUint64( "syncNodeCatchupTimeoutSec", SYNC_NODE_CATCHUP_TIMEOUT_SEC );
    readJsonHeaderTimeoutSec =
        getParamUint64( "readJsonHeaderTimeoutSec", READ_JSON_HEADER_TIMEOUT_SEC );
    syncNodeReadJsonHeaderTimeoutSec =
        getParamUint64( "syncNodeReadJsonHeaderTimeoutSec", SYNC_NODE_READ_JSON_HEADER_TIMEOUT_SEC );
    testNet = ( getParamUint64( "isTestNet", 0 ) > 0 );

    blockDBSize = storageLimits->getBlockDbSize();
    proposalHashDBSize = storageLimits->getProposalHashDbSize();
    proposalVectorDBSize = storageLimits->getProposalVectorDbSize();
    outgoingMsgDBSize = storageLimits->getOutgoingMsgDbSize();
    incomingMsgDBSize = storageLimits->getIncomingMsgDbSize();
    consensusStateDBSize = storageLimits->getConsensusStateDbSize();
    blockSigShareDBSize = storageLimits->getBlockSigShareDbSize();
    daSigShareDBSize = storageLimits->getDaSigShareDbSize();
    daProofDBSize = storageLimits->getDaProofDbSize();
    randomDBSize = storageLimits->getRandomDbSize();
    priceDBSize = storageLimits->getPriceDbSize();
    blockProposalDBSize = storageLimits->getBlockProposalDbSize();
    internalInfoDBSize = storageLimits->getInternalInfoDbSize();
#ifdef  BITE
    teDecryptionDBSize = storageLimits->getTEDecryptionDbSize();
#endif

    visualizationType = getParamUint64( "visualizationType", 0 );

    simulateNetworkWriteDelayMs = getParamInt64( "simulateNetworkWriteDelayMs", 0 );

    testConfig = make_shared< TestConfig >( cfg );

    // For tests, allow env/config overrides while preserving any values already
    // injected by ConsensusEngine::setTestPatchTimestamps().
    if ( !consensusEngine->getExtFace() ) {
        auto getExistingPatchTs = [this]( const char* _name ) -> uint64_t {
            auto it = patchTimestamps.find( _name );
            return it == patchTimestamps.end() ? 0 : it->second;
        };

        patchTimestamps["fastConsensusPatchTimestamp"] =
            getParamUint64( "fastConsensusPatchTimestamp",
                getExistingPatchTs( "fastConsensusPatchTimestamp" ) );
        patchTimestamps["verifyDaSigsPatchTimestamp"] =
            getParamUint64( "verifyDaSigsPatchTimestamp",
                getExistingPatchTs( "verifyDaSigsPatchTimestamp" ) );
        patchTimestamps["verifyBlsSyncPatchTimestamp"] =
            getParamUint64( "verifyBlsSyncPatchTimestamp",
                getExistingPatchTs( "verifyBlsSyncPatchTimestamp" ) );
#ifdef BITE
        auto bite2PatchTs =
            getParamUint64( "bite2PatchTimestamp",
                getExistingPatchTs( "bite2PatchTimestamp" ) );
        patchTimestamps["bite2PatchTimestamp"] = bite2PatchTs;
#endif
    }
}

uint64_t Node::getProposalHashDBSize() const {
    return proposalHashDBSize;
}

uint64_t Node::getProposalVectorDBSize() const {
    return proposalVectorDBSize;
}

uint64_t Node::getOutgoingMsgDBSize() const {
    return outgoingMsgDBSize;
}

uint64_t Node::getIncomingMsgDBSize() const {
    return incomingMsgDBSize;
}

Node::~Node() {}


TimeStamp Node::readTimeStampFromBlockDB( block_id _blockID ) {
    if ( _blockID == 0 )
        return TimeStamp( 0, 0 );

    try {
        auto block = getBlockDB()->getBlock( _blockID, getSchain()->getCryptoManager() );
        CHECK_STATE2( block, "No block in consensus db" );
        return TimeStamp( block->getTimeStampS(), block->getTimeStampMs() );
    } catch ( exception& e ) {
        // do not stop the node here, bootstrap handles blocks that can not be read
        CONS_LOG( err, "Could not read timestamp of block " << to_string( ( uint64_t ) _blockID ) );
        SkaleException::logNested( e );
        return TimeStamp( 0, 0 );
    }
}


void Node::startServers( ptr< vector< uint8_t > > _startingFromSnapshotWithThisAsLastBlock ) {
    // when starting from a snapshot, the blocksdb is initially empty and
    // skaled will pass to consensus the last committed block coming from the snapshot

    if ( _startingFromSnapshotWithThisAsLastBlock ) {
        CONS_LOG( info, "Starting from a snapshot. Importing last block from the snapshot" );
        // deserialize block. This will verify sigs on it
        // We do not sigs on it now since skaled is trusted
        auto block = CommittedBlock::deserialize(
            _startingFromSnapshotWithThisAsLastBlock, this->getSchain()->getCryptoManager(),
#ifdef BITE
            this->getSchain()->getBiteManager(),
#endif
            true );
        // now save the block into the blocks dd
        getBlockDB()->saveBlock( block );
#ifdef BITE
        auto reencryptionSignature = block->getReencryptionThresholdSig();
        if ( getSchain()->bite2Patch( getSchain()->getLastCommittedBlockTimeStamp().getS() ) ) {
            CHECK_STATE2( reencryptionSignature.has_value(),
                "BITE2 patch is enabled but reencryption signature is missing for imported snapshot block " +
                    to_string( (uint64_t) block->getBlockID() ) );
            CHECK_STATE2( !reencryptionSignature->empty(),
                "BITE2 patch is enabled but reencryption signature is empty for imported snapshot block " +
                    to_string( (uint64_t) block->getBlockID() ) );

            auto random = Schain::calculateRandomFromSignatureString( *reencryptionSignature );
            getRandomDB()->writeDomainRandom(
                blockconsensus::REENCRYPTION_RANDOM_DOMAIN, block->getBlockID(), random );
        }
        else {
            CHECK_STATE2( !reencryptionSignature.has_value(),
                "BITE2 patch is not enabled but reencryption signature is present for imported snapshot block " + to_string( (uint64_t) block->getBlockID() ) );
        }
#endif
        // now do a sanitity check, that the block was imported OK
        CHECK_STATE2( block->getBlockID() == getBlockDB()->readLastCommittedBlockID(),
            "Imported a block from a snapshot, but last committed block id in db did not update" );
        CONS_LOG( info, "Last block from the snapshot imported OK" );
    }


    CHECK_STATE( !startedServers );

    // Temporarily set the last committed block info to the last block saved in consensus, until
    // bootstrap sets the final one. The id filters out old messages. The timestamp has to match it,
    // since the node already takes part in consensus and patches are enabled by this timestamp.
    auto lastCommittedBlockIDInConsensus = getBlockDB()->readLastCommittedBlockID();
    auto lastCommittedTimeStamp = readTimeStampFromBlockDB( lastCommittedBlockIDInConsensus );
    sChain->initLastCommittedBlockInfo(
        ( uint64_t ) lastCommittedBlockIDInConsensus, lastCommittedTimeStamp );

    CONS_LOG( info, "Starting node" );

    CONS_LOG( trace, "Initing sockets" );

    this->sockets = make_shared< Sockets >( *this );

    sockets->initSockets( bindIP, ( uint16_t ) basePort );

    CONS_LOG( trace, "Constructing servers" );

    sChain->constructServers( sockets );

    CONS_LOG( trace, " Creating consensus network" );

    if ( !isSyncOnlyNode() ) {
        network = make_shared< ZMQNetwork >( *sChain );

        CONS_LOG( trace, " Starting consensus messaging" );

        network->startThreads();
    }

    CONS_LOG( trace, "Starting schain" );

    sChain->startThreads();

    CONS_LOG( trace, "Releasing server threads" );

    releaseGlobalServerBarrier();
}


void Node::startClients() {
    if ( isExitRequested() )
        return;
    sChain->healthCheck();
    if ( isExitRequested() )
        return;
    releaseGlobalClientBarrier();
}

void Node::testNodeInfos() {
    auto engine = getConsensusEngine();
    CHECK_STATE( engine );
    if ( engine->testNodeInfosById == nullptr ) {
        engine->testNodeInfosById = nodeInfosById;
    } else {
        CHECK_STATE( engine->testNodeInfosById->size() == nodeInfosById->size() )
        for ( auto&& item : *engine->testNodeInfosById ) {
            CHECK_STATE2( nodeInfosById->count( item.first ) == 1,
                "Could not find node_id " + to_string( item.first ) );
            CHECK_STATE( nodeInfosById->at( item.first )->getNodeID() == item.second->getNodeID() );
            CHECK_STATE( nodeInfosById->at( item.first )->getSchainIndex() ==
                         item.second->getSchainIndex() );
        }
    }

    if ( engine->testNodeInfosByIndex == nullptr ) {
        CHECK_STATE( nodeInfosByIndex );
        engine->testNodeInfosByIndex = nodeInfosByIndex;
    } else {
        CHECK_STATE( engine->testNodeInfosByIndex->size() == nodeInfosByIndex->size() )
        for ( auto&& item : *engine->testNodeInfosByIndex ) {
            CHECK_STATE2( nodeInfosByIndex->count( item.first ) == 1,
                "Could not find schain index " + to_string( item.first ) );
            CHECK_STATE(
                nodeInfosByIndex->at( item.first )->getNodeID() == item.second->getNodeID() );
            CHECK_STATE( nodeInfosByIndex->at( item.first )->getSchainIndex() ==
                         item.second->getSchainIndex() );
        }
    }

    ptr< map< uint64_t, ptr< NodeInfo > > > testNodeInfosByIndex;
    ptr< map< uint64_t, ptr< NodeInfo > > > testNodeInfosById;
}

void Node::setPaused(bool paused) {
    if ( paused && !consensusIsPaused ) {
        CONS_LOG( warn, "Consensus stopped (paused)" );
    }
    else if ( !paused && consensusIsPaused ) {
        lastUnpauseTimeMs = Time::getCurrentTimeMs();
        CONS_LOG( warn, "Consensus resumed (unpaused)" );
    }
    consensusIsPaused = paused;

    if ( paused ) {
        // Set the flag first, then drain. A fetch that is already in flight holds
        // proposalFetchMutex - possibly blocked for a few ms inside skaled waiting for a
        // transaction to appear - so this blocks until it returns.
        std::lock_guard< std::mutex > drainInFlightFetch( proposalFetchMutex );
    }
}

bool Node::isPaused() const {
    return consensusIsPaused;
}

std::unique_lock< std::mutex > Node::lockProposalFetch() {
    return std::unique_lock< std::mutex >( proposalFetchMutex );
}

uint64_t Node::getLastUnpauseTimeMs() const {
    return lastUnpauseTimeMs;
}

void Node::setNodeInfo( const ptr< NodeInfo >& _nodeInfo ) {
    CHECK_ARGUMENT( _nodeInfo );
    ( *nodeInfosByIndex )[( uint64_t ) _nodeInfo->getSchainIndex()] = _nodeInfo;
    ( *nodeInfosById )[( uint64_t ) _nodeInfo->getNodeID()] = _nodeInfo;
}

void Node::setSchain( const ptr< Schain >& _schain ) {
    CHECK_STATE( sChain == nullptr );
    this->sChain = _schain;
    initLevelDBs();

    this->inited = true;
}

void Node::initSchain( const ptr< Node >& _node, schain_index _schainIndex, schain_id _schainId,
    const vector< ptr< NodeInfo > >& remoteNodeInfos, ConsensusExtFace* _extFace,
    string& _schainName ) {
    set< string > ipPortSet;

    try {
        logThreadLocal_ = _node->getLog();

        for ( auto& rni : remoteNodeInfos ) {
            CONS_LOG( debug, "Adding Node Info:" << to_string( rni->getSchainIndex() ) );
            _node->setNodeInfo( rni );
            CONS_LOG( debug, "Got IP" << rni->getBaseIP() );

            auto ipPortString = rni->getBaseIP() + ":" + to_string( ( uint16_t ) rni->getPort() );

            CONS_LOG( info, "Adding:" << ipPortString );

            if ( ipPortSet.count( ipPortString ) > 0 ) {
                BOOST_THROW_EXCEPTION( InvalidStateException(
                    "Double entry is found in schain config:  " + ipPortString, __CLASS_NAME__ ) );
            } else {
                ipPortSet.insert( ipPortString );
            }
        }
        _node->testNodeInfos();

        auto chain = make_shared< Schain >( _node, _schainIndex, _schainId, _extFace, _schainName );

        _node->setSchain( chain );

#ifdef BITE
        nodeCount = chain->getNodeCount();
        schainId = _schainId;
        CHECK_STATE(nodeCount > 0);
#endif


        if ( _node->isSyncOnlyNode() ) {
            return;
        }

        chain->createBlockConsensusInstance();
#ifndef FAIR
        chain->createOracleInstance();
#endif


    } catch ( ... ) {
        throw_with_nested( FatalError( __FUNCTION__, __CLASS_NAME__ ) );
    }
}


void Node::waitOnGlobalServerStartBarrier( Agent* _agent ) {
    CHECK_ARGUMENT( _agent );
    logThreadLocal_ = _agent->getSchain()->getNode()->getLog();
    std::unique_lock< std::mutex > mlock( threadServerCondMutex );
    while ( !startedServers ) {
        if ( exitRequested )
            break;
        // threadServerConditionVariable.wait(mlock);
        threadServerConditionVariable.wait_for( mlock, std::chrono::milliseconds( 1000 ) );
    }
}

void Node::releaseGlobalServerBarrier() {
    RETURN_IF_PREVIOUSLY_CALLED( startedServers )

    std::lock_guard< std::mutex > lock( threadServerCondMutex );

    threadServerConditionVariable.notify_all();
}


void Node::waitOnGlobalClientStartBarrier() {
    logThreadLocal_ = getLog();
    std::unique_lock< std::mutex > mlock( threadClientCondMutex );
    while ( !startedClients ) {
        if ( exitRequested )
            break;
        // threadClientConditionVariable.wait(mlock);
        threadClientConditionVariable.wait_for( mlock, std::chrono::milliseconds( 1000 ) );
    }
}


void Node::releaseGlobalClientBarrier() {
    RETURN_IF_PREVIOUSLY_CALLED( startedClients )

    std::lock_guard< std::mutex > lock( threadClientCondMutex );

    threadClientConditionVariable.notify_all();
}

/*
 * This will attempt to exit on block boundary for CONSENSUS_WAIT_TIME_BEFORE_HARD_EXIT_MS
 * and then  if no luck do hard exit immediately
 */
void Node::doSoftAndThenHardExit() {
    CONS_LOG( info, "Node::exit() requested" );

    // guaranteed to execute only once
    RETURN_IF_PREVIOUSLY_CALLED( exitCalled )

    exitOnBlockBoundaryRequested = true;
    const bool wasStarted = isStarted();

    // this handles the case when exit is called very early
    // so that the start barriers were not released yet
    // then they have to be released for system to start working
    // so it can finish
    releaseGlobalClientBarrier();
    releaseGlobalServerBarrier();

    // Test helpers can construct a node/schain pair without starting services.
    // Releasing the barriers above mutates the started flags, so use the state
    // captured before the release to detect this case correctly.
    if ( !wasStarted ) {
        exitImmediately();
        return;
    }

    // we try to wait until the next block is mined, unless the exit
    // was initiated by a fatal error in consensus. In the latter case
    // there is not point waiting since consensus will not finish

    if ( fatalErrorOccured ) {
        exitImmediately();
        return;
    }


    // wait until block completes EVM processing
    while ( getSchain()->isInCreateBlock() ) {
        usleep( 100 * 1000 );
    }

    auto startTimeMs = Time::getCurrentTimeMs();

    CONS_LOG( info, "Node::exit() will try to exit on block boundary for "
                   << to_string( CONSENSUS_WAIT_TIME_BEFORE_HARD_EXIT_MS / 1000 ) << " seconds" );

    while ( Time::getCurrentTimeMs() < startTimeMs + CONSENSUS_WAIT_TIME_BEFORE_HARD_EXIT_MS ) {
        usleep( 100 * 1000 );
        // Wait until exit has been called by the thread that pushes blocks to skaled
        // then return.
        if ( isExitRequested() )
            return;
    }

    // no luck exiting on block boundary - exit the hard way

    CONS_LOG( info, "No luck exiting on block boundary. Exiting immediately" );
    exitImmediately();
}

/*
 * This will set exitRequested flag so all threads will immediately start exiting
 */
void Node::exitImmediately() {
    // guaranteed to execute only once
    RETURN_IF_PREVIOUSLY_CALLED( exitRequested )

    CONS_LOG( info, __FUNCTION__ << string( " called" ) );

    getSchain()->stopStatusServer();

    CONS_LOG( info, "Status server stopped" );

    notifyAllAgentsAndInterruptIo();

    CONS_LOG( info, __FUNCTION__ << string( " completed" ) );
}

/* this is called immediately after block is processed so we can exit
 on block boundary. It will initiate immediate exit of consensus and throw ExitRequestedException
 so the current thread will exit.
 */
void Node::checkForExitOnBlockBoundaryAndExitIfNeeded() {
    if ( getSchain()->getNode()->isExitOnBlockBoundaryRequested() ) {
        // do immediate exit since we are at the safe point
        auto msg = "Exiting on block boundary for block " +
                   to_string( getSchain()->getLastCommittedBlockID() );
        CONS_LOG( info, msg );
        getSchain()->getNode()->exitImmediately();
        throw ExitRequestedException( "Exit on block boundary successful" );
    }
}


void Node::notifyAllAgentsAndInterruptIo() {
    CONS_LOG( info, "consensus engine exiting: close all sockets called" );

    // guaranteed to run only once

    RETURN_IF_PREVIOUSLY_CALLED( closeAllSocketsCalled );

    threadServerConditionVariable.notify_all();

    CONS_LOG( info, "consensus engine exiting: server conditional vars notified" );

    {
        LOCK( agentsLock );

        CHECK_STATE( agents.size() > 0 );

        for ( auto&& agent : agents ) {
            agent->notifyAllConditionVariables();
        }
    }

    CONS_LOG( info, "consensus engine exiting: agent conditional vars notified" );

    if ( sockets && sockets->catchupSocket )
        sockets->catchupSocket->touch();

    CONS_LOG( info, "consensus engine exiting: catchup socket touched" );

    if ( isSyncOnlyNode() )
        return;

    if ( sockets && sockets->blockProposalSocket ) {
        sockets->blockProposalSocket->touch();
        CONS_LOG( info, "consensus engine exiting: block proposal socket touched" );
    }

    getSchain()->getCryptoManager()->exitZMQClient();
    CONS_LOG( info, "consensus engine exiting: exitZMQClient called" );
}

void Node::closeZMQSocketsAfterJoin() {
    if ( !sockets ) {
        return;
    }

    sockets->getConsensusZMQSockets()->closeAndCleanupAll();
    CONS_LOG( info, "consensus engine exiting: ZMQ sockets closeAndCleanupAll called" );
}

/*
 * Throw exception is exitRequested is true;
 */
void Node::exitCheck() {
    if ( exitRequested ) {
        BOOST_THROW_EXCEPTION( ExitRequestedException( __CLASS_NAME__ ) );
    }
}

/*
 * Fatal exit happened in consensus. Tell skaled to exit.
 */
void Node::initiateApplicationExitOnFatalConsensusError( const string& message ) {
    CONS_LOG( info, __FUNCTION__ << string( " called" ) );

    // guaranteed to execute only once
    RETURN_IF_PREVIOUSLY_CALLED( fatalErrorOccured )
    auto extFace = consensusEngine->getExtFace();

    if ( extFace ) {
        extFace->terminateApplication();
    } else {
        // we are in a testing mode and there is no skaled
        // just force consensus exit
        exitImmediately();
    }
    CONS_LOG( critical, message );
}

bool Node::isExitOnBlockBoundaryRequested() const {
    return exitOnBlockBoundaryRequested;
}


void Node::registerAgent( Agent* _agent ) {
    CHECK_ARGUMENT( _agent );
    LOCK( agentsLock );
    agents.push_back( _agent );
}


bool Node::isSgxEnabled() {
    return sgxEnabled;
}
string Node::getEcdsaKeyName() {
    CHECK_STATE( !ecdsaKeyName.empty() );
    return ecdsaKeyName;
}
ptr< vector< string > > Node::getEcdsaPublicKeys() {
    CHECK_STATE( ecdsaPublicKeys );
    return ecdsaPublicKeys;
}
string Node::getBlsKeyName() {
    CHECK_STATE( !blsKeyName.empty() );
    return blsKeyName;
}
ptr< vector< ptr< vector< string > > > > Node::getBlsPublicKeys() {
    CHECK_STATE( blsPublicKeys );
    return blsPublicKeys;
}
ptr< libBLS::BLSPublicKey > Node::getBlsPublicKey() {
    CHECK_STATE( blsPublicKey );
    return blsPublicKey;
}
ptr< map< uint64_t, ptr< libBLS::BLSPublicKey > > > Node::getPreviousBLSPublicKeys() {
    CHECK_STATE( previousBlsPublicKeys );
    return previousBlsPublicKeys;
}
ptr< map< uint64_t, string > > Node::getHistoricECDSAPublicKeys() {
    CHECK_STATE( historicECDSAPublicKeys );
    return historicECDSAPublicKeys;
}
ptr< map< uint64_t, vector< uint64_t > > > Node::getHistoricNodeGroups() {
    CHECK_STATE( historicNodeGroups );
    return historicNodeGroups;
}
bool Node::isInited() const {
    return inited;
}

bool Node::isSyncOnlyNode() const {
    return isSyncNode;
}

bool Node::isArchiveMode() const {
    return isArchiveModeEnabled;
}

bool Node::verifyRealSignatures() const {
    return sgxEnabled || ( isSyncNode && blsPublicKey );
}
const map< string, uint64_t >& Node::getPatchTimestamps() const {
    return patchTimestamps;
}
