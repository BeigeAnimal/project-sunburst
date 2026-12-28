#include "custom_agent/avatar_cache_crypto.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include "custom_agent/cd2agent_bundle.h"

namespace crackdown2::custom_agent {

namespace {

constexpr uint8_t kCacheMagic[4] = {'C', 'D', '2', 'C'};
constexpr uint32_t kCacheVersion = 1u;
constexpr uint8_t kKeyMagic[4] = {'C', 'D', '2', 'K'};
constexpr uint32_t kKeyVersion = 1u;
constexpr uint32_t kHeaderAadBytes = 44u;   // magic(4) + ver(4) + plain_size(4) + sha256(32)
constexpr uint32_t kNonceBytes = 12u;
constexpr uint32_t kTagBytes = 16u;
constexpr uint32_t kHeaderBytes = kHeaderAadBytes + kNonceBytes + kTagBytes;  // 72 bytes
constexpr uint32_t kMasterKeyBytes = 32u;
constexpr const char* kKeyFileName = ".cachekey";
constexpr uint8_t kDpapiEntropy[] = "Crackdown2.ProjectSunburst.AvatarCache.v1";
constexpr uint8_t kSubkeyDomain[] = "CD2CacheFileKeyV1";

std::mutex g_key_mu;
bool g_key_loaded = false;
uint8_t g_master_key[kMasterKeyBytes]{};
std::filesystem::path g_key_cache_dir;

void WipeMemory(void* p, size_t n) {
  if (p && n > 0u) SecureZeroMemory(p, n);
}

inline uint32_t RdU32(const uint8_t* p) {
  uint32_t v = 0u;
  std::memcpy(&v, p, 4u);
  return v;
}

inline void WrU32(uint8_t* p, uint32_t v) {
  std::memcpy(p, &v, 4u);
}

std::string LowerExt(const std::filesystem::path& p) {
  std::string ext = p.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

bool WriteAtomicRaw(const std::filesystem::path& dst, const uint8_t* data, size_t size) {
  std::error_code ec;
  if (dst.has_parent_path()) std::filesystem::create_directories(dst.parent_path(), ec);
  const std::string tmp = dst.string() + ".part";
  {
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!ofs.good()) return false;
  }
  const std::wstring wtmp = std::filesystem::path(tmp).wstring();
  const std::wstring wdst = dst.wstring();
  if (!MoveFileExW(wtmp.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    std::filesystem::remove(tmp, ec);
    return false;
  }
  return true;
}

bool FillRandomBytes(uint8_t* dst, ULONG len) {
  return BCryptGenRandom(nullptr, dst, len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool TryLoadWrappedKey(const std::filesystem::path& key_path, uint8_t out_key[kMasterKeyBytes]) {
  std::error_code ec;
  const auto sz = std::filesystem::file_size(key_path, ec);
  if (ec || sz < 16u || sz > 16384u) return false;
  std::ifstream ifs(key_path, std::ios::binary);
  if (!ifs.is_open()) return false;
  std::vector<uint8_t> blob(static_cast<size_t>(sz));
  if (!ifs.read(reinterpret_cast<char*>(blob.data()), static_cast<std::streamsize>(sz))) {
    return false;
  }
  if (std::memcmp(blob.data(), kKeyMagic, 4u) != 0 || RdU32(blob.data() + 4u) != kKeyVersion) {
    return false;
  }
  const uint32_t enc_len = RdU32(blob.data() + 8u);
  if (enc_len == 0u || 12u + static_cast<size_t>(enc_len) > blob.size()) return false;

  DATA_BLOB in_blob{};
  in_blob.cbData = enc_len;
  in_blob.pbData = blob.data() + 12u;
  DATA_BLOB entropy{};
  entropy.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1u);
  entropy.pbData = const_cast<BYTE*>(kDpapiEntropy);
  DATA_BLOB out_blob{};
  if (!CryptUnprotectData(&in_blob, nullptr, &entropy, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
    return false;
  }
  const bool ok = (out_blob.cbData == kMasterKeyBytes && out_blob.pbData != nullptr);
  if (ok) std::memcpy(out_key, out_blob.pbData, kMasterKeyBytes);
  if (out_blob.pbData) {
    WipeMemory(out_blob.pbData, out_blob.cbData);
    LocalFree(out_blob.pbData);
  }
  return ok;
}

bool SaveWrappedKey(const std::filesystem::path& key_path, const uint8_t key[kMasterKeyBytes]) {
  DATA_BLOB in_blob{};
  in_blob.cbData = kMasterKeyBytes;
  in_blob.pbData = const_cast<BYTE*>(key);
  DATA_BLOB entropy{};
  entropy.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1u);
  entropy.pbData = const_cast<BYTE*>(kDpapiEntropy);
  DATA_BLOB out_blob{};
  if (!CryptProtectData(&in_blob, L"CD2AvatarCacheKey", &entropy, nullptr, nullptr,
                        CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
    return false;
  }
  std::vector<uint8_t> file_buf(12u + out_blob.cbData);
  std::memcpy(file_buf.data(), kKeyMagic, 4u);
  WrU32(file_buf.data() + 4u, kKeyVersion);
  WrU32(file_buf.data() + 8u, out_blob.cbData);
  std::memcpy(file_buf.data() + 12u, out_blob.pbData, out_blob.cbData);
  LocalFree(out_blob.pbData);
  const bool ok = WriteAtomicRaw(key_path, file_buf.data(), file_buf.size());
  if (ok) {
    SetFileAttributesW(key_path.wstring().c_str(), FILE_ATTRIBUTE_HIDDEN);
  }
  return ok;
}

void RemoveAllCacheFiles(const std::filesystem::path& cache_dir) {
  std::error_code ec;
  if (!std::filesystem::is_directory(cache_dir, ec) || ec) return;
  for (const auto& entry : std::filesystem::directory_iterator(cache_dir, ec)) {
    std::error_code eec;
    if (!entry.is_regular_file(eec) || eec) continue;
    const std::string ext = LowerExt(entry.path());
    if (ext == ".cd2cache" || ext == ".cd2agent" || ext == ".part") {
      std::filesystem::remove(entry.path(), eec);
    }
  }
}

bool EnsureKeyLoadedLocked(const std::filesystem::path& cache_dir, bool allow_create,
                           std::string& out_error) {
  if (g_key_loaded && (cache_dir.empty() || g_key_cache_dir == cache_dir)) return true;
  if (cache_dir.empty()) {
    out_error = "avatar cache key not initialized";
    return false;
  }
  const auto key_path = cache_dir / kKeyFileName;
  uint8_t tmp[kMasterKeyBytes]{};
  if (TryLoadWrappedKey(key_path, tmp)) {
    std::memcpy(g_master_key, tmp, kMasterKeyBytes);
    WipeMemory(tmp, sizeof(tmp));
    g_key_cache_dir = cache_dir;
    g_key_loaded = true;
    return true;
  }
  if (!allow_create) {
    out_error = "avatar cache key missing or invalid";
    return false;
  }
  // Old cached blobs cannot be decrypted without the original DPAPI-wrapped key; clear them cleanly.
  RemoveAllCacheFiles(cache_dir);
  if (!FillRandomBytes(tmp, kMasterKeyBytes)) {
    out_error = "BCryptGenRandom failed generating cache key";
    return false;
  }
  if (!SaveWrappedKey(key_path, tmp)) {
    WipeMemory(tmp, sizeof(tmp));
    out_error = "DPAPI failed protecting avatar cache key";
    return false;
  }
  std::memcpy(g_master_key, tmp, kMasterKeyBytes);
  WipeMemory(tmp, sizeof(tmp));
  g_key_cache_dir = cache_dir;
  g_key_loaded = true;
  return true;
}

bool DeriveFileKeyLocked(const uint8_t sha256_raw[32], uint8_t out_key[32]) {
  uint8_t material[kMasterKeyBytes + 32u + sizeof(kSubkeyDomain) - 1u]{};
  std::memcpy(material, g_master_key, kMasterKeyBytes);
  std::memcpy(material + kMasterKeyBytes, sha256_raw, 32u);
  std::memcpy(material + kMasterKeyBytes + 32u, kSubkeyDomain, sizeof(kSubkeyDomain) - 1u);
  const bool ok = ComputeSha256Raw(material, sizeof(material), out_key);
  WipeMemory(material, sizeof(material));
  return ok;
}

bool Aes256GcmCrypt(bool encrypt, const uint8_t key[32], const uint8_t nonce[kNonceBytes],
                    const uint8_t* aad, uint32_t aad_len, const uint8_t* input, uint32_t input_len,
                    uint8_t* output, uint8_t tag[kTagBytes]) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
  struct AlgGuard {
    BCRYPT_ALG_HANDLE h;
    ~AlgGuard() { if (h) BCryptCloseAlgorithmProvider(h, 0); }
  } ag{alg};

  if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                        reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                        sizeof(BCRYPT_CHAIN_MODE_GCM), 0) != 0) {
    return false;
  }
  DWORD obj_len = 0u, got = 0u;
  if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len),
                        sizeof(obj_len), &got, 0) != 0 ||
      obj_len == 0u || obj_len > 65536u) {
    return false;
  }
  std::vector<uint8_t> key_obj(obj_len);
  BCRYPT_KEY_HANDLE hkey = nullptr;
  if (BCryptGenerateSymmetricKey(alg, &hkey, key_obj.data(), obj_len, const_cast<PUCHAR>(key), 32u,
                                 0) != 0) {
    WipeMemory(key_obj.data(), key_obj.size());
    return false;
  }
  struct KeyGuard {
    BCRYPT_KEY_HANDLE h;
    std::vector<uint8_t>& obj;
    ~KeyGuard() {
      if (h) BCryptDestroyKey(h);
      WipeMemory(obj.data(), obj.size());
    }
  } kg{hkey, key_obj};

  BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
  BCRYPT_INIT_AUTH_MODE_INFO(info);
  info.pbNonce = const_cast<PUCHAR>(nonce);
  info.cbNonce = kNonceBytes;
  info.pbAuthData = const_cast<PUCHAR>(aad);
  info.cbAuthData = aad_len;
  info.pbTag = tag;
  info.cbTag = kTagBytes;

  ULONG out_len = 0u;
  NTSTATUS st = 0;
  if (encrypt) {
    st = BCryptEncrypt(hkey, const_cast<PUCHAR>(input), input_len, &info, nullptr, 0, output,
                       input_len, &out_len, 0);
  } else {
    st = BCryptDecrypt(hkey, const_cast<PUCHAR>(input), input_len, &info, nullptr, 0, output,
                       input_len, &out_len, 0);
  }
  return st == 0 && out_len == input_len;
}

}  // namespace

