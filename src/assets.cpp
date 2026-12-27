#include "assets.hpp"
#include <array>
#include <cerrno>
#include <fstream>
#include <memory>
#include <pwd.h>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <vector>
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

// Discovery must be independent of the embedding application's environment.
fs::path account_home() {
    struct passwd entry{};
    struct passwd* result = nullptr;
    std::vector<char> buffer(4096);
    for (;;) {
        const int status = getpwuid_r(geteuid(), &entry, buffer.data(), buffer.size(), &result);
        if (status == ERANGE && buffer.size() < std::size_t{1024} * 1024) {
            buffer.resize(buffer.size() * 2);
            continue;
        }
        if (status != 0 || !result || !entry.pw_dir || !fs::path(entry.pw_dir).is_absolute())
            throw std::runtime_error("Cannot determine account home; use @mini:/absolute/path");
        std::error_code error;
        auto home = fs::canonical(entry.pw_dir, error);
        if (error || !fs::is_directory(home, error))
            throw std::runtime_error("Cannot access account home; use @mini:/absolute/path");
        return home;
    }
}

struct ModelDirectory {
    fs::path path;
    bool verify;
};

ModelDirectory model_directory(const fs::path& requested) {
    constexpr std::string_view prefix = "@mini:";
    const std::string_view name = requested.native();
    if (name != "@mini" && !name.starts_with(prefix)) return {requested, false};
    const fs::path path = name == "@mini" ? mini_directory() : fs::path(name.substr(prefix.size()));
    if (!path.is_absolute()) throw std::runtime_error("Expected @mini:/absolute/path");
    return {fs::weakly_canonical(path), true};
}
} // namespace

fs::path mini_directory() {
#ifdef __APPLE__
    return account_home() / "Library/Caches/kittencpp/mini-en-v1";
#else
    return account_home() / ".cache/kittencpp/mini-en-v1";
#endif
}

fs::path resolve_model(const fs::path& requested) {
    auto [dir, verify] = model_directory(requested);
    if (!verify) return dir;
    for (const auto& asset : mini) {
        const auto file = dir / asset.name;
        if (!fs::is_regular_file(file) || fs::canonical(file) != file || sha256(file) != asset.digest)
            throw std::runtime_error("Missing, linked or corrupt Mini asset: " + file.string());
    }
    return dir;
}

void check_asset_output(const fs::path& requested, const fs::path& output) {
    const auto dir = model_directory(requested).path;
    for (const auto& asset : mini) {
        const auto file = dir / asset.name;
        if (fs::exists(file) && fs::equivalent(file, output))
            throw std::runtime_error("Choose a different WAV path from the model assets");
    }
}
} // namespace kitten
