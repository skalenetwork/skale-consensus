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

    @file CommittedBlock.cpp
    @author Stan Kladko
    @date 2018
*/

#include <boost/iostreams/device/array.hpp>
#include "Log.h"
#include "SkaleCommon.h"
#include "crypto/DecryptedAESKeyList.h"
#include "crypto/CryptoManager.h"
#include "crypto/ThresholdSignature.h"
#include "chains/Schain.h"
#include "crypto/BLAKE3Hash.h"
#ifdef BITE
#include "bite/BiteManager.h"
#include "bite/BiteCommittedBlockSerializer.h"
#endif
#include "exceptions/ExitRequestedException.h"
#include "exceptions/InvalidStateException.h"
#include "exceptions/ParsingException.h"
#include "headers/BlockProposalHeader.h"
#include "headers/BlockHeaderEncoding.h"
#include "headers/CommittedBlockHeader.h"

#include "CommittedBlock.h"
#include "TransactionList.h"
#include "exceptions/InvalidSignatureException.h"


ptr<CommittedBlock> CommittedBlock::makeFromProposal(const ptr<BlockProposal> &_proposal,
                                                     const ptr<ThresholdSignature> &_thresholdSig,
#ifdef BITE
                                                     const ptr<ThresholdSignature> &_reencryptionThresholdSig,
#endif
                                                     ptr<ThresholdSignature> _daSig
#ifdef  BITE
                                                     , ptr<DecryptedAESKeyList> _aesKeyList,
                                                     DecryptedTransactions _decryptedTransactions

#endif
) {
    CHECK_ARGUMENT(_proposal);
    CHECK_ARGUMENT(_thresholdSig);
    CHECK_ARGUMENT(_daSig || _proposal->getProposerIndex() == 0)
#ifdef BITE
    CHECK_ARGUMENT(_aesKeyList);
#endif


    string daSig = "";

    if (_proposal->getProposerIndex() > 0) {
        daSig = _daSig->toString();
    }

#ifdef BITE
    std::optional<string> reencryptionThresholdSigOpt = _reencryptionThresholdSig ? 
        std::optional<string>(_reencryptionThresholdSig->toString()) : std::nullopt;
#endif

    return CommittedBlock::make(_proposal->getSchainID(), _proposal->getProposerNodeID(),
                                _proposal->getBlockID(),
#ifdef BITE
                                _proposal->getEpochID(),
#endif

                                _proposal->getProposerIndex(), _proposal->getTransactionList(),
                                _proposal->getStateRoot(), _proposal->getTimeStampS(), _proposal->getTimeStampMs(),
                                _proposal->getSignature(), _thresholdSig->toString(), 
#ifdef BITE
                                reencryptionThresholdSigOpt,
#endif
                                daSig
#ifdef  BITE
                                , _aesKeyList, _decryptedTransactions
#endif
    );
}

ptr<CommittedBlock> CommittedBlock::make(const schain_id _sChainId,
                                         const node_id _proposerNodeId, const block_id _blockId,
#ifdef BITE
                                         const epoch_id _epochId,
#endif
                                         schain_index _proposerIndex,
                                         const ptr<TransactionList> &_transactions, const u256 &_stateRoot,
                                         uint64_t _timeStamp,
                                         uint64_t _timeStampMs, const string &_signature, const string &_thresholdSig,
#ifdef BITE
                                         std::optional<string> _reencryptionThresholdSig,
#endif
                                         const string &_daSig
#ifdef  BITE
                                         , ptr<DecryptedAESKeyList> _aesKeyList,
                                         DecryptedTransactions _decryptedTransactions
#endif
) {
    CHECK_ARGUMENT(_transactions);
    CHECK_ARGUMENT(!_signature.empty());
    CHECK_ARGUMENT(!_thresholdSig.empty());

#ifdef BITE
    CHECK_ARGUMENT(_aesKeyList);
#endif


    return ptr<CommittedBlock>(new CommittedBlock(_sChainId, _proposerNodeId, _blockId,
#ifdef BITE
    _epochId,
#endif
    _proposerIndex,
    _transactions, _stateRoot, _timeStamp, _timeStampMs, _signature,
    _thresholdSig, 
#ifdef BITE
    _reencryptionThresholdSig,
#endif
    _daSig

#ifdef BITE
    , _aesKeyList,
    _decryptedTransactions
#endif

    ));
}


