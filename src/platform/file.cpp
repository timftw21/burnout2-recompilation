#include "platform/file.h"
#include "platform/host.h"
#ifdef _WIN32
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#include <codecvt>
#include <locale>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#ifdef __linux__
#include <fcntl.h>
#endif
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <climits>
#include <format>
#include <limits>
#include <stdexcept>

namespace b2 {
File::File(const std::filesystem::path& path) : stream_(path, std::ios::binary) {
    if (!stream_) throw std::runtime_error("Cannot open " + path_text(path));
    size_ = std::filesystem::file_size(path);
}

void File::check(std::uint64_t offset, std::uint64_t count) const {
    if (offset > size_ || count > size_ - offset)
        throw std::runtime_error(std::format("Read outside file: offset {}, size {}", offset, count));
}

void File::read(std::uint64_t offset, std::span<std::byte> output) {
    check(offset, output.size());
    if (output.empty()) return;
    if (output.size() > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        throw std::runtime_error("Read is too large");
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset));
    stream_.read(reinterpret_cast<char*>(output.data()), static_cast<std::streamsize>(output.size()));
    if (!stream_) throw std::runtime_error("File read failed");
}

std::vector<std::byte> File::read(std::uint64_t offset, std::size_t count) {
    check(offset, count);
    std::vector<std::byte> bytes(count);
    read(offset, bytes);
    return bytes;
}

template<class T> T little(Bytes bytes, std::size_t offset) {
    if (offset > bytes.size() || sizeof(T) > bytes.size() - offset)
        throw std::runtime_error("Truncated binary field");
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) value = std::byteswap(value);
    return value;
}
std::uint16_t u16(Bytes bytes, std::size_t offset) { return little<std::uint16_t>(bytes, offset); }
std::uint32_t u32(Bytes bytes, std::size_t offset) { return little<std::uint32_t>(bytes, offset); }

std::string utf8(std::wstring_view text) {
#ifdef _WIN32
    if (text.empty()) return {};
    if (text.size() > INT_MAX) throw std::runtime_error("Text is too long");
    const auto count = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count,
                                       nullptr, 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("Invalid Unicode text");
    std::string result(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count,
                            result.data(), size, nullptr, nullptr))
        throw std::runtime_error("Unicode conversion failed");
    return result;
#else
    if(text.empty()) return {};
    std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
    auto result=converter.to_bytes(text.data(),text.data()+text.size());
    if(converter.converted()!=text.size()) throw std::runtime_error("Incomplete Unicode text");
    return result;
#endif
}

std::wstring wide(std::string_view text) {
#ifdef _WIN32
    if(text.size()>INT_MAX) throw std::runtime_error("Text is too long");
    const auto count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    if(!count && !text.empty()) throw std::runtime_error("Invalid UTF-8 text");
    std::wstring result(count,0);
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),result.data(),count);return result;
#else
    if(text.empty()) return {};
    std::wstring_convert<std::codecvt_utf8<wchar_t>> converter;
    auto result=converter.from_bytes(text.data(),text.data()+text.size());
    if(converter.converted()!=text.size()) throw std::runtime_error("Incomplete Unicode text");
    return result;
#endif
}
std::string path_text(const std::filesystem::path& path) {
    const auto text=path.u8string();return {reinterpret_cast<const char*>(text.data()),text.size()};
}
std::string utf8(std::u16string_view text) {
#ifdef _WIN32
    return utf8(std::wstring_view(reinterpret_cast<const wchar_t*>(text.data()),text.size()));
#else
    if(text.empty()) return {};
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t> converter;
    auto result=converter.to_bytes(text.data(),text.data()+text.size());
    if(converter.converted()!=text.size()) throw std::runtime_error("Incomplete Unicode text");
    return result;
#endif
}
std::u16string utf16(std::string_view text) {
#ifdef _WIN32
    const auto value=wide(text);return {reinterpret_cast<const char16_t*>(value.data()),value.size()};
#else
    if(text.empty()) return {};
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t> converter;
    auto result=converter.from_bytes(text.data(),text.data()+text.size());
    if(converter.converted()!=text.size()) throw std::runtime_error("Incomplete Unicode text");
    return result;
#endif
}

std::filesystem::path utf8_path(std::string_view text) {
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(text.data()),text.size()));
}

