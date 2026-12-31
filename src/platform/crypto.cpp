#include "platform/crypto.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <climits>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#endif

namespace b2 {
void Sha1::reset() {
    state={0x67452301,0xEFCDAB89,0x98BADCFE,0x10325476,0xC3D2E1F0};
    count={};buffer={};
}
void Sha1::block(Bytes input) {
    std::array<std::uint32_t,80> words{};
    for(unsigned i=0;i<16;++i) {
        std::uint32_t value;std::memcpy(&value,input.data()+i*4,4);
        words[i]=std::byteswap(value);
    }
    for(unsigned i=16;i<80;++i) words[i]=std::rotl(words[i-3]^words[i-8]^words[i-14]^words[i-16],1);
    auto a=state[0],b=state[1],c=state[2],d=state[3],e=state[4];
    for(unsigned i=0;i<80;++i) {
        const auto f=i<20?((b&c)|(~b&d)):i<40?(b^c^d):i<60?((b&c)|(b&d)|(c&d)):(b^c^d);
        const auto k=i<20?0x5A827999U:i<40?0x6ED9EBA1U:i<60?0x8F1BBCDCU:0xCA62C1D6U;
        const auto next=std::rotl(a,5)+f+e+k+words[i];
        e=d;d=c;c=std::rotl(b,30);b=a;a=next;
    }
    state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;state[4]+=e;
}
void Sha1::update(Bytes input) {
    if(input.empty()) return;
    const auto bits=(static_cast<std::uint64_t>(count[1])<<32)|count[0];
    const auto next=bits+static_cast<std::uint64_t>(input.size())*8;
    count={static_cast<std::uint32_t>(next),static_cast<std::uint32_t>(next>>32)};
    auto used=static_cast<std::size_t>((bits>>3)&63);
    if(used) {
        const auto size=std::min(64-used,input.size());
        std::copy_n(input.begin(),size,buffer.begin()+used);input=input.subspan(size);used+=size;
        if(used<64) return;
        block(buffer);
    }
    while(input.size()>=64) {block(input.first(64));input=input.subspan(64);}
    std::copy(input.begin(),input.end(),buffer.begin());
}
ShaDigest Sha1::finish() {
    const auto bits=(static_cast<std::uint64_t>(count[1])<<32)|count[0];
    std::array<std::byte,72> padding{};padding[0]=std::byte{0x80};
    const auto used=static_cast<unsigned>((bits>>3)&63),size=used<56?56-used:120-used;
    const auto big=std::byteswap(bits);std::memcpy(padding.data()+size,&big,8);
    update(Bytes(padding).first(size+8));
    ShaDigest digest{};
    for(unsigned i=0;i<5;++i) {const auto value=std::byteswap(state[i]);std::memcpy(digest.data()+i*4,&value,4);}
    state={};count={};buffer={};return digest;
}
ShaDigest xbox_hmac(Bytes key,Bytes first,Bytes second) {
    // The Xbox contract truncates keys above 64 bytes instead of hashing them.
    std::array<std::byte,64> pad{};
    std::copy_n(key.begin(),std::min(key.size(),pad.size()),pad.begin());
    for(auto& value:pad) value^=std::byte{0x36};
    Sha1 sha;sha.reset();sha.update(pad);sha.update(first);sha.update(second);const auto inner=sha.finish();
    for(auto& value:pad) value^=std::byte{0x36^0x5C};
    sha.reset();sha.update(pad);sha.update(inner);return sha.finish();
}

// Retail RSA1 verification key, in the Xbox little-endian public blob format.
// Source: Cxbx-Reloaded, EmuKrnlXe.cpp, XePublicKeyDataRetail.
const std::array<std::uint8_t,284> xbox_retail_public_key={
    0x52,0x53,0x41,0x31,0x08,0x01,0x00,0x00,0x00,0x08,0x00,0x00,0xff,0x00,0x00,0x00,
    0x01,0x00,0x01,0x00,0xd3,0xd7,0x4e,0xe5,0x66,0x3d,0xd7,0xe6,0xc2,0xd4,0xa3,0xa1,
    0xf2,0x17,0x36,0xd4,0x2e,0x52,0xf6,0xd2,0x02,0x10,0xf5,0x64,0x9c,0x34,0x7b,0xff,
    0xef,0x7f,0xc2,0xee,0xbd,0x05,0x8b,0xde,0x79,0xb4,0x77,0x8e,0x5b,0x8c,0x14,0x99,
    0xe3,0xae,0xc6,0x73,0x72,0x73,0xb5,0xfb,0x01,0x5b,0x58,0x46,0x6d,0xfc,0x8a,0xd6,
    0x95,0xda,0xed,0x1b,0x2e,0x2f,0xa2,0x29,0xe1,0x3f,0xf1,0xb9,0x5b,0x64,0x51,0x2e,
    0xa2,0xc0,0xf7,0xba,0xb3,0x3e,0x8a,0x75,0xff,0x06,0x92,0x5c,0x07,0x26,0x75,0x79,
    0x10,0x5d,0x47,0xbe,0xd1,0x6a,0x52,0x90,0x0b,0xae,0x6a,0x0b,0x33,0x44,0x93,0x5e,
    0xf9,0x9d,0xfb,0x15,0xd9,0xa4,0x1c,0xcf,0x6f,0xe4,0x71,0x94,0xbe,0x13,0x00,0xa8,
    0x52,0xca,0x07,0xbd,0x27,0x98,0x01,0xa1,0x9e,0x4f,0xa3,0xed,0x9f,0xa0,0xaa,0x73,
    0xc4,0x71,0xf3,0xe9,0x4e,0x72,0x42,0x9c,0xf0,0x39,0xce,0xbe,0x03,0x76,0xfa,0x2b,
    0x89,0x14,0x9a,0x81,0x16,0xc1,0x80,0x8c,0x3e,0x6b,0xaa,0x05,0xec,0x67,0x5a,0xcf,
    0xa5,0x70,0xbd,0x60,0x0c,0xe8,0x37,0x9d,0xeb,0xf4,0x52,0xea,0x4e,0x60,0x9f,0xe4,
    0x69,0xcf,0x52,0xdb,0x68,0xf5,0x11,0xcb,0x57,0x8f,0x9d,0xa1,0x38,0x0a,0x0c,0x47,
    0x1b,0xb4,0x6c,0x5a,0x53,0x6e,0x26,0x98,0xf1,0x88,0xae,0x7c,0x96,0xbc,0xf6,0xbf,
    0xb0,0x47,0x9a,0x8d,0xe4,0xb3,0xe2,0x98,0x85,0x61,0xb1,0xca,0x5f,0xf7,0x98,0x51,
    0x2d,0x83,0x81,0x76,0x0c,0x88,0xba,0xd4,0xc2,0xd5,0x3c,0x14,0xc7,0x72,0xda,0x7e,
    0xbd,0x1b,0x4b,0xa4,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};

void XboxRc4::reset(Bytes key) {
    if(key.empty()) throw std::invalid_argument("Empty Xbox RC4 key");
    x=0;y=0;
    for(unsigned i=0;i<256;++i) state[i]=static_cast<std::uint8_t>(i);
    unsigned j=0;
    for(unsigned i=0;i<256;++i) {
        j=(j+state[i]+std::to_integer<unsigned>(key[i%key.size()]))&255;
        std::swap(state[i],state[j]);
    }
}
void XboxRc4::apply(std::span<std::byte> buffer) {
    for(auto& value:buffer) {
        ++x;y+=state[x];std::swap(state[x],state[y]);
        value^=std::byte(state[(state[x]+state[y])&255]);
    }
}

#ifdef _WIN32
namespace {
struct Provider {
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    BCRYPT_KEY_HANDLE key=nullptr;
    ~Provider() {
        if(key) BCryptDestroyKey(key);
        if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
    }
};
PUCHAR bytes_of(Bytes bytes) {return reinterpret_cast<PUCHAR>(const_cast<std::byte*>(bytes.data()));}
}
#endif

bool xbox_des_cbc(Bytes key,Bytes input,std::span<std::byte> output,std::span<std::byte> feedback,bool encrypt) {
    if((key.size()!=8 && key.size()!=24) || feedback.size()!=8 || input.size()!=output.size() ||
       input.size()%8 || input.size()>INT_MAX) return false;
    if(input.empty()) return true;
    // The game uses the same buffer for both directions. Preserve the last
    // ciphertext block before decrypting so a second call continues the chain.
    std::array<std::byte,8> next;
    if(!encrypt) std::ranges::copy(input.last(8),next.begin());
    const int size=static_cast<int>(input.size());
#ifdef _WIN32
    Provider provider;
    if(BCryptOpenAlgorithmProvider(&provider.algorithm,key.size()==8?BCRYPT_DES_ALGORITHM:BCRYPT_3DES_ALGORITHM,nullptr,0)<0 ||
       BCryptGenerateSymmetricKey(provider.algorithm,&provider.key,nullptr,0,bytes_of(key),static_cast<ULONG>(key.size()),0)<0) return false;
    std::array<std::byte,8> iv;
    std::ranges::copy(feedback,iv.begin());
    ULONG done=0;
    if((encrypt?BCryptEncrypt:BCryptDecrypt)(provider.key,bytes_of(input),size,nullptr,bytes_of(iv),8,
        bytes_of(output),size,&done,0)<0 || done!=input.size()) return false;
#else
    // Three identical EDE keys implement single DES with the default OpenSSL provider.
    std::array<unsigned char,24> keys;
    for(unsigned i=0;i<24;++i) keys[i]=std::to_integer<unsigned char>(key[i%key.size()]);
    std::unique_ptr<EVP_CIPHER_CTX,decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(),EVP_CIPHER_CTX_free);
    int done=0,tail=0;
    auto* dst=reinterpret_cast<unsigned char*>(output.data());
    if(!ctx || EVP_CipherInit_ex(ctx.get(),EVP_des_ede3_cbc(),nullptr,keys.data(),
        reinterpret_cast<const unsigned char*>(feedback.data()),encrypt)!=1 ||
       EVP_CIPHER_CTX_set_padding(ctx.get(),0)!=1 ||
       EVP_CipherUpdate(ctx.get(),dst,&done,reinterpret_cast<const unsigned char*>(input.data()),size)!=1 ||
       EVP_CipherFinal_ex(ctx.get(),dst+done,&tail)!=1 || done+tail!=size) return false;
#endif
    if(encrypt) std::ranges::copy(output.last(8),feedback.begin());
    else std::ranges::copy(next,feedback.begin());
    return true;
}

