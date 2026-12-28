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

    @file BlockProposal.cpp
    @author Stan Kladko
    @date 2018
*/


#include <boost/iostreams/device/array.hpp>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-copy"
#include <boost/iostreams/stream.hpp>
#pragma GCC diagnostic pop


#include "SkaleCommon.h"
#include "Log.h"

#include <network/Utils.h>
#include "exceptions/FatalError.h"
#include "exceptions/InvalidArgumentException.h"
#include "exceptions/ParsingException.h"
#ifdef BITE
#include "bite/BiteBlockProposalSerializer.h"
#endif
#include "crypto/BLAKE3Hash.h"
#include "crypto/CryptoManager.h"
#include "node/ConsensusEngine.h"
#include "exceptions/ExitRequestedException.h"
#include "headers/BlockProposalHeader.h"
#include "headers/BlockHeaderEncoding.h"
#include "chains/Schain.h"
#include "pendingqueue/PendingTransactionsAgent.h"
#include "datastructures/BlockProposalFragment.h"
#include "datastructures/BlockProposalFragmentList.h"
#include "headers/BlockProposalRequestHeader.h"

#include "utils//Time.h"

#include "Transaction.h"
#include "TransactionList.h"
#include "PartialHashesList.h"
#include "BlockProposal.h"


using namespace std;

BLAKE3Hash BlockProposal::getHash() {
    return hash;
}


void BlockProposal::calculateHash() {
    HASH_INIT(hasher);

    HASH_UPDATE(hasher, proposerIndex);
    HASH_UPDATE(hasher, proposerNodeID);
    HASH_UPDATE(hasher, schainID);
    HASH_UPDATE(hasher, blockID);
#ifdef BITE
    HASH_UPDATE(hasher, epochID);
#endif



    HASH_UPDATE(hasher, transactionCount);
    HASH_UPDATE(hasher, timeStamp);
    HASH_UPDATE(hasher, timeStampMs);

    uint32_t sz = transactionList->size();

    HASH_UPDATE(hasher, sz);

    // export into 8-bit unsigned values, most significant bit first:
    auto sr = Utils::u256ToBigEndianArray(getStateRoot());
    auto v = Utils::carray2Hex(sr->data(), sr->size());
    blake3_hasher_update(&hasher, (unsigned char *) v.data(), v.size());

    if (transactionList->size() > 0) {
        auto merkleRoot = transactionList->calculateTopMerkleRoot();
        blake3_hasher_update(&hasher, merkleRoot.getHash().data(), HASH_LEN);
    }
    auto buf = make_shared<array<uint8_t, HASH_LEN> >();

    blake3_hasher_finalize(&hasher, hash.data(), BLAKE3_OUT_LEN);
};


BlockProposal::BlockProposal(uint64_t _timeStamp, uint32_t _timeStampMs)
    : timeStamp(_timeStamp), timeStampMs(_timeStampMs) {
    proposerNodeID = 0;
    creationTime = Time::getCurrentTimeMs();
    totalBlockProposalObjects++;
};

BlockProposal::BlockProposal(schain_id _sChainId, node_id _proposerNodeId, block_id _blockID,
#ifdef BITE
    epoch_id _epochID,
#endif
                             schain_index _proposerIndex, const ptr<TransactionList> &_transactions, u256 _stateRoot,
                             uint64_t _timeStamp, __uint32_t _timeStampMs, const string &_signature,
                             const ptr<CryptoManager> &_cryptoManager)
    : schainID(_sChainId),
      proposerNodeID(_proposerNodeId),
      blockID(_blockID),
#ifdef BITE
      epochID(_epochID),
#endif
      proposerIndex(_proposerIndex),
      timeStamp(_timeStamp),
      timeStampMs(_timeStampMs),
      stateRoot(_stateRoot),
      transactionList(_transactions),
      signature(_signature) {
    creationTime = Time::getCurrentTimeMs();
    CHECK_ARGUMENT(_transactions);

    if (_proposerIndex == 0) {
        stateRoot = 0;
    }


#ifdef BITE
    CHECK_STATE(timeStamp > MODERN_TIME || _proposerIndex == 0)
#else
    CHECK_STATE( timeStamp > MODERN_TIME );
#endif

    transactionCount = transactionList->getItems()->size();
    calculateHash();

    if (_cryptoManager) {
        _cryptoManager->signProposal(this);
    } else {
        CHECK_ARGUMENT(_signature != "");
        signature = _signature;
    }

    totalBlockProposalObjects++;
}


