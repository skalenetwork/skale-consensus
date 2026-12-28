// The other header tests use hand-made text values. These feed the output of
// the real signing code through the text-to-bytes conversion. If a signer ever
// writes its text differently, headers would quietly stay in JSON; these tests
// fail instead.

#include "SkaleCommon.h"
#include "Log.h"

#include "crypto/OpenSSLEdDSAKey.h"
#include "headers/BlockHeaderFieldCodec.h"
#include "libBLS/bls/BLSPrivateKeyShare.h"
#include "libBLS/bls/BLSSigShareSet.h"
#include "libBLS/bls/BLSSignature.h"
#include "libBLS/tools/utils.h"
#include "thirdparty/catch.hpp"

#include "BlockHeaderTestVectors.h"

#include <array>
#include <string>

using namespace block_header_test_vectors;

namespace {

std::array< uint8_t, 32 > hashOfRound( uint8_t _round ) {
    std::array< uint8_t, 32 > hash{};
    hash.fill( _round );
    hash[0] = 0xAB;
    return hash;
}

}  // namespace

CATCH_TEST_CASE( "Session keys and signatures made by OpenSSL have a binary form",
    "[unit][datastructures][block-header-codec][real-signers]" ) {
    for ( uint8_t round = 0; round < 50; round++ ) {
        auto sessionKey = OpenSSLEdDSAKey::generateKey();
        auto hash = hashOfRound( round );

        std::string publicKeyPem = sessionKey->serializePubKey();
        std::string sessionSignature =
            sessionKey->sign( reinterpret_cast< const char* >( hash.data() ) );
        // as CryptoManager::signDAProofSigShare joins them
        std::string share = std::to_string( round + 1 ) + ";" + sessionSignature + ";" +
                            publicKeyPem + ";" + ECDSA_SIGNATURE;

        CATCH_INFO( "public key " << publicKeyPem << " signature " << sessionSignature );
        CATCH_REQUIRE( BlockHeaderFieldCodec::pemToEd25519PublicKey( publicKeyPem ).has_value() );
        auto shareBytes = BlockHeaderFieldCodec::textToDaSigShare( share );
        CATCH_REQUIRE( shareBytes.has_value() );
        CATCH_REQUIRE( BlockHeaderFieldCodec::daSigShareToText( *shareBytes ) == share );
    }
}

CATCH_TEST_CASE( "Threshold signatures made by libBLS have a binary form",
    "[unit][datastructures][block-header-codec][real-signers]" ) {
    const size_t requiredSigners = 3;
    const size_t totalSigners = 4;
    // nothing else in a run of only this test has set up the curve yet
    libBLS::ThresholdUtils::initCurve();
    auto keys =
        libBLS::BLSPrivateKeyShare::generateSampleKeys( requiredSigners, totalSigners ).first;

    for ( uint8_t round = 0; round < 20; round++ ) {
        auto hash = hashOfRound( round );
        libBLS::BLSSigShareSet shares( requiredSigners, totalSigners );
        for ( size_t signer = 1; signer <= requiredSigners; signer++ ) {
            shares.addSigShare( keys.at( signer - 1 ).signWithHelper( hash, signer ) );
        }

        std::string thresholdSig = shares.merge().toString();

        CATCH_INFO( "threshold signature " << thresholdSig );
        auto bytes = BlockHeaderFieldCodec::textToBlsSignature( thresholdSig );
        CATCH_REQUIRE( bytes.has_value() );
        CATCH_REQUIRE( BlockHeaderFieldCodec::blsSignatureToText( *bytes ) == thresholdSig );
    }
}