void CommittedBlock::serializedSanityCheck(const ptr<vector<uint8_t> > &_serializedBlock) {
#ifdef BITE
    return BiteCommittedBlockSerializer::serializedSanityCheck(_serializedBlock);
#endif
    CHECK_ARGUMENT(_serializedBlock);
    CHECK_ARGUMENT(BlockHeaderEncoding::encodingOfFirstByte( _serializedBlock->at( sizeof( uint64_t ) ) ) !=
                   HeaderEncoding::Unknown);
    CHECK_ARGUMENT(_serializedBlock->back() == '>');
};


ptr<CommittedBlock> CommittedBlock::createRandomSample(const ptr<CryptoManager> &_manager,
                                                       uint64_t _size, boost::random::mt19937 &_gen,
                                                       boost::random::uniform_int_distribution<> &_ubyte,
                                                       block_id _blockID) {
    auto list = TransactionList::createRandomSample(_size, _gen, _ubyte);

    static uint64_t MODERN_TIME = 1547640182;


    u256 stateRoot = (uint64_t) _blockID + 1;


    auto p = BlockProposal::makeFromSerialized(
        1, 1, _blockID,
#ifdef BITE
        0,
#endif
        1, list, stateRoot, MODERN_TIME + 1, 1, nullptr, _manager);


    return CommittedBlock::make(p->getSchainID(), p->getProposerNodeID(), p->getBlockID(),

#ifdef BITE
                                p->getEpochID(),
#endif

                                p->getProposerIndex(), p->getTransactionList(), p->getStateRoot(), p->getTimeStampS(),
                                p->getTimeStampMs(), p->getSignature(), "EMPTY",
#ifdef BITE
                                std::nullopt,
#endif
                                "EMPTY"
#ifdef BITE
                                , make_shared<DecryptedAESKeyList>(),
                                DecryptedTransactions()
#endif
        );
}


string CommittedBlock::getThresholdSig() const {
    CHECK_STATE(!thresholdSig.empty());
    return thresholdSig;
}

string CommittedBlock::getDaSig() const {
    return daSig;
}

bool CommittedBlock::isLegacy() {
    return daSig.empty();
}

