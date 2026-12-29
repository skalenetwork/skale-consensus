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

    @file TransactionList.cpp
    @author Stan Kladko
    @date 2018
*/

#include "SkaleCommon.h"
#include "Log.h"
#include "Agent.h"

#include "exceptions/InvalidArgumentException.h"
#include "exceptions/ParsingException.h"

#include "Transaction.h"
#include "TransactionList.h"
#ifdef BITE
#include "bite/BiteManager.h"
#include "bite/BiteEngine.h"
#include "chains/Schain.h"
#endif

TransactionList::TransactionList( const ptr< vector< ptr< Transaction > > >& _transactions ) {
    CHECK_ARGUMENT( _transactions );

    totalObjects++;

    transactions = _transactions;
}


TransactionList::TransactionList( const ptr< vector< uint64_t > >& _transactionSizes,
    const ptr< vector< uint8_t > >& _serializedTransactions, uint32_t _offset,
    bool _checkPartialHash ) {
    CHECK_ARGUMENT( _transactionSizes );
    CHECK_ARGUMENT( _serializedTransactions );

    CHECK_ARGUMENT( _serializedTransactions->at( _offset ) == '<' );
    CHECK_ARGUMENT( _serializedTransactions->at( _serializedTransactions->size() - 1 ) == '>' );

    totalObjects++;

    if ( _transactionSizes->size() == 0 ) {
        if ( ( _serializedTransactions->size() - _offset ) != 2 ) {
            BOOST_THROW_EXCEPTION( InvalidArgumentException(
                "Size not equal to 2:" + to_string( _serializedTransactions->size() ),
                __CLASS_NAME__ ) );
        }

        transactions = make_shared< vector< ptr< Transaction > > >();
        return;
    }

    for ( auto&& size : *_transactionSizes ) {
        CHECK_ARGUMENT( size > 0 );
    }

    if ( _checkPartialHash ) {
        CHECK_ARGUMENT( _serializedTransactions->size() - _offset > PARTIAL_HASH_LEN + 2 );
    } else {
        CHECK_ARGUMENT( _serializedTransactions->size() - _offset > 2 );
    }

    size_t index = _offset + 1;

    transactions = make_shared< vector< ptr< Transaction > > >();
    transactions->reserve( _transactionSizes->size() );

    for ( auto&& size : *_transactionSizes ) {
        CHECK_ARGUMENT( size > 0 );

        try {
            auto transaction =
                Transaction::deserialize( _serializedTransactions, index, size, _checkPartialHash );
            CHECK_STATE( transaction );
            transactions->push_back( transaction );
        } catch ( ... ) {
            throw_with_nested( ParsingException(
                "Could not parse transaction:" + to_string( index ) + ":size:" + to_string( size ) +
                    ":" + to_string( _checkPartialHash ),
                __CLASS_NAME__ ) );
        }

        index += size;
    }
};


ptr< vector< ptr< Transaction > > > TransactionList::getItems() const {
    CHECK_STATE( transactions );
    return transactions;
}

ptr< vector< uint8_t > > TransactionList::serialize( bool _writeTxPartialHash ) {
    LOCK( serializedTransactionsLock );

    if ( serializedTransactions )
        return serializedTransactions;

    size_t totalSize = 0;

    for ( auto&& transaction : *transactions ) {
        totalSize += transaction->getSerializedSize( true );
    }

    serializedTransactions = make_shared< vector< uint8_t > >();

    serializedTransactions->reserve( totalSize + 2 );

    serializedTransactions->push_back( '<' );

    for ( auto&& transaction : *transactions ) {
        transaction->serializeInto( serializedTransactions, _writeTxPartialHash );
    }

    serializedTransactions->push_back( '>' );

    return serializedTransactions;
}

TransactionList::~TransactionList() {
    totalObjects--;
}


atomic< int64_t > TransactionList::totalObjects( 0 );

size_t TransactionList::size() const {
    CHECK_STATE( transactions );
    return transactions->size();
}


ptr< ConsensusExtFace::Transactions > TransactionList::createTransactionVector(
#ifdef BITE
    ptr< BiteManager> biteManager
#endif
) {
    LOCK( m )

    auto tv = make_shared< ConsensusExtFace::Transactions >();

    CHECK_STATE( transactions );

    // Assume no regular txs by default; only process regular txs if a non-CAT is found
    size_t startRegularTxsIdx = transactions->size();

#ifdef BITE
    // TODO - refactor to simply call biteManager->parseBITETransactions
    if (biteManager) {
        auto epochId = biteManager->getSchain()->getNode()->getCurrentEpochId();
        bool isBite2PatchEnabled = biteManager->getSchain()->bite2Patch(
                    biteManager->getSchain()->getLastCommittedBlockTimeStamp().getS() );
        // the block is already committed, so its encryption versions were checked with its proposal.
        // Here the arguments only tell which transactions are CTXs
        const bool acceptEncryptionV1 = true;
        for (size_t i = 0; i < transactions->size(); i++) {
            auto tx = transactions->at(i);
            if (isBite2PatchEnabled &&
                BiteEngine::tryGetEncryptedCTXArgs(tx, epochId, acceptEncryptionV1)) {
                tv->pushBackCTX(*(tx->getData()));
            }
            else {
                // first regular tx found
                startRegularTxsIdx = i;
                break;
            }
        }
    } else {
        // No biteManager means all txs are regular
        startRegularTxsIdx = 0;
    }
#else
    // No BITE2 means all txs are regular
    startRegularTxsIdx = 0;
#endif

    for (size_t i = startRegularTxsIdx; i < transactions->size(); i++) {
        auto tx = transactions->at(i);
        tv->pushBackRegular(*(tx->getData()));
    }

    return tv;
}

ptr< TransactionList > TransactionList::deserialize(
    const ptr< vector< uint64_t > >& _transactionSizes,
    const ptr< vector< uint8_t > >& _serializedTransactions, uint32_t _offset,
    bool _writePartialHash ) {
    CHECK_ARGUMENT( _transactionSizes );
    CHECK_ARGUMENT( _serializedTransactions );

    return ptr< TransactionList >( new TransactionList(
        _transactionSizes, _serializedTransactions, _offset, _writePartialHash ) );
}
ptr< vector< uint64_t > > TransactionList::createTransactionSizesVector( bool _writePartialHash ) {
    LOCK( m )

    auto ret = make_shared< vector< uint64_t > >();

    CHECK_STATE( transactions );

    for ( auto&& t : *transactions ) {
        auto x = ( t->getSerializedSize( _writePartialHash ) );
        CHECK_STATE( x > 0 );
        ret->push_back( x );
    }

    for ( auto&& size : *ret ) {
        CHECK_STATE( size > 0 );
    }

    return ret;
}

ptr< TransactionList > TransactionList::createRandomSample( uint64_t _size,
    boost::random::mt19937& _gen, boost::random::uniform_int_distribution<>& _ubyte ) {
    auto sample = make_shared< vector< ptr< Transaction > > >();

    for ( uint32_t j = 0; j < _size; j++ ) {
        auto trx = Transaction::createRandomSample( _size, _gen, _ubyte );
        sample->push_back( trx );
    }

    auto result = make_shared< TransactionList >( sample );


    return result;
}

uint64_t TransactionList::hashCount() {
    return transactions->size();
}

BLAKE3Hash TransactionList::getHash( uint64_t _index ) {
    return transactions->at( _index )->getHash();
};