std::string json(std::string_view text) {
    std::string result = "\"";
    for (unsigned char c : text) {
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c < 0x20) result += std::format("\\u{:04X}", c);
            else result += static_cast<char>(c);
        }
    }
    return result + '"';
}

std::string hex32(std::uint32_t value) { return std::format("0x{:08X}", value); }
std::string hex_bytes(Bytes bytes) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result(bytes.size() * 2, '0');
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const auto value = std::to_integer<unsigned>(bytes[i]);
        result[i * 2] = digits[value >> 4];
        result[i * 2 + 1] = digits[value & 15];
    }
    return result;
}

namespace {
#ifdef _WIN32
void crypto_check(NTSTATUS status) {
    if (status < 0) throw std::runtime_error(std::format("Windows hash error: 0x{:08X}",
                                                        static_cast<std::uint32_t>(status)));
}
struct Algorithm {
    BCRYPT_ALG_HANDLE handle = nullptr;
    ~Algorithm() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
};
struct Hash {
    BCRYPT_HASH_HANDLE handle = nullptr;
    ~Hash() { if (handle) BCryptDestroyHash(handle); }
};
#endif
constexpr std::size_t chunk_size = 256 * 1024;
}

namespace {
// Hashes count bytes taken from successive source(done, size) views of at most chunk_size bytes.
template<class Source> std::string hash_stream(std::uint64_t count, bool sha1, Bytes prefix, Source&& source) {
#ifdef _WIN32
    Algorithm algorithm;
    crypto_check(BCryptOpenAlgorithmProvider(&algorithm.handle,
                                            sha1 ? BCRYPT_SHA1_ALGORITHM : BCRYPT_SHA256_ALGORITHM,
                                            nullptr, 0));
    Hash hash;
    crypto_check(BCryptCreateHash(algorithm.handle, &hash.handle, nullptr, 0, nullptr, 0, 0));
    if (!prefix.empty())
        crypto_check(BCryptHashData(hash.handle, reinterpret_cast<PUCHAR>(const_cast<std::byte*>(prefix.data())),
                                    static_cast<ULONG>(prefix.size()), 0));
#else
    struct Hash {EVP_MD_CTX* handle=EVP_MD_CTX_new();~Hash(){EVP_MD_CTX_free(handle);}} hash;
    const auto check=[](int result){if(result!=1) throw std::runtime_error("Native hash failed");};
    if(!hash.handle) throw std::runtime_error("Cannot allocate native hash");
    check(EVP_DigestInit_ex(hash.handle,sha1?EVP_sha1():EVP_sha256(),nullptr));
    check(EVP_DigestUpdate(hash.handle,prefix.data(),prefix.size()));
#endif
    for (std::uint64_t done = 0; done < count;) {
        const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(count - done, chunk_size));
        const Bytes chunk = source(done, size);
#ifdef _WIN32
        crypto_check(BCryptHashData(hash.handle, reinterpret_cast<PUCHAR>(const_cast<std::byte*>(chunk.data())),
                                    static_cast<ULONG>(size), 0));
#else
        check(EVP_DigestUpdate(hash.handle,chunk.data(),size));
#endif
        done += size;
    }
    std::array<std::byte, 32> digest{};
    const unsigned size = sha1 ? 20 : 32;
#ifdef _WIN32
    crypto_check(BCryptFinishHash(hash.handle, reinterpret_cast<PUCHAR>(digest.data()), size, 0));
#else
    unsigned written=0;check(EVP_DigestFinal_ex(hash.handle,reinterpret_cast<unsigned char*>(digest.data()),&written));
    if(written!=size) throw std::runtime_error("Invalid native hash size");
#endif
    return hex_bytes(std::span(digest).first(size));
}
}

std::string hash(File& file, std::uint64_t offset, std::uint64_t count, bool sha1, Bytes prefix) {
    file.check(offset, count);
    std::vector<std::byte> buffer(chunk_size);
    return hash_stream(count, sha1, prefix, [&](std::uint64_t done, std::size_t size) {
        file.read(offset + done, std::span(buffer).first(size));
        return Bytes(buffer).first(size);
    });
}

std::string hash(Bytes data, bool sha1, Bytes prefix) {
    return hash_stream(data.size(), sha1, prefix, [&](std::uint64_t done, std::size_t size) { return data.subspan(static_cast<std::size_t>(done), size); });
}