ptr<CommittedBlock> CommittedBlock::deserialize(const ptr<vector<uint8_t> > &_serializedBlock,
                                                const ptr<CryptoManager> &_manager,
#ifdef BITE
                                                const ptr<BiteManager> &_biteManager,
#endif
                                                bool _verifySig ) {
#ifdef BITE
    return BiteCommittedBlockSerializer::deserialize(
        _serializedBlock, _manager, _biteManager, _verifySig );
#endif

    CHECK_ARGUMENT(_serializedBlock);
    CHECK_ARGUMENT(_manager);

    serializedSanityCheck(_serializedBlock);

    string headerStr = extractHeader(_serializedBlock);

    CHECK_STATE(!headerStr.empty());

    ptr<CommittedBlockHeader> blockHeader;

    try {
        blockHeader = CommittedBlock::parseBlockHeader(headerStr);
        CHECK_STATE(blockHeader);
    } catch (ExitRequestedException &) {
        throw;
    } catch (...) {
        throw_with_nested(ParsingException(
            "Could not parse committed block header: \n" +
            BlockHeaderEncoding::toPrintable(headerStr), __CLASS_NAME__));
    }


    ptr< TransactionList > list = nullptr;

    try {
        list = deserializeTransactions( blockHeader, headerStr, _serializedBlock );
    } catch ( ... ) {
        throw_with_nested(
            InvalidStateException( "Could not deserialize transactions", __CLASS_NAME__ ) );
    }

    CHECK_STATE( list );

    ptr< CommittedBlock > block = nullptr;

    try {
        block = CommittedBlock::make(blockHeader->getSchainID(), blockHeader->getProposerNodeId(),
                                     blockHeader->getBlockID(),
#ifdef BITE
                                     blockHeader->getEpochID(),
#endif
                                     blockHeader->getProposerIndex(), list,
                                     blockHeader->getStateRoot(), blockHeader->getTimeStamp(),
                                     blockHeader->getTimeStampMs(),
                                     blockHeader->getSignature(), blockHeader->getThresholdSig(),
#ifdef BITE
                                     blockHeader->getReencryptionThresholdSig(),
#endif
                                     blockHeader->getDaSig()
#ifdef BITE
                                     , make_shared<DecryptedAESKeyList>(), DecryptedTransactions()
#endif
            );
    } catch (...) {
        throw_with_nested(InvalidStateException("Could not make block", __CLASS_NAME__));
    }

    CHECK_STATE( block );

    auto schain = _manager->getSchain();
    block->setExpectedHeaderEncoding(
        schain ? schain->headerEncodingFor( blockHeader->getTimeStamp() ) : HeaderEncoding::Json );

    if ( !_verifySig ) {
        return block;
    }

    // now verify block proposer signature and block signature
    // default blocks are not ecdsa signed
    if ( ( blockHeader->getProposerIndex() != 0 ) ) {
        try {
            _manager->verifyProposalECDSA(
                block, blockHeader->getBlockHash(), blockHeader->getSignature() );
        } catch ( ... ) {
            CONS_LOG( err, "Block ECDSA signature did not verify in deserialization" );
            throw_with_nested( InvalidStateException( __FUNCTION__, __CLASS_NAME__ ) );
        }
    }

    try {
        block->verifyBlockSig( _manager );
    } catch ( ... ) {
        throw_with_nested( InvalidStateException( __FUNCTION__,
            __CLASS_NAME__ +
                string( " Block threshold signature did not verify in deserialization" ) ) );
    }

    try {
#ifndef BITE
        if ( !block->isLegacy() )
#endif
        block->verifyDaSig(_manager);
    } catch (...) {
        throw_with_nested(InvalidStateException(__FUNCTION__,
                                                __CLASS_NAME__ + string(
                                                    " Block da signature did not verify in deserialization")));
    }

    return block;
}

ptr<CommittedBlockHeader> CommittedBlock::parseBlockHeader(const string_view &_header) {
    return BlockHeaderEncoding::parseCommitted(_header);
}


CommittedBlock::CommittedBlock(const schain_id &_schainId, const node_id &_proposerNodeId,
                               const block_id &_blockId,
#ifdef BITE
    const epoch_id& _epochID,
#endif
                               const schain_index &_proposerIndex,
                               const ptr<TransactionList> &_transactions, const u256 &stateRoot, uint64_t timeStamp,
                               __uint32_t timeStampMs, const string &_signature, const string &_thresholdSig,
#ifdef BITE
                                std::optional<string> _reencryptionThresholdSig,
#endif
                               const string &_daSig
#ifdef  BITE
                               , ptr<DecryptedAESKeyList> _aesKeyList, DecryptedTransactions _decryptedTransactions
#endif
)
    : BlockProposal(_schainId, _proposerNodeId, _blockId,
#ifdef BITE
    _epochID,
#endif
    _proposerIndex, _transactions, stateRoot,
                    timeStamp, timeStampMs, _signature, nullptr) {
    CHECK_ARGUMENT(_transactions);
    CHECK_ARGUMENT(!_signature.empty());
    CHECK_ARGUMENT(!_thresholdSig.empty());
#ifdef BITE
    CHECK_ARGUMENT(_aesKeyList);
#endif

    this->thresholdSig = _thresholdSig;
    this->daSig = _daSig;
#ifdef BITE
    this->decryptedAesKeyList = _aesKeyList;
    this->decryptedTransactions = _decryptedTransactions;
    this->reencryptionThresholdSig = _reencryptionThresholdSig;
#endif // BITE
}