ptr<PartialHashesList> BlockProposal::createPartialHashesList() {
    auto s = (uint64_t) this->transactionCount * PARTIAL_HASH_LEN;

    CHECK_STATE(transactionList);

    auto t = transactionList->getItems();

    if (s > MAX_BUFFER_SIZE) {
        InvalidArgumentException("Buffer size too large", __CLASS_NAME__);
    }

    auto partialHashes = make_shared<vector<uint8_t> >(s);

    for (uint64_t i = 0; i < transactionCount; i++) {
        for (size_t j = 0; j < PARTIAL_HASH_LEN; j++) {
            partialHashes->at(i * PARTIAL_HASH_LEN + j) = t->at(i)->getHash().at(j);
        }
    }

    return make_shared<PartialHashesList>(
        (transaction_count) transactionCount, partialHashes);
}

BlockProposal::~BlockProposal() {
    totalBlockProposalObjects--;
}

block_id BlockProposal::getBlockID() const {
    return blockID;
}

#ifdef BITE
epoch_id BlockProposal::getEpochID() const {
    return epochID;
}
#endif


schain_index BlockProposal::getProposerIndex() const {
    return proposerIndex;
}


node_id BlockProposal::getProposerNodeID() const {
    return proposerNodeID;
}


ptr<TransactionList> BlockProposal::getTransactionList() {
    CHECK_STATE(transactionList);
    return transactionList;
}

schain_id BlockProposal::getSchainID() const {
    return schainID;
}

transaction_count BlockProposal::getTransactionCount() const {
    return transactionCount;
}

uint64_t BlockProposal::getTimeStampS() const {
    return timeStamp;
}


uint32_t BlockProposal::getTimeStampMs() const {
    return timeStampMs;
}

void BlockProposal::addSignature(const string &_signature) {
    CHECK_ARGUMENT(!_signature.empty())
    signature = _signature;
}

string BlockProposal::getSignature() {
    CHECK_STATE(!signature.empty())
    return signature;
}

#ifdef BITE
bool BlockProposal::tryBeginMyDecryptionSharesComputation() {
    unique_lock<recursive_mutex> lock(m);

    if (myDecryptionSharesState.load(std::memory_order_acquire) !=
        MyDecryptionSharesState::NotStarted) {
        // already started or finished
        return false;
    }

    myDecryptionSharesState.store(MyDecryptionSharesState::InProgress, std::memory_order_release);
    return true;
}

void BlockProposal::markMyDecryptionSharesReady(
    const ptr<AESKeyDecryptionShareList> &_myDecryptionShares) {
    CHECK_STATE(_myDecryptionShares);

    unique_lock<recursive_mutex> lock(m);
    auto state = myDecryptionSharesState.load(std::memory_order_acquire);
    CHECK_STATE(state == MyDecryptionSharesState::NotStarted ||
                state == MyDecryptionSharesState::InProgress);
    CHECK_STATE(std::atomic_load(&myDecryptionShares) == nullptr);

    std::atomic_store(&myDecryptionShares, _myDecryptionShares);
    myDecryptionSharesState.store(MyDecryptionSharesState::Ready, std::memory_order_release);

    lock.unlock();
    myDecryptionSharesCond.notify_all();
}

void BlockProposal::markMyDecryptionSharesFailed() {
    unique_lock<recursive_mutex> lock(m);
    auto state = myDecryptionSharesState.load(std::memory_order_acquire);
    CHECK_STATE(state != MyDecryptionSharesState::Ready);
    CHECK_STATE(std::atomic_load(&myDecryptionShares) == nullptr);

    myDecryptionSharesState.store(MyDecryptionSharesState::Failed, std::memory_order_release);

    lock.unlock();
    myDecryptionSharesCond.notify_all();
}

bool BlockProposal::waitUntilMyDecryptionSharesResolved(uint64_t _timeoutMs) {
    unique_lock<recursive_mutex> lock(m);
    // Only block while a computation is actually in progress. NotStarted means no
    // computation was ever scheduled for this proposal (e.g. proposals reconstructed
    // from committed-block storage), so there is nothing to wait for and we return
    // right away instead of stalling for the full timeout.
    myDecryptionSharesCond.wait_for(lock, chrono::milliseconds(_timeoutMs), [this]() {
        return myDecryptionSharesState.load(std::memory_order_acquire) !=
               MyDecryptionSharesState::InProgress;
    });
    // Report success only when the shares reached a terminal, resolved state. In
    // particular NotStarted is not "resolved", so callers relying on the boolean
    // are not misled into treating never-computed shares as ready.
    auto state = myDecryptionSharesState.load(std::memory_order_acquire);
    return state == MyDecryptionSharesState::Ready ||
           state == MyDecryptionSharesState::Failed;
}

