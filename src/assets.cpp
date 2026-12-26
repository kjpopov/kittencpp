#include "assets.hpp"
#include <array>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace kitten {
namespace fs = std::filesystem;
namespace {
struct Asset {
    const char* name;
    std::string_view digest;
};
constexpr Asset mini[] = {
#include "mini.inc"
};

std::string sha256(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open asset: " + file.string());
    std::array<unsigned char, 32> digest{};
#ifdef __APPLE__
    CC_SHA256_CTX hash;
    if (!CC_SHA256_Init(&hash)) throw std::runtime_error("Cannot initialize SHA-256");
#else
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!hash || EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) != 1)
        throw std::runtime_error("Cannot initialize SHA-256");
#endif
    std::array<char, 65536> buffer;
    while (input) {
        input.read(buffer.data(), buffer.size());
#ifdef __APPLE__
        if (!CC_SHA256_Update(&hash, buffer.data(), static_cast<CC_LONG>(input.gcount())))
#else
        if (EVP_DigestUpdate(hash.get(), buffer.data(), static_cast<size_t>(input.gcount())) != 1)
#endif
            throw std::runtime_error("Cannot update SHA-256");
    }
    if (input.bad() || !input.eof()) throw std::runtime_error("Cannot read asset: " + file.string());
#ifdef __APPLE__
    if (!CC_SHA256_Final(digest.data(), &hash))
#else
    if (EVP_DigestFinal_ex(hash.get(), digest.data(), nullptr) != 1)
#endif
        throw std::runtime_error("Cannot finish SHA-256");
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    for (auto byte : digest) {
        result += hex[byte >> 4U];
        result += hex[byte & 15U];
    }
    return result;
}

fs::path absolute_env(const char* name) {
    const auto* value = std::getenv(name);
    if (!value || !*value) return {};
    fs::path path(value);
    if (!path.is_absolute()) throw std::runtime_error(std::string(name) + " must be an absolute path");
    return path;
}
} // namespace

fs::path mini_directory() {
    if (auto dir = absolute_env("KITTEN_MODEL_DIR"); !dir.empty()) return dir;
    auto cache = absolute_env("XDG_CACHE_HOME");
    if (cache.empty()) {
        auto home = absolute_env("HOME");
        if (home.empty()) throw std::runtime_error("Set KITTEN_MODEL_DIR to the installed Mini directory");
#ifdef __APPLE__
        cache = home / "Library/Caches";
#else
        cache = home / ".cache";
#endif
    }
    return cache / "kittencpp/mini-en-v1";
}

fs::path resolve_model(const fs::path& requested) {
    if (requested != "@mini") return requested;
    auto dir = mini_directory();
    for (const auto& asset : mini) {
        const auto file = dir / asset.name;
        if (!fs::is_regular_file(file) || sha256(file) != asset.digest)
            throw std::runtime_error("Missing or corrupt Mini asset: " + file.string());
    }
    return dir;
}

void check_asset_output(const fs::path& requested, const fs::path& output) {
    const auto dir = requested == "@mini" ? mini_directory() : requested;
    for (const auto& asset : mini) {
        const auto file = dir / asset.name;
        if (fs::exists(file) && fs::equivalent(file, output))
            throw std::runtime_error("Choose a different WAV path from the model assets");
    }
}
} // namespace kitten
