#include <boost/endian/conversion.hpp>
#include <boost/endian/arithmetic.hpp>


#include "SkaleCommon.h"
#include "Log.h"
#include <crypto/EncryptedAESKey.h>

#include "bite/BiteCiphertext.h"
#include "bite/BiteCodec.h"
#include "rlp/RLPStream.h"
#include "rlp/RLP.h"

/// Minimum size of BITE field excluding the ciphertext from libBLS
/// which includes both the key + ciphered data
const auto BITE_MIN_DATA_LEN = BITE_EPOCH_ID_LEN + ADDRESS_SIZE;
const auto KEY_COUNT_BYTE_OFFSET = 1;
/// Header byte: encryption version in the upper 6 bits, number of keys in the lower 2
const uint8_t VERSION_SHIFT_BITS = 2;
const uint8_t KEY_COUNT_MASK = 0x03;


BiteCiphertext::BiteCiphertext(const std::shared_ptr<std::vector<uint8_t> > &_data, epoch_id _currentEpochId,
                               bool _isCTXArgument) {
    CHECK_STATE(_data);

    // get epoch and ciphered data from RLP-encoded payload
    BiteCodec::EpochedBiteData parsedData = BiteCodec::decodeEpochedBiteData( *_data );

    uint64_t epochIdCandidate = parsedData.epochId;
    auto encryptedBITEDataBytes = parsedData.keyPlusEncryptedData;

    // parse keyPlusEncryptedData
    CHECK_STATE2( encryptedBITEDataBytes->size() > BITE_ENCRYPTED_AES_KEY_LEN,
                  "Incorrectly formatted BITE data: Encrypted data size is not at least " +
                  to_string(BITE_ENCRYPTED_AES_KEY_LEN) + " bytes, found: " +
                  to_string(encryptedBITEDataBytes->size()));
                  
    // first byte holds the encryption version and the number of encrypted AES keys in payload.
    // Whether the version can be used in a block depends on the timestamp of the block, and the
    // parsed ciphertext is cached and shared between blocks, so BiteEngine checks it on each use.
    uint8_t header = encryptedBITEDataBytes->at(0);
    uint8_t rawVersion = header >> VERSION_SHIFT_BITS;
    uint8_t numEncryptedAESKeys = header & KEY_COUNT_MASK;
    CHECK_STATE2( rawVersion <= static_cast<uint8_t>(libBLS::TEVersion::V1) &&
                  (numEncryptedAESKeys == 1 || numEncryptedAESKeys == 2),
                  "Incorrectly formatted BITE data: unsupported ciphertext header " +
                  to_string(header));
    // if 2 encrypted AES keys are submitted
    if ( numEncryptedAESKeys == 1 ) {
        // set epochId
        epoch = epochIdCandidate;
        // set encrypted data and AES key
        keyPlusEncryptedData = encryptedBITEDataBytes;
        auto keyVec = std::array<uint8_t, BITE_ENCRYPTED_AES_KEY_LEN>();
        // first byte stands for the number of keys in payload - skip it when parsing manually
        std::copy_n(keyPlusEncryptedData->begin() + KEY_COUNT_BYTE_OFFSET,
                    BITE_ENCRYPTED_AES_KEY_LEN, keyVec.begin());
        encryptedAESKey = EncryptedAESKey(keyVec, static_cast<libBLS::TEVersion>(rawVersion));
    } else {
        // if encryptedBITEData contains AES key encrypted with 2 BLS keys
        // need to determine which one was used to encrypt the original message based on epochId
        // AES key encrypted with wrong BLS key will not be added to keyPlusEncryptedData
        // do not validate inputs
        bool toValidate = false;
        libBLS::Ciphertext encryptedBITEData = libBLS::Ciphertext::fromBytes(
                    *encryptedBITEDataBytes, toValidate );
        size_t keyIndexToKeep;
        if ( epochIdCandidate != _currentEpochId  ) {
            // set epochId
            epoch = epochIdCandidate + 1;
            // set target encrypted AES key
            keyIndexToKeep = 1;
        } else {
            // set epochId
            epoch = epochIdCandidate;
            // set target encrypted AES key
            keyIndexToKeep = 0;
        }
        // set encrypted data and AES key
        encryptedBITEData.keepKey( keyIndexToKeep );
        keyPlusEncryptedData = make_shared<vector<uint8_t>>( encryptedBITEData.toBytes() );
        encryptedAESKey.emplace(encryptedBITEData.getTargetKey().toBytes(), encryptedBITEData.getVersion());
    }
    
    staleEpoch = (uint64_t) _currentEpochId != epoch;
    CHECK_STATE2(!staleEpoch || _isCTXArgument, "Incorrectly formatted BITE transaction: wrong epochId");

    CHECK_STATE2(keyPlusEncryptedData->size() >= BITE_ENCRYPTED_AES_KEY_LEN,
            "Incorrectly formatted BITE transaction: Encrypted data size is not at least " +
                 to_string(BITE_ENCRYPTED_AES_KEY_LEN) + " bytes, found: " +
                 to_string(keyPlusEncryptedData->size()));

    serializedData = _data;
}

EncryptedAESKey &BiteCiphertext::getEncryptedAESKey() {
    return encryptedAESKey.value();
}
const shared_ptr< EncryptedData >& BiteCiphertext::getKeyPlusEncryptedData() const {
    return keyPlusEncryptedData;
}

uint64_t BiteCiphertext::getEpoch() {
    return epoch;
}

libBLS::TEVersion BiteCiphertext::getVersion() const {
    return encryptedAESKey.value().getVersion();
}

bool BiteCiphertext::isStaleEpoch() const {
    return staleEpoch;
}

ptr<vector<uint8_t> > &BiteCiphertext::getSerializedData() {
    return serializedData;
}