void BlockProposal::setMyDecryptionShares(
    const ptr<AESKeyDecryptionShareList> &_myDecryptionShares) {
    markMyDecryptionSharesReady(_myDecryptionShares);
}
#endif

ptr<BlockProposalRequestHeader> BlockProposal::createProposalRequestHeader(Schain *_sChain) {
    CHECK_ARGUMENT(_sChain);

    LOCK(m);

    if (!cachedProposalRequestHeader)
        cachedProposalRequestHeader = make_shared<BlockProposalRequestHeader>(*_sChain, *this);

    return cachedProposalRequestHeader;
}


ptr<BasicHeader> BlockProposal::createProposalHeader() {
    return make_shared<BlockProposalHeader>(*this);
}

ptr<vector<uint8_t> > BlockProposal::serializeProposal() {
    LOCK(m)

    if (cachedSerializedProposal)
        return cachedSerializedProposal;

    auto proposalHeader = createProposalHeader();

    CHECK_STATE(proposalHeader);

    cachedSerializedProposal = serializeTransactionsAndCompleteSerialization(proposalHeader);

    CHECK_STATE(cachedSerializedProposal);

    return cachedSerializedProposal;
}

ptr<vector<uint8_t> > BlockProposal::serializeTransactionsAndCompleteSerialization(
    ptr<BasicHeader> _blockHeader) {
#ifdef BITE
    return BiteBlockProposalSerializer::serializeTransactionsAndCompleteSerialization(_blockHeader, transactionList);
#else
    CHECK_STATE(_blockHeader)
    return joinHeaderAndTransactions(_blockHeader->serializeToString());
#endif
}

#ifndef BITE
ptr<vector<uint8_t> > BlockProposal::joinHeaderAndTransactions(const string &_header) {
    CHECK_STATE(BlockHeaderEncoding::encodingOf(_header) != HeaderEncoding::Unknown);
    CHECK_STATE(sizeof(uint64_t) + _header.size() <= MAX_BUFFER_SIZE);
    CHECK_STATE(transactionList);

    auto serializedList = transactionList->serialize(true);

    CHECK_STATE(serializedList);
    CHECK_STATE(serializedList->front() == '<');
    CHECK_STATE(serializedList->back() == '>');

    uint64_t headerLen = _header.size();
    auto headerLenBytes = reinterpret_cast<const uint8_t *>(&headerLen);

    auto block = make_shared<vector<uint8_t> >();
    block->reserve(sizeof(headerLen) + _header.size() + serializedList->size());
    block->insert(block->end(), headerLenBytes, headerLenBytes + sizeof(headerLen));
    block->insert(block->end(), _header.begin(), _header.end());
    block->insert(block->end(), serializedList->begin(), serializedList->end());
    return block;
}
#endif


ptr<BlockProposal> BlockProposal::makeFromNetworkSerialized(
    const ptr<vector<uint8_t> > &_serializedProposal, const ptr<CryptoManager> &_manager) {
    // we verify sigs when receiving from network
    auto proposal = BlockProposal::deserialize(_serializedProposal, _manager, true);
#ifdef BITE
    _manager->getSchain()->getBiteManager()->parseBITETransactions(proposal);
#endif
    return proposal;
}

ptr<BlockProposal>  BlockProposal::makeFromDBSerialized(
    const ptr<vector<uint8_t> > &_serializedProposal, const ptr<CryptoManager> &_manager) {
    // we do not verify sigs when reading from internal DB
    auto proposal = BlockProposal::deserialize(_serializedProposal, _manager, true);

#ifdef BITE
    _manager->getSchain()->getBiteManager()->parseBITETransactions(proposal);
    CHECK_STATE2(proposal->getFailedTransactionsRef().empty(), "Invalid BITE proposal received");
    CHECK_STATE2(proposal->getTransactionCiphertexts(), "Missing encrypted AES keys");
#endif

    return proposal;
}


