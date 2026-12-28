#pragma once

#include <string_view>

class DecryptedAESKeyList;

#include "datastructures/CommittedBlock.h"

class BiteCommittedBlockSerializer {

public:

    // _header: the header bytes, JSON or binary (see BlockHeaderEncoding)
    static ptr< std::vector< uint8_t > > serializeTransactionsAndCompleteSerialization(
        std::string_view _header, const TransactionList& transactionList,
        const DecryptedAESKeyList& _decryptedAesKeyList );

    static ptr< CommittedBlock > deserialize(const ptr< vector< uint8_t > >& _serializedBlock,
                                             const ptr< CryptoManager >& _cryptoManager, ptr<BiteManager> _biteManager, bool _verifySig);

    static void serializedSanityCheck( const ptr< vector< uint8_t > >& _serializedBlock );
};
