#pragma once
#include "platform/file.h"
#include <array>

namespace b2 {
using ShaDigest=std::array<std::byte,20>;
// Xbox SHA storage is copied by the original SDK; it must contain no host pointers.
struct Sha1 {
    std::array<std::uint32_t,6> reserved{};
    std::array<std::uint32_t,5> state{};
    std::array<std::uint32_t,2> count{};
    std::array<std::byte,64> buffer{};
    void reset();
    void update(Bytes);
    ShaDigest finish();
private:
    void block(Bytes);
};
static_assert(sizeof(Sha1)==116);
ShaDigest xbox_hmac(Bytes key,Bytes first,Bytes second={});

// Legacy Xbox wire formats. Guest contexts must remain copyable between calls.
struct XboxRc4 {
    std::array<std::uint8_t,256> state;
    std::uint8_t x,y;
    void reset(Bytes key);
    void apply(std::span<std::byte> buffer);
};
static_assert(sizeof(XboxRc4)==258);
extern const std::array<std::uint8_t,284> xbox_retail_public_key;
bool xbox_verify_signature(Bytes signature,Bytes public_key,Bytes digest);
bool xbox_des_cbc(Bytes key,Bytes input,std::span<std::byte> output,std::span<std::byte> feedback,bool encrypt);
bool xbox_mod_exp(std::span<std::byte> result,Bytes base,Bytes exponent,Bytes modulus);
}