// The two callers at 0E5E5E and 27D20D use a retail 2048-bit RSA1 key.
// Require a complete PKCS #1 v1.5 signature for the supplied SHA-1 digest.
bool xbox_verify_signature(Bytes signature,Bytes public_key,Bytes digest) {
    if(signature.size()!=256 || public_key.size()!=284 || digest.size()!=20 ||
       u32(public_key,0)!=0x31415352 || u32(public_key,4)!=264 || u32(public_key,8)!=2048 ||
       u32(public_key,12)!=255) return false;
    const auto exponent=u32(public_key,16);
    if(exponent<3 || !(exponent&1)) return false;
    std::array<std::byte,256> sig;
    std::reverse_copy(signature.begin(),signature.end(),sig.begin());
#ifdef _WIN32
    Provider provider;
    const auto modulus=public_key.subspan(20,256);
    const auto length=static_cast<ULONG>((std::bit_width(exponent)+7)/8);
    const BCRYPT_RSAKEY_BLOB header{BCRYPT_RSAPUBLIC_MAGIC,2048,length,256,0,0};
    std::array<std::byte,sizeof(header)+4+256> blob;
    std::memcpy(blob.data(),&header,sizeof(header));
    std::reverse_copy(public_key.begin()+16,public_key.begin()+16+length,blob.begin()+sizeof(header));
    std::reverse_copy(modulus.begin(),modulus.end(),blob.begin()+sizeof(header)+length);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA1_ALGORITHM};
    return BCryptOpenAlgorithmProvider(&provider.algorithm,BCRYPT_RSA_ALGORITHM,nullptr,0)>=0 &&
        BCryptImportKeyPair(provider.algorithm,nullptr,BCRYPT_RSAPUBLIC_BLOB,&provider.key,bytes_of(blob),
            sizeof(header)+length+256,0)>=0 &&
        BCryptVerifySignature(provider.key,&padding,bytes_of(digest),20,bytes_of(sig),256,BCRYPT_PAD_PKCS1)>=0;