ScopedWipeBytes::~ScopedWipeBytes() {
  if (!buf.empty()) WipeMemory(buf.data(), buf.size());
  buf.clear();
}

bool IsSealedCachePath(const std::string& path) {
  if (path.size() < 9u) return false;
  return LowerExt(std::filesystem::path(path)) == ".cd2cache";
}

bool HasSealedCacheMagic(const uint8_t* data, size_t size) {
  return data && size >= 4u && std::memcmp(data, kCacheMagic, 4u) == 0;
}

bool InitAvatarCacheCrypto(const std::filesystem::path& cache_dir, std::string& out_error) {
  std::error_code ec;
  std::filesystem::create_directories(cache_dir, ec);
  std::lock_guard<std::mutex> lock(g_key_mu);
  return EnsureKeyLoadedLocked(cache_dir, /*allow_create=*/true, out_error);
}

bool SealAndWriteCacheFile(const std::filesystem::path& dst, const std::vector<uint8_t>& plaintext,
                           const uint8_t expected_sha256[32], std::string& out_error) {
  if (plaintext.empty() || plaintext.size() > kMaxLocalArchiveBytes) {
    out_error = "cache plaintext size out of bounds";
    return false;
  }
  uint8_t file_key[32]{};
  {
    std::lock_guard<std::mutex> lock(g_key_mu);
    if (!EnsureKeyLoadedLocked(dst.parent_path(), /*allow_create=*/true, out_error)) {
      return false;
    }
    if (!DeriveFileKeyLocked(expected_sha256, file_key)) {
      out_error = "failed deriving cache file key";
      return false;
    }
  }
  uint8_t nonce[kNonceBytes]{};
  if (!FillRandomBytes(nonce, kNonceBytes)) {
    WipeMemory(file_key, sizeof(file_key));
    out_error = "failed generating GCM nonce";
    return false;
  }

  std::vector<uint8_t> out(kHeaderBytes + plaintext.size());
  std::memcpy(out.data() + 0u, kCacheMagic, 4u);
  WrU32(out.data() + 4u, kCacheVersion);
  WrU32(out.data() + 8u, static_cast<uint32_t>(plaintext.size()));
  std::memcpy(out.data() + 12u, expected_sha256, 32u);
  std::memcpy(out.data() + kHeaderAadBytes, nonce, kNonceBytes);

  uint8_t tag[kTagBytes]{};
  const bool ok = Aes256GcmCrypt(
      /*encrypt=*/true, file_key, nonce, out.data(), kHeaderAadBytes, plaintext.data(),
      static_cast<uint32_t>(plaintext.size()), out.data() + kHeaderBytes, tag);
  WipeMemory(file_key, sizeof(file_key));
  if (!ok) {
    out_error = "AES-256-GCM encryption failed";
    return false;
  }
  std::memcpy(out.data() + kHeaderAadBytes + kNonceBytes, tag, kTagBytes);
  if (!WriteAtomicRaw(dst, out.data(), out.size())) {
    out_error = "failed writing sealed cache file";
    return false;
  }
  return true;
}