ptr<BlockProposal> BlockProposal::deserialize(
    const ptr<vector<uint8_t> > &_serializedProposal, const ptr<CryptoManager> &_manager,
    bool _verifySig) {
#ifdef BITE
    // override static method
    return BiteBlockProposalSerializer::deserialize(_serializedProposal, _manager, _verifySig);
#endif

    CHECK_ARGUMENT(_serializedProposal);
    CHECK_ARGUMENT(_manager);

    string headerStr = BlockProposal::extractHeader(_serializedProposal);

    CHECK_STATE(!headerStr.empty());

    ptr<BlockProposalHeader> blockHeader;

    try {
        blockHeader = parseBlockHeader(headerStr);
        CHECK_STATE(blockHeader);
    } catch (ExitRequestedException &) {
        throw;
    } catch (...) {
        throw_with_nested(
            ParsingException("Could not parse block header: \n" +
                             BlockHeaderEncoding::toPrintable(headerStr), __CLASS_NAME__));
    }

    auto list = deserializeTransactions(blockHeader, headerStr, _serializedProposal);

    CHECK_STATE(list);

    auto sig = blockHeader->getSignature();

    CHECK_STATE(!sig.empty());

    auto proposal =
            BlockProposal::makeFromSerialized(blockHeader->getSchainID(), blockHeader->getProposerNodeId(),
                                              blockHeader->getBlockID(),
#ifdef BITE
                                              blockHeader->getEpochID(),
#endif

                                              blockHeader->getProposerIndex(), list,
                                              blockHeader->getStateRoot(), blockHeader->getTimeStamp(),
                                              blockHeader->getTimeStampMs(),
                                              blockHeader->getSignature(), nullptr);
    // default blocks are not ecdsa signed
    if (_verifySig && (blockHeader->getProposerIndex() != 0)) {
        try {
            _manager->verifyProposalECDSA(
                proposal, blockHeader->getBlockHash(), blockHeader->getSignature());
        } catch (...) {
            CONS_LOG(err, "Block proposer ecdsa signature did not verify for"
                << to_string( ( uint64_t ) proposal->getProposerIndex() ));
            throw_with_nested(InvalidStateException(__FUNCTION__, __CLASS_NAME__));
        }
    }


    proposal->cachedSerializedProposal = _serializedProposal;

    return proposal;
}

ptr<BlockProposal> BlockProposal::defragment(
    const ptr<BlockProposalFragmentList> &_fragmentList,
    const ptr<CryptoManager> &_cryptoManager) {
    CHECK_ARGUMENT(_fragmentList);
    CHECK_ARGUMENT(_cryptoManager);

    try {
        auto result = deserialize(_fragmentList->serialize(), _cryptoManager, true);
        CHECK_STATE(result);
        return result;
    } catch (exception &e) {
        SkaleException::logNested(e);
        throw_with_nested(InvalidStateException(__FUNCTION__, __CLASS_NAME__));
    }
}

ptr<BlockProposalFragment> BlockProposal::getFragment(
    uint64_t _totalFragments, fragment_index _index
#ifdef BITE
    , schain_index _decryptorIndex
    , ptr< AESKeyDecryptionShareList > _decryptionShares
#endif
) {
    CHECK_ARGUMENT(_totalFragments > 0);
    CHECK_ARGUMENT(_index <= _totalFragments);
    LOCK(m)

    auto sp = serializeProposal();

    CHECK_STATE(sp);

    auto blockSize = sp->size();

    uint64_t fragmentStandardSize;

    // this function is ceiling division of blockSize / _totalFragments
    if (blockSize % _totalFragments == 0) {
        fragmentStandardSize = sp->size() / _totalFragments;
    } else {
        fragmentStandardSize = sp->size() / _totalFragments + 1;
    }

    auto startIndex = fragmentStandardSize * ((uint64_t) _index - 1);

    auto fragmentData = make_shared<vector<uint8_t> >();

    fragmentData->reserve(fragmentStandardSize + 2);

#ifdef BITE
    if (_index == _totalFragments) {
        fragmentData->insert(fragmentData->begin(), sp->begin() + startIndex, sp->end());
    } else {
        fragmentData->insert(fragmentData->begin(), sp->begin() + startIndex,
                             sp->begin() + startIndex + fragmentStandardSize);
    }


    return make_shared<BlockProposalFragment>(
        getBlockID(), getProposerIndex(), _decryptorIndex, _decryptionShares,
        _totalFragments, _index, fragmentData,  sp->size(), getHash().toHex());
#else
    fragmentData->push_back( '<' );
    if ( _index == _totalFragments ) {
        fragmentData->insert( fragmentData->begin() + 1, sp->begin() + startIndex, sp->end() );
    } else {
        fragmentData->insert( fragmentData->begin() + 1, sp->begin() + startIndex,
            sp->begin() + startIndex + fragmentStandardSize );
    }
    fragmentData->push_back( '>' );
    return make_shared< BlockProposalFragment >(
        getBlockID(), _totalFragments, _index, fragmentData, sp->size(), getHash().toHex() );
#endif
}

