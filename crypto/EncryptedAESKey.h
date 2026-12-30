#pragma once

#include <memory>
#include <array>
#include <cstdint>
#include "datastructures/SmallVector.h"
#include "bite/Constants.h"
#include "libBLS/threshold_encryption/TEVersion.h"

using namespace std;

class EncryptedAESKey {
   array< uint8_t, BITE_ENCRYPTED_AES_KEY_LEN> regularTxKey;
   // from the header of the ciphertext the key was taken from, the key bytes do not contain it
   libBLS::TEVersion version;

public:
   EncryptedAESKey(array<uint8_t, BITE_ENCRYPTED_AES_KEY_LEN> key, libBLS::TEVersion _version);

   [[nodiscard]] array<uint8_t, BITE_ENCRYPTED_AES_KEY_LEN> data() const {
      return regularTxKey;
   }

   [[nodiscard]] libBLS::TEVersion getVersion() const {
      return version;
   }

   [[nodiscard]] shared_ptr<string> toHex() const;
};

using EncryptedAESKeys = small_vector< EncryptedAESKey >;