#else
    using Context=std::unique_ptr<EVP_PKEY_CTX,decltype(&EVP_PKEY_CTX_free)>;
    Context decoder(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA,nullptr),EVP_PKEY_CTX_free);
    // OSSL_PARAM unsigned integers are in native order on the supported little-endian hosts.
    auto* rsa=const_cast<std::byte*>(public_key.data());
    OSSL_PARAM params[]={OSSL_PARAM_construct_BN(OSSL_PKEY_PARAM_RSA_N,reinterpret_cast<unsigned char*>(rsa+20),256),
        OSSL_PARAM_construct_BN(OSSL_PKEY_PARAM_RSA_E,reinterpret_cast<unsigned char*>(rsa+16),4),OSSL_PARAM_construct_end()};
    EVP_PKEY* raw=nullptr;
    if(!decoder || EVP_PKEY_fromdata_init(decoder.get())<=0 ||
       EVP_PKEY_fromdata(decoder.get(),&raw,EVP_PKEY_PUBLIC_KEY,params)<=0) return false;
    std::unique_ptr<EVP_PKEY,decltype(&EVP_PKEY_free)> key(raw,EVP_PKEY_free);
    Context ctx(EVP_PKEY_CTX_new(key.get(),nullptr),EVP_PKEY_CTX_free);
    return ctx && EVP_PKEY_verify_init(ctx.get())>0 && EVP_PKEY_CTX_set_rsa_padding(ctx.get(),RSA_PKCS1_PADDING)>0 &&
        EVP_PKEY_CTX_set_signature_md(ctx.get(),EVP_sha1())>0 && EVP_PKEY_verify(ctx.get(),
            reinterpret_cast<const unsigned char*>(sig.data()),sig.size(),
            reinterpret_cast<const unsigned char*>(digest.data()),digest.size())==1;