ptr<TransactionList> BlockProposal::deserializeTransactions(
    const ptr<BlockProposalHeader> &_header, const string &_headerString,
    const ptr<vector<uint8_t> > &_serializedBlock) {
    CHECK_ARGUMENT(_header);
    CHECK_ARGUMENT(_headerString != "");
    CHECK_ARGUMENT(_serializedBlock);

    auto headerSize = _headerString.size();

    ptr<TransactionList> list;
    try {
        list = TransactionList::deserialize(_header->getTransactionSizes(), _serializedBlock,
                                            headerSize + sizeof(headerSize), true);
        CHECK_STATE(list);
    } catch (...) {
        throw_with_nested(ParsingException(
            "Could not parse transactions after header. Header: \n" +
            BlockHeaderEncoding::toPrintable(_headerString) +
            " Transactions size:" + to_string(_serializedBlock->size()),
            __CLASS_NAME__));
    }

    return list;
}


string BlockProposal::extractHeader(const ptr<vector<uint8_t> > &_serializedBlock) {
    CHECK_ARGUMENT(_serializedBlock);

    uint64_t headerSize = 0;

    auto size = _serializedBlock->size();

    CHECK_ARGUMENT2(
        size >= sizeof( headerSize ) + 2, "Serialized block too small:" + to_string( size ));

    using boost::iostreams::array_source;
    using boost::iostreams::stream;

    array_source src((char *) _serializedBlock->data(), _serializedBlock->size());

    stream<array_source> in(src);

    in.read((char *) &headerSize, sizeof(headerSize)); /* Flawfinder: ignore */

    CHECK_STATE2(headerSize >= 2 && headerSize + sizeof( headerSize ) <= _serializedBlock->size(),
                 "Invalid header size" + to_string( headerSize ));


    CHECK_STATE(headerSize <= MAX_BUFFER_SIZE);

    CHECK_STATE(_serializedBlock->at( headerSize + sizeof( headerSize ) ) == '<');
    CHECK_STATE(_serializedBlock->back() == '>');

    string header(headerSize, ' ');

    in.read(header.data(), headerSize); /* Flawfinder: ignore */

    // also used for committed blocks, so the header may be binary
    CHECK_STATE(BlockHeaderEncoding::encodingOf(header) != HeaderEncoding::Unknown);

    return header;
}


ptr<BlockProposalHeader> BlockProposal::parseBlockHeader(const string_view &_header) {
    // proposals are always JSON
    auto js = BlockHeaderEncoding::parseJson(_header);

    return make_shared<BlockProposalHeader>(js);
}

u256 BlockProposal::getStateRoot() const {
    return stateRoot;
}

TimeStamp BlockProposal::getTimeStamp() const {
    return TimeStamp(getTimeStampS(), getTimeStampMs());
}


uint64_t BlockProposal::getCreationTime() const {
    return creationTime;
}


atomic<int64_t> BlockProposal::totalBlockProposalObjects(0);

uint64_t BlockProposal::getTotalObjects() {
    return totalBlockProposalObjects;
}

ptr<BlockProposal> BlockProposal::makeFromSerialized(schain_id _sChainId, node_id _proposerNodeId,
                                                     block_id _blockID,
#ifdef BITE
                                                        epoch_id _epochID,
#endif

                                                     schain_index _proposerIndex,
                                                     const ptr<TransactionList> &_transactions,
                                                     u256 _stateRoot, uint64_t _timeStamp, __uint32_t _timeStampMs,
                                                     const string &_signature,
                                                     const ptr<CryptoManager> &_cryptoManager) {
    return ptr<BlockProposal>(
        new BlockProposal(_sChainId, _proposerNodeId, _blockID,
#ifdef BITE
                          _epochID,
#endif
        _proposerIndex, _transactions,
                          _stateRoot, _timeStamp, _timeStampMs, _signature, _cryptoManager));
}

void BlockProposal::setCachedSerializedProposal(
    const ptr<vector<uint8_t> > &_cachedSerializedProposal) {
    cachedSerializedProposal = _cachedSerializedProposal;
}
