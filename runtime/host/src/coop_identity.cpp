// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_identity.h"

#include "wwhd/sha256.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#ifdef rename
#undef rename
#endif
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <cwchar>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace {
bool decode_hex_digest(const std::string& hex,
                       std::array<uint8_t, 32>& result) {
    if (hex.size() != 64)
        return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < result.size(); ++i) {
        const int high = nibble(hex[i * 2]);
        const int low = nibble(hex[i * 2 + 1]);
        if (high < 0 || low < 0)
            return false;
        result[i] = static_cast<uint8_t>((high << 4) | low);
    }
    return true;
}

std::string encode_hex_digest(const std::array<uint8_t, 32>& digest) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(digest.size() * 2u);
    for (const uint8_t byte : digest) {
        hex.push_back(digits[byte >> 4]);
        hex.push_back(digits[byte & 0x0Fu]);
    }
    return hex;
}

bool hash_open_file_contents_software(std::FILE* file,
                                      std::array<uint8_t, 32>& result) {
    if (file == nullptr)
        return false;
    wwhd::Sha256 hash;
    std::array<uint8_t, 1 << 16> buffer{};
    bool ok = true;
    for (;;) {
        const size_t count = std::fread(buffer.data(), 1, buffer.size(), file);
        if (count != 0)
            hash.update(buffer.data(), count);
        if (count != buffer.size()) {
            if (std::ferror(file))
                ok = false;
            break;
        }
    }
    std::fclose(file);
    if (!ok)
        return false;
    const std::string hex = hash.hex();
    return decode_hex_digest(hex, result);
}

#ifdef _WIN32
bool hash_open_file_contents_native(std::FILE* file,
                                    std::array<uint8_t, 32>& result) {
    if (file == nullptr)
        return false;

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ULONG object_length = 0;
    ULONG property_length = 0;
    std::vector<UCHAR> hash_object;
    bool ok = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0;
    if (ok) {
        ok = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
            reinterpret_cast<PUCHAR>(&object_length), sizeof(object_length),
            &property_length, 0) == 0 && object_length != 0;
    }
    if (ok) {
        hash_object.resize(object_length);
        ok = BCryptCreateHash(algorithm, &hash, hash_object.data(),
            object_length, nullptr, 0, 0) == 0;
    }

    std::array<UCHAR, 1 << 16> buffer{};
    while (ok) {
        const size_t count = std::fread(buffer.data(), 1, buffer.size(), file);
        if (count != 0 && BCryptHashData(hash, buffer.data(),
                static_cast<ULONG>(count), 0) != 0) {
            ok = false;
            break;
        }
        if (count != buffer.size()) {
            if (std::ferror(file))
                ok = false;
            break;
        }
    }
    if (ok)
        ok = BCryptFinishHash(hash, result.data(),
            static_cast<ULONG>(result.size()), 0) == 0;

    if (hash != nullptr)
        BCryptDestroyHash(hash);
    if (algorithm != nullptr)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    std::fclose(file);
    return ok;
}
#endif

bool hash_file_contents(const std::filesystem::path& path,
                        std::array<uint8_t, 32>& result) {
#ifdef _WIN32
    std::FILE* native_file = _wfopen(path.c_str(), L"rb");
    if (native_file == nullptr)
        return false;
    if (hash_open_file_contents_native(native_file, result))
        return true;
    // The native helper closes its stream even when BCrypt fails.
#endif
    #ifdef _WIN32
    std::FILE* file = _wfopen(path.c_str(), L"rb");
    #else
    std::FILE* file = std::fopen(path.c_str(), "rb");
    #endif
    if (file == nullptr)
        return false;
    return hash_open_file_contents_software(file, result);
}

bool hash_one_file(const std::filesystem::path& file_path,
                   std::array<uint8_t, 32>& result) {
    namespace fs = std::filesystem;
    std::error_code error;
    const uintmax_t size = fs::file_size(file_path, error);
    if (error)
        return hash_file_contents(file_path, result);
    const auto write_time = fs::last_write_time(file_path, error);
    if (error)
        return hash_file_contents(file_path, result);

    const fs::path absolute_path = fs::absolute(file_path, error).lexically_normal();
    if (error)
        return hash_file_contents(file_path, result);
    // On Windows, generic_string() may throw std::bad_alloc when the active
    // locale cannot represent Unicode path characters (e.g. a user's profile
    // folder). Hash the UTF-8 form instead so cache key creation is locale
    // independent and does not terminate the launcher/test process.
#ifdef _WIN32
    const std::wstring absolute_path_wide = absolute_path.native();
    const int utf8_size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        absolute_path_wide.c_str(), static_cast<int>(absolute_path_wide.size()),
        nullptr, 0, nullptr, nullptr);
    if (utf8_size <= 0)
        return hash_file_contents(file_path, result);
    std::string cache_key_text(static_cast<size_t>(utf8_size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            absolute_path_wide.c_str(),
            static_cast<int>(absolute_path_wide.size()), cache_key_text.data(),
            utf8_size, nullptr, nullptr) != utf8_size)
        return hash_file_contents(file_path, result);
