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

    @file BlockHeaderFieldCodec.cpp
*/

#include "BlockHeaderFieldCodec.h"

#include <algorithm>

#include "utils/TextCodec.h"

namespace {

using Bytes = TextCodec::Bytes;

constexpr char ECDSA_PART_SEPARATOR = ':';
constexpr size_t ECDSA_PART_COUNT = 3;

constexpr char BLS_PART_SEPARATOR = ':';
constexpr size_t BLS_PART_COUNT = 4;

constexpr size_t HASH_HEX_LEN = 2 * std::tuple_size< HashBytes >::value;

constexpr char DA_SHARE_PART_SEPARATOR = ';';
constexpr size_t DA_SHARE_PART_COUNT = 4;
constexpr char DA_SHARE_SEPARATOR = '*';

// The PEM text OpenSSL writes for an Ed25519 public key. Only the part between these two
// constants differs from key to key: the 32 key bytes in base64.
//
// "MCowBQYDK2VwAyEA" is the base64 of 12 fixed bytes in front of every key (RFC 8410):
//   30 2a                 42 bytes follow
//   30 05 06 03 2b 65 70  key type: Ed25519
//   03 21 00              the 32 key bytes follow
// 12 bytes are exactly 16 base64 characters, so the text can be cut right before the key.
constexpr std::string_view ED25519_PEM_START = "-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEA";
constexpr std::string_view ED25519_PEM_END = "\n-----END PUBLIC KEY-----\n";

// The single place that enforces the contract of this codec: a parsed value is
// returned only if turning it back into text gives the original text.
template < typename Value, typename ToText >
std::optional< Value > keepIfExact(
    std::optional< Value > _value, std::string_view _text, ToText _toText ) {
    if ( _value && _toText( *_value ) == _text )
        return _value;
    return std::nullopt;
}

template < size_t N >
std::optional< std::array< uint8_t, N > > toArray( const std::optional< Bytes >& _bytes ) {
    if ( !_bytes || _bytes->size() != N )
        return std::nullopt;
    std::array< uint8_t, N > result{};
    std::copy( _bytes->begin(), _bytes->end(), result.begin() );
    return result;
}

std::string uint256ToDecimal( const Uint256Bytes& _number ) {
    return TextCodec::bytesToDecimal( _number );
}

std::optional< Uint256Bytes > tryParseUint256Decimal( std::string_view _decimal ) {
    Uint256Bytes number{};
    auto shortestBytes = TextCodec::decimalToBytes( _decimal, number.size() );
    if ( !shortestBytes )
        return std::nullopt;
    // right-align: the number is big-endian
    std::copy( shortestBytes->rbegin(), shortestBytes->rend(), number.rbegin() );
    return number;
}

std::optional< HashBytes > tryParseHash( std::string_view _hex ) {
    if ( _hex.size() != HASH_HEX_LEN )
        return std::nullopt;
    return toArray< 32 >( TextCodec::hexToBytes( _hex ) );
}

std::optional< EcdsaSignatureBytes > tryParseEcdsaSignature( std::string_view _text ) {
    auto parts = TextCodec::split( _text, ECDSA_PART_SEPARATOR );
    if ( parts.size() != ECDSA_PART_COUNT )
        return std::nullopt;

    auto v = TextCodec::decimalToUint64( parts[0] );
    auto r = toArray< 32 >( TextCodec::shortestHexToBytes( parts[1], 32 ) );
    auto s = toArray< 32 >( TextCodec::shortestHexToBytes( parts[2], 32 ) );
    if ( !v || *v > UINT8_MAX || !r || !s )
        return std::nullopt;

    return EcdsaSignatureBytes{ static_cast< uint8_t >( *v ), *r, *s };
}

std::optional< BlsSignatureBytes > tryParseBlsSignature( std::string_view _text ) {
    auto parts = TextCodec::split( _text, BLS_PART_SEPARATOR );
    if ( parts.size() != BLS_PART_COUNT )
        return std::nullopt;

    auto x = tryParseUint256Decimal( parts[0] );
    auto y = tryParseUint256Decimal( parts[1] );
    auto hintValue = tryParseUint256Decimal( parts[2] );
    auto hintCounter = TextCodec::decimalToUint64( parts[3] );
    if ( !x || !y || !hintValue || !hintCounter )
        return std::nullopt;

    return BlsSignatureBytes{ *x, *y, *hintValue, *hintCounter };
}

std::optional< Ed25519PublicKeyBytes > tryParseEd25519PublicKeyPem( std::string_view _pem ) {
    if ( !_pem.starts_with( ED25519_PEM_START ) )
        return std::nullopt;
    _pem.remove_prefix( ED25519_PEM_START.size() );

    if ( !_pem.ends_with( ED25519_PEM_END ) )
        return std::nullopt;
    _pem.remove_suffix( ED25519_PEM_END.size() );

    return toArray< 32 >( TextCodec::base64ToBytes( _pem ) );
}

std::optional< DaSigShareBytes > tryParseDaSigShare( std::string_view _text ) {
    auto parts = TextCodec::split( _text, DA_SHARE_PART_SEPARATOR );
    if ( parts.size() != DA_SHARE_PART_COUNT )
        return std::nullopt;

    auto signerIndex = TextCodec::decimalToUint64( parts[0] );
    auto sessionSignature = toArray< 64 >( TextCodec::base64ToBytes( parts[1] ) );
    auto sessionPublicKey = tryParseEd25519PublicKeyPem( parts[2] );
    auto sessionKeySignature = tryParseEcdsaSignature( parts[3] );
    if ( !signerIndex || !sessionSignature || !sessionPublicKey || !sessionKeySignature )
        return std::nullopt;

    return DaSigShareBytes{
        *signerIndex, *sessionSignature, *sessionPublicKey, *sessionKeySignature };
}

std::optional< std::vector< DaSigShareBytes > > tryParseDaSignature( std::string_view _text ) {
    std::vector< DaSigShareBytes > shares;
    for ( auto shareText : TextCodec::split( _text, DA_SHARE_SEPARATOR ) ) {
        auto share = tryParseDaSigShare( shareText );
        if ( !share )
            return std::nullopt;
        shares.push_back( *share );
    }
    return shares;
}

}  // namespace


