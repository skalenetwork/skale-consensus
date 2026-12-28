// Text values in the exact shapes consensus writes into block headers, shared
// by the block header codec tests.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "thirdparty/json.hpp"

namespace block_header_test_vectors {

// a real Ed25519 public key written by `openssl pkey -pubout`
inline const std::string SESSION_KEY_PEM =
    "-----BEGIN PUBLIC KEY-----\n"
    "MCowBQYDK2VwAyEAyOcESKPc4fVjsa+34maI4BQRdxA9pPDfkqrP5RxApLo=\n"
    "-----END PUBLIC KEY-----\n";
inline const std::array< uint8_t, 32 > SESSION_KEY = { 0xc8, 0xe7, 0x04, 0x48, 0xa3, 0xdc, 0xe1,
    0xf5, 0x63, 0xb1, 0xaf, 0xb7, 0xe2, 0x66, 0x88, 0xe0, 0x14, 0x11, 0x77, 0x10, 0x3d, 0xa4, 0xf0,
    0xdf, 0x92, 0xaa, 0xcf, 0xe5, 0x1c, 0x40, 0xa4, 0xba };

// base64 of the bytes 0x00..0x3f
inline const std::string SESSION_SIGNATURE_BASE64 =
    "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0+Pw==";

// r starts with a zero nibble, as about one signature in sixteen does
inline const std::string ECDSA_SIGNATURE =
    "1:102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20:"
    "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100";

inline const std::string BLS_SIGNATURE =
    "455867356320691211509944977504407603390036387149619137164185182714736811808:255:256:1";

inline const std::string UINT256_MAX_DECIMAL =
    "115792089237316195423570985008687907853269984665640564039457584007913129639935";
inline const std::string UINT256_OVERFLOW_DECIMAL =
    "115792089237316195423570985008687907853269984665640564039457584007913129639936";

inline std::string daSigShareText( const std::string& _signerIndex ) {
    return _signerIndex + ";" + SESSION_SIGNATURE_BASE64 + ";" + SESSION_KEY_PEM + ";" +
           ECDSA_SIGNATURE;
}

// a DA signature as ConsensusEdDSASigShareSet::mergeSignature builds it
inline std::string daSignatureText( size_t _shareCount ) {
    std::string text;
    for ( size_t i = 1; i <= _shareCount; i++ ) {
        if ( i > 1 )
            text += "*";
        text += daSigShareText( std::to_string( i ) );
    }
    return text;
}

inline const std::string BLOCK_HASH_HEX =
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";

// the JSON object of a proposal header, as BlockProposalHeader::addFields fills it
inline nlohmann::json proposalHeaderJson() {
    return nlohmann::json{ { "type", "Blck" }, { "schainID", 4660334455667788ULL },
        { "proposerIndex", 3U }, { "proposerNodeID", 127U }, { "blockID", 12345678U },
        { "hash", BLOCK_HASH_HEX }, { "sig", ECDSA_SIGNATURE },
        { "sizes", std::vector< uint64_t >{ 110, 255, 256, 70000 } }, { "timeStamp", 1797609600U },
        { "timeStampMs", 123U }, { "sr", UINT256_MAX_DECIMAL } };
}

// a committed block header of a 16-node chain: 11 DA shares
inline nlohmann::json committedHeaderJson() {
    nlohmann::json header = proposalHeaderJson();
    header["thrSig"] = BLS_SIGNATURE;
    header["daSig"] = daSignatureText( 11 );
    return header;
}

// committedHeaderJson() with only the fields a header of this build must have
inline nlohmann::json committedHeaderJsonWithRequiredFieldsOnly() {
    nlohmann::json header = committedHeaderJson();
    header.erase( "daSig" );
#ifdef BITE
    header["epochID"] = 0U;
#endif
    return header;
}

// committedHeaderJson() with every field a header of this build can have
inline nlohmann::json fullCommittedHeaderJson() {
    nlohmann::json header = committedHeaderJson();
#ifdef BITE
    header["epochID"] = 42U;
    header["reencryptionThrSig"] = "7:8:9:0";
#endif
    return header;
}

}  // namespace block_header_test_vectors