#endif
}

// XcModExp accepts unsigned little-endian word arrays. The disc passes
// 24 words at 27BEEA. This is a guest arithmetic service only.
bool xbox_mod_exp(std::span<std::byte> result,Bytes base,Bytes exponent,Bytes modulus) {
    const auto size=modulus.size();
    if(!size || size>512 || size%4 || base.size()!=size || exponent.size()!=size || result.size()!=size) return false;
#ifdef _WIN32
    // CNG exposes RSA operations but has no arbitrary integer exponentiation.
    // Keep the guest's fixed-width words, including any leading zeros.
    using Integer=std::array<std::uint32_t,128>;
    const auto count=size/4;
    Integer m{},x{},p{},one{};one[0]=1;
    std::memcpy(m.data(),modulus.data(),size);
    if(m==Integer{}) return false;
    if(m==one) {std::ranges::fill(result,std::byte{});return true;}
    const auto add=[&](Integer& value,const Integer& other) {
        std::uint64_t carry=0;
        for(std::size_t i=0;i<count;++i) {
            carry+=std::uint64_t(value[i])+other[i];
            value[i]=static_cast<std::uint32_t>(carry);carry>>=32;
        }
        if(!carry) for(auto i=count;i--;) {
            if(value[i]<m[i]) return;
            if(value[i]>m[i]) break;
        }
        std::uint64_t borrow=0;
        for(std::size_t i=0;i<count;++i) {
            const auto word=std::uint64_t(value[i])-m[i]-borrow;
            value[i]=static_cast<std::uint32_t>(word);borrow=word>>63;
        }
    };
    const auto multiply=[&](const Integer& a,const Integer& b) {
        Integer product{};
        for(auto i=count*32;i--;) {
            add(product,product);
            if((b[i/32]>>(i%32))&1) add(product,a);
        }
        return product;
    };
    std::memcpy(x.data(),base.data(),size);
    x=multiply(one,x);p=one;
    bool started=false;
    for(auto i=size*8;i--;) {
        const auto bit=(std::to_integer<unsigned>(exponent[i/8])>>(i%8))&1;
        if(started) p=multiply(p,p);
        if(bit) {p=started?multiply(p,x):x;started=true;}
    }
    std::memcpy(result.data(),p.data(),size);
    return true;
#else
    const auto number=[](Bytes bytes) {
        return std::unique_ptr<BIGNUM,decltype(&BN_clear_free)>(BN_lebin2bn(
            reinterpret_cast<const unsigned char*>(bytes.data()),static_cast<int>(bytes.size()),nullptr),BN_clear_free);
    };
    auto b=number(base),e=number(exponent),m=number(modulus);
    std::unique_ptr<BIGNUM,decltype(&BN_clear_free)> r(BN_new(),BN_clear_free);
    std::unique_ptr<BN_CTX,decltype(&BN_CTX_free)> ctx(BN_CTX_new(),BN_CTX_free);
    return b && e && m && !BN_is_zero(m.get()) && r && ctx && BN_mod_exp(r.get(),b.get(),e.get(),m.get(),ctx.get())==1 &&
        BN_bn2lebinpad(r.get(),reinterpret_cast<unsigned char*>(result.data()),static_cast<int>(size))==static_cast<int>(size);
#endif
}
}
