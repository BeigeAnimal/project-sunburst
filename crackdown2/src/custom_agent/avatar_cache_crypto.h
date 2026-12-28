#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace crackdown2::custom_agent {

inline constexpr uint32_t kDefaultMaxCacheFiles = 64u;
inline constexpr uint64_t kDefaultMaxCacheBytes = 256ull * 1024ull * 1024ull;

struct ScopedWipeBytes {
  std::vector<uint8_t>& buf;
  ~ScopedWipeBytes();
};

// Returns true if path ends in ".cd2cache" (case-insensitive).
bool IsSealedCachePath(const std::string& path);

// Returns true if raw bytes begin with the "CD2C" sealed cache magic header.
bool HasSealedCacheMagic(const uint8_t* data, size_t size);

// Initializes or loads the per-user DPAPI-wrapped master cache key under cache_dir/.cachekey.
// If the key file is missing or unreadable, removes orphaned *.cd2cache files and generates a new key.
bool InitAvatarCacheCrypto(const std::filesystem::path& cache_dir, std::string& out_error);

// Encrypts plaintext bundle bytes with AES-256-GCM (per-file derived key + fresh 96-bit nonce +
// authenticated header) and writes atomically to dst (.cd2cache).
bool SealAndWriteCacheFile(const std::filesystem::path& dst, const std::vector<uint8_t>& plaintext,
                           const uint8_t expected_sha256[32], std::string& out_error);

// Verifies header, AES-256-GCM authentication tag, and SHA-256 of a cached .cd2cache file without
// retaining plaintext in memory.
bool VerifyCacheFile(const std::filesystem::path& path, const std::string& expected_sha256_hex,
                     uint32_t max_plain_bytes);

// Decrypts and authenticates a .cd2cache file directly into memory (never writes plaintext to disk).
// Callers must wipe out_plaintext immediately after parsing (e.g., via ScopedWipeBytes).
bool UnsealCacheFile(const std::filesystem::path& path, uint32_t max_plain_bytes,
                     const std::string& expected_sha256_hex, std::vector<uint8_t>& out_plaintext,
                     std::string& out_error);

// Removes legacy plaintext *.cd2agent and stale *.part files from cache_dir, and evicts oldest
// *.cd2cache entries if the cache exceeds max_files or max_bytes.
void PruneAvatarCacheDir(const std::filesystem::path& cache_dir,
                         uint32_t max_files = kDefaultMaxCacheFiles,
                         uint64_t max_bytes = kDefaultMaxCacheBytes);

}  // namespace crackdown2::custom_agent