#else
    const std::string cache_key_text = absolute_path.generic_string();
#endif
    wwhd::Sha256 cache_key_hash;
    cache_key_hash.update(cache_key_text.data(), cache_key_text.size());
    const std::string cache_key_hex = cache_key_hash.hex();
    const fs::path cache_directory =
        fs::temp_directory_path(error) / "BlueWake" / "coop-identity-cache-v1";
    if (!error) {
        const fs::path cache_path = cache_directory / (cache_key_hex + ".txt");
        std::ifstream cache(cache_path, std::ios::binary);
        std::string version, cached_digest;
        uintmax_t cached_size = 0;
        int64_t cached_write_time = 0;
        if (cache >> version >> cached_size >> cached_write_time >> cached_digest &&
            version == "BWCOOPFILE1" && cached_size == size &&
            cached_write_time == static_cast<int64_t>(
                write_time.time_since_epoch().count()) &&
            decode_hex_digest(cached_digest, result))
            return true;

        if (hash_file_contents(file_path, result)) {
            std::error_code verify_error;
            const uintmax_t final_size = fs::file_size(file_path, verify_error);
            const auto final_write_time = verify_error
                ? fs::file_time_type::min()
                : fs::last_write_time(file_path, verify_error);
            if (!verify_error && final_size == size &&
                final_write_time == write_time) {
                fs::create_directories(cache_directory, verify_error);
                if (!verify_error) {
                    std::ofstream update(cache_path,
                        std::ios::binary | std::ios::trunc);
                    if (update) {
                        update << "BWCOOPFILE1 " << size << ' '
                               << static_cast<int64_t>(
                                      write_time.time_since_epoch().count())
                               << ' ' << encode_hex_digest(result);
                    }
                }
            }
            return true;
        }
        return false;
    }
    return hash_file_contents(file_path, result);
}

bool hash_one_file(const char* path, std::array<uint8_t, 32>& result) {
    if (path == nullptr || path[0] == '\0')
        return false;
    return hash_one_file(std::filesystem::path(path), result);
}

bool hash_directory(const char* path, std::array<uint8_t, 32>& result) {
    if (path == nullptr || path[0] == '\0')
        return false;
    namespace fs = std::filesystem;
    const fs::path root(path);
    std::error_code error;
    if (!fs::is_directory(root, error) || error)
        return false;

    std::vector<fs::path> files;
    fs::recursive_directory_iterator item(root, error), end;
    if (error)
        return false;
    for (; item != end; item.increment(error)) {
        if (error)
            return false;
        const fs::directory_entry& entry = *item;
        if (entry.is_symlink(error)) {
            if (error)
                return false;
            if (entry.is_directory(error))
                item.disable_recursion_pending();
            if (error)
                return false;
            continue;
        }
        if (entry.is_regular_file(error))
            files.push_back(entry.path());
        if (error)
            return false;
    }
    if (error)
        return false;

    std::sort(files.begin(), files.end(), [&](const fs::path& left,
                                               const fs::path& right) {
        return left.lexically_relative(root).generic_string() <
               right.lexically_relative(root).generic_string();
    });
    wwhd::Sha256 hash;
    static constexpr char label[] = "BlueWake co-op REL directory v1";
    hash.update(label, sizeof(label) - 1u);
    uint8_t encoded_count[8]{};
    const uint64_t count = files.size();
    for (unsigned i = 0; i < sizeof(encoded_count); ++i)
        encoded_count[sizeof(encoded_count) - 1u - i] =
            static_cast<uint8_t>(count >> (i * 8u));
    hash.update(encoded_count, sizeof(encoded_count));

    for (const fs::path& file_path : files) {
        const std::string relative =
            file_path.lexically_relative(root).generic_string();
        if (relative.size() > UINT32_MAX)
            return false;
        const uint32_t name_size = static_cast<uint32_t>(relative.size());
        uint8_t encoded_length[4];
        for (unsigned i = 0; i < sizeof(encoded_length); ++i)
            encoded_length[sizeof(encoded_length) - 1u - i] =
                static_cast<uint8_t>(name_size >> (i * 8u));
        std::array<uint8_t, 32> file_digest{};
        if (!hash_one_file(file_path, file_digest))
            return false;
        hash.update(encoded_length, sizeof(encoded_length));
        hash.update(relative.data(), relative.size());
        hash.update(file_digest.data(), file_digest.size());
    }

    const std::string hex = hash.hex();
    if (hex.size() != 64)
        return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < result.size(); ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0)
            return false;
        result[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}
} // namespace