bool UnsealCacheFile(const std::filesystem::path& path, uint32_t max_plain_bytes,
                     const std::string& expected_sha256_hex, std::vector<uint8_t>& out_plaintext,
                     std::string& out_error) {
  out_plaintext.clear();
  std::error_code ec;
  const auto fsize = std::filesystem::file_size(path, ec);
  if (ec || fsize <= kHeaderBytes ||
      fsize > static_cast<uint64_t>(kHeaderBytes) + max_plain_bytes) {
    out_error = "cache file size out of bounds";
    return false;
  }
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs.is_open()) {
    out_error = "cannot open cache file";
    return false;
  }
  std::vector<uint8_t> sealed(static_cast<size_t>(fsize));
  if (!ifs.read(reinterpret_cast<char*>(sealed.data()), static_cast<std::streamsize>(fsize))) {
    out_error = "failed reading cache file";
    return false;
  }
  if (!HasSealedCacheMagic(sealed.data(), sealed.size()) ||
      RdU32(sealed.data() + 4u) != kCacheVersion) {
    out_error = "bad cache header/version";
    return false;
  }
  const uint32_t plain_size = RdU32(sealed.data() + 8u);
  if (plain_size == 0u || plain_size > max_plain_bytes ||
      static_cast<uint64_t>(kHeaderBytes) + plain_size != sealed.size()) {
    out_error = "cache payload size mismatch";
    return false;
  }
  const uint8_t* hdr_sha = sealed.data() + 12u;
  if (!expected_sha256_hex.empty() && BytesToHexLower(hdr_sha, 32u) != expected_sha256_hex) {
    out_error = "cache header hash mismatch";
    return false;
  }

  uint8_t file_key[32]{};
  {
    std::lock_guard<std::mutex> lock(g_key_mu);
    if (!EnsureKeyLoadedLocked(path.parent_path(), /*allow_create=*/false, out_error)) {
      return false;
    }
    if (!DeriveFileKeyLocked(hdr_sha, file_key)) {
      out_error = "failed deriving cache file key";
      return false;
    }
  }

  const uint8_t* nonce = sealed.data() + kHeaderAadBytes;
  uint8_t tag[kTagBytes]{};
  std::memcpy(tag, sealed.data() + kHeaderAadBytes + kNonceBytes, kTagBytes);

  std::vector<uint8_t> plain(plain_size);
  const bool ok = Aes256GcmCrypt(
      /*encrypt=*/false, file_key, nonce, sealed.data(), kHeaderAadBytes,
      sealed.data() + kHeaderBytes, plain_size, plain.data(), tag);
  WipeMemory(file_key, sizeof(file_key));
  if (!ok) {
    WipeMemory(plain.data(), plain.size());
    out_error = "cache integrity check failed (AES-GCM mismatch)";
    return false;
  }

  uint8_t actual_sha[32]{};
  if (!ComputeSha256Raw(plain.data(), plain.size(), actual_sha) ||
      std::memcmp(actual_sha, hdr_sha, 32u) != 0) {
    WipeMemory(plain.data(), plain.size());
    out_error = "cache plaintext SHA-256 mismatch";
    return false;
  }

  out_plaintext = std::move(plain);
  return true;
}