void copy(File& file, std::uint64_t offset, std::uint64_t count, const std::filesystem::path& output) {
    file.check(offset, count);
    if (std::filesystem::exists(output)) throw std::runtime_error("Output already exists");
    if (!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path());
    std::ofstream stream(output, std::ios::binary | std::ios::out | std::ios::noreplace);
    if (!stream) throw std::runtime_error("Cannot create output file");
    try {
        std::vector<std::byte> buffer(chunk_size);
        while (count) {
            const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(count, buffer.size()));
            file.read(offset, std::span(buffer).first(size));
            stream.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(size));
            if (!stream) throw std::runtime_error("Output write failed");
            offset += size;
            count -= size;
        }
        stream.close();
        if (!stream) throw std::runtime_error("Output close failed");
    } catch (...) {
        stream.close();
        std::error_code error;
        std::filesystem::remove(output, error);
        throw;
    }
}

#ifdef _WIN32
static bool name_surrogate(const std::filesystem::path& path) {
    WIN32_FIND_DATAW data{};
    const auto handle=FindFirstFileExW(path.c_str(),FindExInfoBasic,&data,FindExSearchNameMatch,nullptr,0);
    if(handle==INVALID_HANDLE_VALUE) return false;
    FindClose(handle);
    // Cloud-file and other data reparse points are ordinary folders; only links redirect writes.
    return (data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(data.dwReserved0);
}
#endif
bool crosses_link(const std::filesystem::path& path) {
    std::error_code error;
    if(std::filesystem::weakly_canonical(path,error)==path && !error) return false;
    for(auto part=path;part.has_relative_path();part=part.parent_path()) {
#ifdef _WIN32
        if(name_surrogate(part)) return true;
#else
        if(std::filesystem::is_symlink(std::filesystem::symlink_status(part,error))) return true;
#endif
    }
    return false;
}
void publish_new(const std::filesystem::path& staged,const std::filesystem::path& output) {
#ifdef _WIN32
    if(MoveFileExW(staged.c_str(),output.c_str(),0)) return;
    const std::error_code error(GetLastError(),std::system_category());
#else
#ifdef __APPLE__
    if(!renamex_np(staged.c_str(),output.c_str(),RENAME_EXCL)) return;
#else
    if(!renameat2(AT_FDCWD,staged.c_str(),AT_FDCWD,output.c_str(),RENAME_NOREPLACE)) return;
#endif
    // Some file systems lack exclusive rename, hard links or both, and folders cannot be linked.
    if(errno==EINVAL || errno==ENOSYS || errno==ENOTSUP) {
        if(!::link(staged.c_str(),output.c_str())) {std::filesystem::remove(staged);return;}
        if(errno!=EEXIST) {
            struct stat existing;
            if(!::lstat(output.c_str(),&existing)) errno=EEXIST;
            else if(errno==ENOENT && !::rename(staged.c_str(),output.c_str())) return;
        }
    }
    const std::error_code error(errno,std::generic_category());
#endif
    throw std::filesystem::filesystem_error("Cannot publish output; destination may already exist",output,error);
}

void write_text(const std::filesystem::path& output, std::string_view text, bool replace) {
    if(replace && std::filesystem::exists(output)) {
        File previous(output);
        if(previous.size()==text.size()) {
            std::array<std::byte,8192> buffer;
            bool same=true;
            for(std::size_t offset=0;offset<text.size();) {
                const auto count=std::min(buffer.size(),text.size()-offset);
                previous.read(offset,std::span(buffer).first(count));
                if(std::memcmp(buffer.data(),text.data()+offset,count)) { same=false; break; }
                offset+=count;
            }
            if(same) return;
        }
    }
    if (!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path());
    auto temporary = output;
    temporary += ".tmp";
    // An interrupted run leaves its staging file behind. It must not block every later save.
    if(std::filesystem::is_regular_file(std::filesystem::symlink_status(temporary))) std::filesystem::remove(temporary);
    std::ofstream stream(temporary, std::ios::binary | std::ios::out | std::ios::noreplace);
    if (!stream) throw std::runtime_error("Cannot create temporary output file");
    try {
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.close();
        if (!stream) throw std::runtime_error("Output write failed");
        if(replace) std::filesystem::rename(temporary,output);
        else publish_new(temporary,output);
    } catch (...) {
        stream.close();
        std::error_code error;
        std::filesystem::remove(temporary, error);
        throw;
    }
}
}
