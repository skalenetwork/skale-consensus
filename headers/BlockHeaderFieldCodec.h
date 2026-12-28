/*
    Copyright (C) 2026-Present SKALE Labs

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

    @file BlockHeaderFieldCodec.h
*/

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using HashBytes = std::array< uint8_t, 32 >;
using Ed25519PublicKeyBytes = std::array< uint8_t, 32 >;
using Ed25519SignatureBytes = std::array< uint8_t, 64 >;
// unsigned 256-bit number, big-endian
using Uint256Bytes = std::array< uint8_t, 32 >;
using StateRootBytes = Uint256Bytes;

// secp256k1 signature as sgxwallet returns it: recovery id and two 256-bit numbers.
struct EcdsaSignatureBytes {
    uint8_t v = 0;
    Uint256Bytes r{};
    Uint256Bytes s{};

    bool operator==( const EcdsaSignatureBytes& ) const = default;
};

// BN254 threshold signature: the G1 point and the two-part hint libBLS keeps with it.
struct BlsSignatureBytes {
    Uint256Bytes x{};
    Uint256Bytes y{};
    Uint256Bytes hintValue{};
    uint64_t hintCounter = 0;

    bool operator==( const BlsSignatureBytes& ) const = default;
};

// One node's share of the data-availability proof.
struct DaSigShareBytes {
    uint64_t signerIndex = 0;
    // Ed25519 signature of the block hash, made with the session key
    Ed25519SignatureBytes sessionSignature{};
    Ed25519PublicKeyBytes sessionPublicKey{};
    // the node's ECDSA signature that certifies the session key
    EcdsaSignatureBytes sessionKeySignature;

    bool operator==( const DaSigShareBytes& ) const = default;
};

// Converts block header fields between text (in the header classes) and bytes
// (in the binary layouts).
//
// Text to bytes: returns nullopt unless the bytes give back exactly the same text.
// The text must not change, because some of it is hashed later: block randoms come
// from signature texts, and nodes sign the text of their session key.
//
// Bytes to text: always works, and the text gives the same bytes back. Only an empty
// list of DA shares does not: its text is empty, and textToDaSignature rejects that.
class BlockHeaderFieldCodec {
public:
    // Block hash. Text: 64 lowercase hex digits.
    // Written by BLAKE3Hash::toHex.
    static std::optional< HashBytes > hexToHash( std::string_view _hex );
    static std::string hashToHex( const HashBytes& _hash );

    // State root. Text: a decimal number without leading zeros.
    // Written by u256::str.
    static std::optional< StateRootBytes > decimalToStateRoot( std::string_view _decimal );
    static std::string stateRootToDecimal( const StateRootBytes& _stateRoot );

    // ECDSA signature. Text: "v:r:s". v is decimal, r and s are hex without
    // leading zeros. Written by CryptoManager::sgxSignECDSA.
    static std::optional< EcdsaSignatureBytes > textToEcdsaSignature( std::string_view _text );
    static std::string ecdsaSignatureToText( const EcdsaSignatureBytes& _signature );

    // BLS signature. Text: "x:y:hintValue:hintCounter", all decimal without
    // leading zeros. Written by BLSSignature::toString. The counter must fit into
    // 64 bits; libBLS starts it at zero and counts up.
    static std::optional< BlsSignatureBytes > textToBlsSignature( std::string_view _text );
    static std::string blsSignatureToText( const BlsSignatureBytes& _signature );

    // One node's share of the DA signature. Its text has four parts, separated by ';':
    //   1. the index of the node that signed
    //   2. its signature of the block hash, made with a session key (base64)
    //   3. the public session key (PEM)
    //   4. the node's ECDSA signature of the block ID and that session key ("v:r:s")
    // Written by CryptoManager::signDAProofSigShare.
    static std::optional< DaSigShareBytes > textToDaSigShare( std::string_view _text );
    static std::string daSigShareToText( const DaSigShareBytes& _share );

    // The whole DA signature. Text: the shares above, joined by '*'.
    // Written by ConsensusEdDSASigShareSet::mergeSignature.
    static std::optional< std::vector< DaSigShareBytes > > textToDaSignature(
        std::string_view _text );
    static std::string daSignatureToText( const std::vector< DaSigShareBytes >& _shares );

    // Public session key (Ed25519). Text: PEM, as OpenSSL's PEM_write_bio_PUBKEY
    // writes it.
    static std::optional< Ed25519PublicKeyBytes > pemToEd25519PublicKey( std::string_view _pem );
    static std::string ed25519PublicKeyToPem( const Ed25519PublicKeyBytes& _publicKey );
};