std::optional< HashBytes > BlockHeaderFieldCodec::hexToHash( std::string_view _hex ) {
    return keepIfExact( tryParseHash( _hex ), _hex, hashToHex );
}

std::string BlockHeaderFieldCodec::hashToHex( const HashBytes& _hash ) {
    return TextCodec::bytesToHex( _hash );
}

std::optional< StateRootBytes > BlockHeaderFieldCodec::decimalToStateRoot(
    std::string_view _decimal ) {
    return keepIfExact( tryParseUint256Decimal( _decimal ), _decimal, stateRootToDecimal );
}

std::string BlockHeaderFieldCodec::stateRootToDecimal( const StateRootBytes& _stateRoot ) {
    return uint256ToDecimal( _stateRoot );
}

std::optional< EcdsaSignatureBytes > BlockHeaderFieldCodec::textToEcdsaSignature(
    std::string_view _text ) {
    return keepIfExact( tryParseEcdsaSignature( _text ), _text, ecdsaSignatureToText );
}

std::string BlockHeaderFieldCodec::ecdsaSignatureToText( const EcdsaSignatureBytes& _signature ) {
    std::string text = std::to_string( _signature.v );
    text += ECDSA_PART_SEPARATOR;
    text += TextCodec::bytesToShortestHex( _signature.r );
    text += ECDSA_PART_SEPARATOR;
    text += TextCodec::bytesToShortestHex( _signature.s );
    return text;
}

std::optional< BlsSignatureBytes > BlockHeaderFieldCodec::textToBlsSignature(
    std::string_view _text ) {
    return keepIfExact( tryParseBlsSignature( _text ), _text, blsSignatureToText );
}

std::string BlockHeaderFieldCodec::blsSignatureToText( const BlsSignatureBytes& _signature ) {
    std::string text = uint256ToDecimal( _signature.x );
    text += BLS_PART_SEPARATOR;
    text += uint256ToDecimal( _signature.y );
    text += BLS_PART_SEPARATOR;
    text += uint256ToDecimal( _signature.hintValue );
    text += BLS_PART_SEPARATOR;
    text += std::to_string( _signature.hintCounter );
    return text;
}

std::optional< DaSigShareBytes > BlockHeaderFieldCodec::textToDaSigShare( std::string_view _text ) {
    return keepIfExact( tryParseDaSigShare( _text ), _text, daSigShareToText );
}

std::string BlockHeaderFieldCodec::daSigShareToText( const DaSigShareBytes& _share ) {
    std::string text = std::to_string( _share.signerIndex );
    text += DA_SHARE_PART_SEPARATOR;
    text += TextCodec::bytesToBase64( _share.sessionSignature );
    text += DA_SHARE_PART_SEPARATOR;
    text += ed25519PublicKeyToPem( _share.sessionPublicKey );
    text += DA_SHARE_PART_SEPARATOR;
    text += ecdsaSignatureToText( _share.sessionKeySignature );
    return text;
}

std::optional< std::vector< DaSigShareBytes > > BlockHeaderFieldCodec::textToDaSignature(
    std::string_view _text ) {
    return keepIfExact( tryParseDaSignature( _text ), _text, daSignatureToText );
}

std::string BlockHeaderFieldCodec::daSignatureToText(
    const std::vector< DaSigShareBytes >& _shares ) {
    std::string text;
    for ( size_t i = 0; i < _shares.size(); i++ ) {
        if ( i > 0 )
            text += DA_SHARE_SEPARATOR;
        text += daSigShareToText( _shares[i] );
    }
    return text;
}

std::optional< Ed25519PublicKeyBytes > BlockHeaderFieldCodec::pemToEd25519PublicKey(
    std::string_view _pem ) {
    return keepIfExact( tryParseEd25519PublicKeyPem( _pem ), _pem, ed25519PublicKeyToPem );
}

std::string BlockHeaderFieldCodec::ed25519PublicKeyToPem(
    const Ed25519PublicKeyBytes& _publicKey ) {
    std::string pem( ED25519_PEM_START );
    pem += TextCodec::bytesToBase64( _publicKey );
    pem += ED25519_PEM_END;
    return pem;
}