bool VerifyCacheFile(const std::filesystem::path& path, const std::string& expected_sha256_hex,
                     uint32_t max_plain_bytes) {
  std::vector<uint8_t> tmp;
  ScopedWipeBytes guard{tmp};
  std::string err;
  return UnsealCacheFile(path, max_plain_bytes, expected_sha256_hex, tmp, err);
}

void PruneAvatarCacheDir(const std::filesystem::path& cache_dir, uint32_t max_files,
                         uint64_t max_bytes) {
  std::error_code ec;
  if (!std::filesystem::is_directory(cache_dir, ec) || ec) return;

  struct CacheEntry {
    std::filesystem::path path;
    uint64_t size = 0u;
    std::filesystem::file_time_type mtime{};
  };
  std::vector<CacheEntry> entries;

  for (const auto& entry : std::filesystem::directory_iterator(cache_dir, ec)) {
    std::error_code eec;
    if (!entry.is_regular_file(eec) || eec) continue;
    const std::string ext = LowerExt(entry.path());
    // Purge any legacy plaintext .cd2agent bundles or incomplete .part files from the cache folder.
    if (ext == ".cd2agent" || ext == ".part") {
      std::filesystem::remove(entry.path(), eec);
      continue;
    }
    if (ext != ".cd2cache") continue;
    CacheEntry ce{};
    ce.path = entry.path();
    ce.size = entry.file_size(eec);
    ce.mtime = entry.last_write_time(eec);
    if (!eec) entries.push_back(std::move(ce));
  }

  std::sort(entries.begin(), entries.end(),
            [](const CacheEntry& a, const CacheEntry& b) { return a.mtime > b.mtime; });
  uint64_t total_bytes = 0u;
  for (size_t i = 0; i < entries.size(); ++i) {
    if (i >= max_files || total_bytes + entries[i].size > max_bytes) {
      std::error_code rec;
      std::filesystem::remove(entries[i].path, rec);
    } else {
      total_bytes += entries[i].size;
    }
  }
}

}  // namespace crackdown2::custom_agent