ptr<vector<uint8_t> > CommittedBlock::serialize() {
    LOCK(m)

    if (cachedSerializedBlock)
        return cachedSerializedBlock;

    string header = serializeHeader();

#ifdef BITE
    CHECK_STATE(transactionList);
    CHECK_STATE(decryptedAesKeyList);
    cachedSerializedBlock = BiteCommittedBlockSerializer::serializeTransactionsAndCompleteSerialization(
        header, *transactionList, *decryptedAesKeyList);
#else
    cachedSerializedBlock = joinHeaderAndTransactions(header);
#endif

    CHECK_STATE(cachedSerializedBlock);

    return cachedSerializedBlock;
}

string CommittedBlock::serializeHeader() {
    CommittedBlockHeader header( *this );

    if ( expectedHeaderEncoding == HeaderEncoding::BinaryV1 ) {
        auto binary = BlockHeaderEncoding::encodeBinary( header );
        if ( binary ) {
            return string( binary->begin(), binary->end() );
        }

        // No binary form: a signature came in an unusual text format, or the header
        // is over the limits of the layout. Expected only for mock signatures.
        CONS_LOG( warn, "Block " + to_string( ( uint64_t ) getBlockID() ) + " from proposer " +
                            to_string( ( uint64_t ) getProposerIndex() ) +
                            " has no binary header form, written with a JSON header" );
    }

    return header.serializeToString();
}

void CommittedBlock::setExpectedHeaderEncoding( HeaderEncoding _encoding ) {
    CHECK_ARGUMENT( _encoding != HeaderEncoding::Unknown );
    LOCK(m)
    expectedHeaderEncoding = _encoding;
}

void CommittedBlock::verifyBlockSig(ptr<CryptoManager> _cryptoManager) {
    CHECK_STATE(_cryptoManager)

    auto sig = getThresholdSig();

    auto hash = BLAKE3Hash::getConsensusHash(
        (uint64_t) getProposerIndex(), (uint64_t) getBlockID(), (uint64_t) getSchainID());
    try {
        _cryptoManager->verifyBlockSig(sig, getBlockID(), hash, getTimeStamp());
    } catch (InvalidSignatureException &) {
        throw_with_nested(
            InvalidStateException("Could not verify block BLS sig:", __CLASS_NAME__));
    }
}

void CommittedBlock::verifyDaSig(ptr<CryptoManager> _cryptoManager) {
    CHECK_STATE(_cryptoManager)

    // a default block has a zero proposer index and no DA sig
    if (this->getProposerIndex() == 0)
        return;

    auto sig = getDaSig();

    auto hash = getHash();

    try {
        _cryptoManager->verifyDAProofThresholdSig( hash, sig, getBlockID(), getTimeStampS() );
    } catch ( InvalidSignatureException& ) {
        throw_with_nested(
            InvalidStateException( "Could not verify block DA sig:", __CLASS_NAME__ ) );
    }
}

#ifdef BITE
DecryptedTransactions CommittedBlock::getDecryptedTransactions() const {
    return decryptedTransactions;
}

ptr< DecryptedRegularTxsMap > CommittedBlock::getDecryptedRegularTxFields() const {
    return decryptedTransactions.regularTxsMap;
}

ptr< DecryptedCTXTxsMap > CommittedBlock::getDecryptedCTXArgs() const {
    return decryptedTransactions.ctxTxsMap;
}

std::optional<string> CommittedBlock::getReencryptionThresholdSig() const {
    return reencryptionThresholdSig;
}
#endif // BITE

void CommittedBlock::setCachedSerializedBlock(
    const ptr<vector<uint8_t> > &cachedSerializedBlock) {
    CommittedBlock::cachedSerializedBlock = cachedSerializedBlock;
}