extern "C" bool bluewake_coop_hash_file(const char* path,
                                         uint8_t digest_out[32]) {
    if (digest_out == nullptr)
        return false;
    std::array<uint8_t, 32> digest{};
    if (!hash_one_file(path, digest))
        return false;
    std::copy(digest.begin(), digest.end(), digest_out);
    return true;
}

extern "C" bool bluewake_coop_parse_actor_mode(
    const char* setting, uint32_t* coop_features_out) {
    if (coop_features_out == nullptr)
        return false;
    if (setting == nullptr || std::strcmp(setting, "0") == 0) {
        *coop_features_out = 0u;
        return true;
    }
    if (std::strcmp(setting, "1") == 0) {
        *coop_features_out = BLUEWAKE_COOP_IDENTITY_NATIVE_ACTORS;
        return true;
    }
    return false;
}

extern "C" bool bluewake_coop_parse_actor_heap_mode(
    const char* setting, uint32_t* coop_features_out) {
    if (coop_features_out == nullptr)
        return false;
    if (setting == nullptr || std::strcmp(setting, "game") == 0) {
        *coop_features_out = 0u;
        return true;
    }
    if (std::strcmp(setting, "system") == 0) {
        *coop_features_out = BLUEWAKE_COOP_IDENTITY_ACTOR_SYSTEM_HEAP;
        return true;
    }
    if (std::strcmp(setting, "expanded") == 0) {
        *coop_features_out = BLUEWAKE_COOP_IDENTITY_ACTOR_EXPANDED_HEAP;
        return true;
    }
    if (std::strcmp(setting, "extended") == 0) {
        *coop_features_out = BLUEWAKE_COOP_IDENTITY_ACTOR_EXTENDED_HEAP;
        return true;
    }
    return false;
}

extern "C" bool bluewake_coop_hash_build(const char* host_path,
                                          const char* module_path,
                                          const char* dol_path,
                                          const char* rels_directory,
                                          const char* disc_path,
                                          const char* enabled_mods,
                                          const char* gameplay_options,
                                          uint32_t coop_features,
                                          uint8_t digest_out[32]) {
    if (digest_out == nullptr)
        return false;
    std::array<uint8_t, 32> host_digest{};
    std::array<uint8_t, 32> module_digest{};
    std::array<uint8_t, 32> dol_digest{};
    std::array<uint8_t, 32> rels_digest{};
    std::array<uint8_t, 32> disc_digest{};
    if (!hash_one_file(host_path, host_digest) ||
        !hash_one_file(module_path, module_digest) ||
        !hash_one_file(dol_path, dol_digest) ||
        !hash_directory(rels_directory, rels_digest) ||
        !hash_one_file(disc_path, disc_digest))
        return false;
    wwhd::Sha256 hash;
    static constexpr char label[] = "BlueWake co-op game identity v8";
    hash.update(label, sizeof(label) - 1);
    std::array<uint8_t, 4> encoded_abi{};
    for (unsigned i = 0; i < encoded_abi.size(); ++i)
        encoded_abi[encoded_abi.size() - 1u - i] =
            static_cast<uint8_t>(BLUEWAKE_COOP_HOST_ABI_VERSION >> (i * 8u));
    hash.update(encoded_abi.data(), encoded_abi.size());
    hash.update(host_digest.data(), host_digest.size());
    hash.update(module_digest.data(), module_digest.size());
    hash.update(dol_digest.data(), dol_digest.size());
    hash.update(rels_digest.data(), rels_digest.size());
    hash.update(disc_digest.data(), disc_digest.size());
    // Actor spawning and actor heap placement are local execution choices.
    // In particular, player clients may render remote Links as pose clones
    // while the dedicated simulator keeps native actors for gameplay. Those
    // roles must still agree on the actual game build and gameplay settings.
    const uint32_t shared_features =
        coop_features & ~BLUEWAKE_COOP_IDENTITY_LOCAL_RUNTIME_MASK;
    std::array<uint8_t, 4> encoded_features{};
    for (unsigned i = 0; i < encoded_features.size(); ++i)
        encoded_features[encoded_features.size() - 1u - i] =
            static_cast<uint8_t>(shared_features >> (i * 8u));
    hash.update(encoded_features.data(), encoded_features.size());
    const char* settings[] = {enabled_mods, gameplay_options};
    for (const char* setting : settings) {
        const char* value = setting != nullptr ? setting : "";
        const uint64_t value_size = std::char_traits<char>::length(value);
        std::array<uint8_t, 8> encoded_size{};
        for (unsigned i = 0; i < encoded_size.size(); ++i)
            encoded_size[encoded_size.size() - 1u - i] =
                static_cast<uint8_t>(value_size >> (i * 8u));
        hash.update(encoded_size.data(), encoded_size.size());
        hash.update(value, static_cast<size_t>(value_size));
    }
    const std::string hex = hash.hex();
    if (hex.size() != 64)
        return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < 32; ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0)
            return false;
        digest_out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}
