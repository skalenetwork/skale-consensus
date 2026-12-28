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

    @file CommittedBlock.h
    @author Stan Kladko
    @date 2018
*/

#pragma once

#define BOOST_PENDING_INTEGER_LOG2_HPP
#include <boost/integer/integer_log2.hpp>
#include <boost/random/mersenne_twister.hpp>
#include <boost/random/uniform_int_distribution.hpp>

#ifdef BITE
class BiteManager;
#endif


#include "BlockProposal.h"
#include "headers/HeaderEncoding.h"

class Schain;
class BlockProposalHeader;
class ThresholdSignature;
class CommittedBlockHeader;
class DecryptedAESKeyList;

class BlockProposalFragment;

class CommittedBlock : public BlockProposal {

#ifdef BITE
    // only available after bite2 patch
    std::optional<string> reencryptionThresholdSig;
#endif
    string thresholdSig;
    string daSig;
#ifdef BITE
    ptr<DecryptedAESKeyList> decryptedAesKeyList = nullptr;
    DecryptedTransactions decryptedTransactions;

public:
    DecryptedTransactions getDecryptedTransactions() const;
    [[nodiscard]] ptr< DecryptedRegularTxsMap > getDecryptedRegularTxFields() const;

    [[nodiscard]] ptr< DecryptedCTXTxsMap > getDecryptedCTXArgs() const;

    std::optional<string> getReencryptionThresholdSig() const;

#endif


private:
    ptr< vector< uint8_t > > cachedSerializedBlock = nullptr;

    // The header encoding serialize() writes, from Schain::headerEncodingFor().
    // A header that has no binary form is still written as JSON.
    HeaderEncoding expectedHeaderEncoding = HeaderEncoding::Json;

    // the header bytes serialize() writes
    string serializeHeader();

public:
    void setCachedSerializedBlock( const ptr< vector< uint8_t > >& cachedSerializedBlock );

    // Has no effect once the block has its serialized bytes: after serialize(),
    // or if it kept the bytes it was received in.
    void setExpectedHeaderEncoding( HeaderEncoding _encoding );

private:
    // tsafe

    bool isLegacy();

protected:

    CommittedBlock( const schain_id& _schainId, const node_id& _proposerNodeId,
        const block_id& _blockId,
#ifdef BITE
    const epoch_id& _epochID,
#endif
        const schain_index& _proposerIndex,
        const ptr< TransactionList >& _transactions, const u256& _stateRoot, uint64_t _timeStamp,
        __uint32_t _timeStampMs, const string& _signature, const string& _thresholdSig,
#ifdef BITE
        std::optional<string> _reencryptionThresholdSig,
#endif
        const string& _daSig
#ifdef  BITE
, ptr< DecryptedAESKeyList > _aesKeyList, DecryptedTransactions _decryptedTransactions
#endif
        );

public:

    static ptr< CommittedBlockHeader > parseBlockHeader( const string_view& _header );

    [[nodiscard]] string getThresholdSig() const;

    [[nodiscard]] string getDaSig() const;


    static ptr< CommittedBlock > makeFromProposal( const ptr< BlockProposal >& _proposal,
        const ptr< ThresholdSignature >& _thresholdSig, 
#ifdef BITE
        const ptr< ThresholdSignature >& _reencryptionThresholdSig,
#endif
        ptr< ThresholdSignature > _daSig
#ifdef  BITE
    , ptr< DecryptedAESKeyList > _aesKeyList, DecryptedTransactions _decryptedTransactions
#endif
        );

    static ptr< CommittedBlock > make( schain_id _sChainId, node_id _proposerNodeId,
        block_id _blockId,
#ifdef BITE
        epoch_id _epochID,
#endif
        schain_index _proposerIndex, const ptr< TransactionList >& _transactions,
        const u256& _stateRoot, uint64_t _timeStamp, uint64_t _timeStampMs,
        const string& _signature, const string& _thresholdSig, 
#ifdef BITE
        std::optional<string> _reencryptionThresholdSig, // may be empty
#endif
        const string& _daSig
#ifdef  BITE
    , ptr< DecryptedAESKeyList > _aesKeyList, DecryptedTransactions _decryptedTransactions
#endif
        );


    static ptr< CommittedBlock > deserialize( const ptr< vector< uint8_t > >& _serializedBlock,
        const ptr< CryptoManager >& _manager,
#ifdef BITE
                                                const ptr<BiteManager> &_biteManager,
#endif
        bool _verifySig );


    static ptr< CommittedBlock > createRandomSample( const ptr< CryptoManager >& _manager,
        uint64_t _size, boost::random::mt19937& _gen,
        boost::random::uniform_int_distribution<>& _ubyte, block_id _blockID = block_id( 1 ) );

    static void serializedSanityCheck( const ptr< vector< uint8_t > >& _serializedBlock );

    ptr< vector< uint8_t > > serialize();


    void verifyBlockSig( ptr< CryptoManager > _cryptoManager );

    void verifyDaSig( ptr< CryptoManager > _cryptoManager );
};