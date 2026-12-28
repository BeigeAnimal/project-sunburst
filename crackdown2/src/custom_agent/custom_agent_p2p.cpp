#include "custom_agent/custom_agent_p2p.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <tuple>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "cd2_log.h"
#include "custom_agent/avatar_cache_crypto.h"
#include "custom_agent/cd2agent_bundle.h"

namespace crackdown2::custom_agent {

namespace {

constexpr uint8_t kMagic[4] = {'C', 'D', '2', 'A'};
constexpr uint8_t kProtoVersion = 1u;
constexpr uint8_t kMsgAnnounce = 0x01u;
constexpr uint8_t kMsgRequest = 0x02u;
constexpr uint8_t kMsgChunk = 0x03u;
constexpr uint8_t kMsgState = 0x04u;
constexpr uint8_t kMsgCancel = 0x05u;

constexpr uint16_t kDefaultChunkSize = 1024u;
constexpr uint16_t kMaxChunkSize = 1100u;
constexpr uint32_t kMaxInFlightChunks = 16u;
constexpr int64_t kChunkRetryMs = 400;
constexpr int64_t kDownloadTimeoutMs = 20000;
constexpr int64_t kAnnounceRetryMs = 3000;
constexpr int64_t kAnnounceHeartbeatMs = 10000;
constexpr uint32_t kMaxUnackedAnnounces = 5u;
constexpr int64_t kPeerStaleMs = 60000;
constexpr uint32_t kMaxChunksPerTickSend = 16u;  // ~16 KB / 20 ms ≈ 800 KB/s pacing cap

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline void WrU16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(static_cast<uint8_t>(x & 0xFFu));
  v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
}

inline void WrU32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFFu));
}

inline void WrU64(std::vector<uint8_t>& v, uint64_t x) {
  for (int i = 0; i < 8; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFFu));
}

inline uint16_t RdU16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t RdU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t RdU64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[i]) << (i * 8);
  return v;
}

inline void BeginPacket(std::vector<uint8_t>& pkt, uint8_t msg_id) {
  pkt.clear();
  pkt.reserve(64);
  pkt.insert(pkt.end(), kMagic, kMagic + 4);
  pkt.push_back(kProtoVersion);
  pkt.push_back(msg_id);
  pkt.push_back(0u);
  pkt.push_back(0u);
}

void WipeVec(std::vector<uint8_t>& v) {
  if (!v.empty()) SecureZeroMemory(v.data(), v.size());
  v.clear();
}

}  // namespace

CustomAgentP2P& CustomAgentP2P::Instance() {
  static CustomAgentP2P inst;
  return inst;
}

CustomAgentP2P::~CustomAgentP2P() {
  Shutdown();
}

void CustomAgentP2P::Initialize(const std::filesystem::path& user_data_root,
                                const P2pSettings& settings) {
  std::lock_guard<std::mutex> lock(mu_);
  user_data_root_ = user_data_root;
  cache_dir_ = user_data_root_ / "custom_agents_cache";
  settings_ = settings;
  if (settings_.max_receive_bytes == 0 || settings_.max_receive_bytes > kMaxLocalArchiveBytes) {
    settings_.max_receive_bytes = kMaxP2pArchiveBytes;
  }
  std::error_code ec;
  std::filesystem::create_directories(cache_dir_, ec);
  std::string crypto_err;
  if (!InitAvatarCacheCrypto(cache_dir_, crypto_err)) {
    REXLOG_WARN("CustomAgentP2P: cache encryption init failed: {}", crypto_err);
  }
  PruneAvatarCacheDir(cache_dir_, kDefaultMaxCacheFiles, kDefaultMaxCacheBytes);
  initialized_ = true;
  if (!worker_.joinable()) {
    stop_.store(false, std::memory_order_release);
    worker_ = std::thread(&CustomAgentP2P::WorkerLoop, this);
  }
  REXLOG_INFO("CustomAgentP2P: initialized (policy={}, dl={}, cap={} MiB, cache='{}')",
              static_cast<unsigned>(settings_.policy), settings_.allow_download ? 1 : 0,
              settings_.max_receive_bytes / (1024u * 1024u), cache_dir_.string());
}

void CustomAgentP2P::SetSendCallback(SendFn fn) {
  std::lock_guard<std::mutex> lock(mu_);
  send_fn_ = std::move(fn);
}

void CustomAgentP2P::Shutdown() {
  stop_.store(true, std::memory_order_release);
  if (worker_.joinable()) worker_.join();
  std::lock_guard<std::mutex> lock(mu_);
  peers_.clear();
  for (auto& [k, dl] : downloads_) WipeVec(dl.data);
  downloads_.clear();
  remote_states_.clear();
  WipeVec(local_bytes_);
  send_fn_ = nullptr;
}

void CustomAgentP2P::SetSettings(const P2pSettings& settings) {
  std::vector<std::pair<PeerEndpoint, std::array<uint8_t, 32>>> to_cancel;
  {
    std::lock_guard<std::mutex> lock(mu_);
    settings_ = settings;
    if (!settings_.allow_download || settings_.policy == P2pPolicy::kOff) {
      for (auto& [sha, dl] : downloads_) {
        PeerEndpoint ep{};
        ep.sock = dl.peer_sock;
        ep.addr_token = dl.peer_addr_token;
        ep.port = dl.peer_port;
        std::array<uint8_t, 32> raw{};
        std::memcpy(raw.data(), dl.sha256_raw, 32);
        to_cancel.emplace_back(ep, raw);
        WipeVec(dl.data);
      }
      downloads_.clear();
      for (auto& rs : remote_states_) {
        if (rs.ready_is_p2p_cache) {
          rs.ready_path.clear();
          rs.ready_is_p2p_cache = false;
        }
      }
    } else {
      for (auto& rs : remote_states_) {
        if (rs.ready_path.empty() && rs.bundle_bytes > 0u && !rs.sha256_hex.empty()) {
          std::string ready;
          bool is_cache = false;
          if (FindLocalCachedBundleLocked(rs.sha256_hex, ready, is_cache)) {
            rs.ready_path = std::move(ready);
            rs.ready_is_p2p_cache = is_cache;
          }
        }
      }
    }
    uint32_t ready = 0u;
    for (const auto& rs : remote_states_) {
      if (!rs.ready_path.empty()) ++ready;
    }
    ready_remote_count_.store(ready, std::memory_order_release);
    REXLOG_INFO("CustomAgentP2P: settings updated (policy={}, dl={}, cap={} MiB)",
                static_cast<unsigned>(settings_.policy), settings_.allow_download ? 1 : 0,
                settings_.max_receive_bytes / (1024u * 1024u));
  }
  for (const auto& [ep, sha] : to_cancel) SendCancel(ep, sha.data(), 0u);
}

void CustomAgentP2P::SetLocalFolderBundles(
    const std::unordered_map<std::string, std::string>& sha_to_path) {
  std::vector<std::pair<PeerEndpoint, std::array<uint8_t, 32>>> to_cancel;
  {
    std::lock_guard<std::mutex> lock(mu_);
    local_folder_bundles_ = sha_to_path;
    for (const auto& [sha, path] : local_folder_bundles_) {
      if (auto it = downloads_.find(sha); it != downloads_.end()) {
        PeerEndpoint ep{};
        ep.sock = it->second.peer_sock;
        ep.addr_token = it->second.peer_addr_token;
        ep.port = it->second.peer_port;
        std::array<uint8_t, 32> raw{};
        std::memcpy(raw.data(), it->second.sha256_raw, 32);
        to_cancel.emplace_back(ep, raw);
        WipeVec(it->second.data);
        downloads_.erase(it);
      }
      BindReadyBundleToShaLocked(sha, path, /*is_p2p_cache=*/false);
    }
  }
  for (const auto& [ep, sha] : to_cancel) SendCancel(ep, sha.data(), 0u);
}

P2pSettings CustomAgentP2P::GetSettings() const {
  std::lock_guard<std::mutex> lock(mu_);
  return settings_;
}

void CustomAgentP2P::SetLocalBundle(const std::string& path, bool allow_p2p_share,
                                    uint8_t fallback_head, uint8_t fallback_color,
                                    uint32_t fallback_argb) {
  std::vector<PeerEndpoint> notify_peers;
  {
    std::lock_guard<std::mutex> lock(mu_);
    local_fallback_head_ = std::min<uint8_t>(fallback_head, 3u);
    local_fallback_color_ = std::min<uint8_t>(fallback_color, 3u);
    local_fallback_argb_ = fallback_argb;

    if (path.empty()) {
      const bool had_local = !local_path_.empty() || local_shareable_;
      local_path_.clear();
      local_sha256_hex_.clear();
      std::memset(local_sha256_raw_, 0, sizeof(local_sha256_raw_));
      WipeVec(local_bytes_);
      local_shareable_ = false;
      if (had_local) {
        REXLOG_INFO("CustomAgentP2P: local bundle cleared (sharing VANILLA)");
      }
    } else if (path != local_path_ || allow_p2p_share != local_shareable_) {
      local_path_ = path;
      local_sha256_hex_.clear();
      std::memset(local_sha256_raw_, 0, sizeof(local_sha256_raw_));
      WipeVec(local_bytes_);
      local_shareable_ = false;
      if (allow_p2p_share) {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) {
          REXLOG_WARN("CustomAgentP2P: cannot open local bundle '{}' for P2P sharing", path);
        } else {
          const auto sz = ifs.tellg();
          if (sz > 0 && static_cast<uint64_t>(sz) <= settings_.max_receive_bytes) {
            std::vector<uint8_t> raw(static_cast<size_t>(sz));
            ifs.seekg(0, std::ios::beg);
            if (!ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
              REXLOG_WARN("CustomAgentP2P: failed reading local bundle '{}'", path);
            } else if (!ComputeSha256Raw(raw.data(), raw.size(), local_sha256_raw_)) {
              REXLOG_WARN("CustomAgentP2P: failed hashing local bundle '{}'", path);
            } else {
              local_sha256_hex_ = BytesToHexLower(local_sha256_raw_, 32);
              local_bytes_ = std::move(raw);
              local_shareable_ = true;
              REXLOG_INFO("CustomAgentP2P: local bundle armed '{}' ({} B, sha256={})", path,
                          local_bytes_.size(), local_sha256_hex_.substr(0, 12));
            }
          } else if (sz > 0) {
            REXLOG_INFO("CustomAgentP2P: local bundle exceeds {} MiB share cap; sharing vanilla fallback",
                        settings_.max_receive_bytes / (1024u * 1024u));
          } else {
            REXLOG_WARN("CustomAgentP2P: local bundle '{}' is empty", path);
          }
        }
      } else {
        REXLOG_INFO("CustomAgentP2P: local bundle '{}' has allow_p2p_share=false; sharing VANILLA",
                    path);
      }
    }

    const int64_t now = NowMs();
    for (auto& [tok, ep] : peers_) {
      ep.announce_attempts = 1u;
      ep.last_announce_ms = now;
      notify_peers.push_back(ep);
    }
  }
  for (const auto& ep : notify_peers) SendAnnounceTo(ep);
}

void CustomAgentP2P::UpdateLocalIdentity(uint64_t xuid, uint8_t player_slot) {
  std::lock_guard<std::mutex> lock(mu_);
  if (xuid != 0) local_xuid_ = xuid;
  if (player_slot < 16u) local_slot_ = player_slot;
}

void CustomAgentP2P::UpdateLocalArmorLevel(uint8_t armor_lv) {
  const uint8_t clamped = std::min<uint8_t>(armor_lv, 4u);
  std::vector<PeerEndpoint> targets;
  {
    std::lock_guard<std::mutex> lock(mu_);
    local_armor_lv_ = clamped;
    if (clamped == last_sent_armor_lv_) return;
    last_sent_armor_lv_ = clamped;
    for (const auto& [tok, ep] : peers_) {
      if (ep.cd2a_capable) targets.push_back(ep);
    }
  }
  for (const auto& ep : targets) SendStateTo(ep);
}

void CustomAgentP2P::NotePeerEndpoint(uint32_t sock, uint32_t addr_token, uint16_t port) {
  if (!sock || !addr_token || !port) return;
  if ((addr_token & 0xFF000000u) != 0xAB000000u) return;
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_) return;
  auto& ep = peers_[addr_token];
  const bool is_new = (ep.addr_token == 0u);
  ep.sock = sock;
  ep.addr_token = addr_token;
  ep.port = port;
  ep.last_seen_ms = NowMs();
  if (is_new) {
    ep.announce_attempts = 0u;
    ep.last_announce_ms = 0;
    REXLOG_INFO("CustomAgentP2P: discovered peer token={:08X} sock={} port={}",
                addr_token, sock, port);
  }
}

void CustomAgentP2P::OnSocketClosed(uint32_t sock) {
  std::lock_guard<std::mutex> lock(mu_);
  for (auto it = peers_.begin(); it != peers_.end();) {
    if (it->second.sock == sock) it = peers_.erase(it);
    else ++it;
  }
  for (auto it = downloads_.begin(); it != downloads_.end();) {
    if (it->second.peer_sock == sock) {
      WipeVec(it->second.data);
      it = downloads_.erase(it);
    } else {
      ++it;
    }
  }
}

bool CustomAgentP2P::SendRaw(const PeerEndpoint& ep, const std::vector<uint8_t>& pkt) {
  SendFn fn;
  {
    std::lock_guard<std::mutex> lock(mu_);
    fn = send_fn_;
  }
  if (!fn || !ep.sock || !ep.addr_token || !ep.port) return false;
  return fn(ep.sock, ep.addr_token, ep.port, pkt.data(), static_cast<uint32_t>(pkt.size()));
}

void CustomAgentP2P::SendAnnounceTo(const PeerEndpoint& ep) {
  std::vector<uint8_t> pkt;
  uint32_t out_bytes = 0u;
  uint8_t out_slot = 0xFFu;
  uint64_t out_xuid = 0ull;
  std::string out_sha;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (settings_.policy == P2pPolicy::kOff) return;
    out_bytes = local_shareable_ ? static_cast<uint32_t>(local_bytes_.size()) : 0u;
    out_slot = local_slot_;
    out_xuid = local_xuid_;
    out_sha = local_sha256_hex_.empty() ? std::string("000000000000")
                                        : local_sha256_hex_.substr(0, 12);
    BeginPacket(pkt, kMsgAnnounce);
    pkt.push_back(local_slot_);
    pkt.insert(pkt.end(), local_sha256_raw_, local_sha256_raw_ + 32);
    WrU32(pkt, out_bytes);
    WrU16(pkt, kDefaultChunkSize);
    pkt.push_back(local_fallback_head_);
    pkt.push_back(local_fallback_color_);
    WrU32(pkt, local_fallback_argb_);
    pkt.push_back(local_armor_lv_);
    WrU64(pkt, local_xuid_);
  }
  const bool ok = SendRaw(ep, pkt);
  struct SentSig {
    uint32_t bytes = 0xFFFFFFFFu;
    uint8_t slot = 0xFEu;
    uint64_t xuid = 0ull;
    bool ok = false;
    std::string sha;
  };
  static std::mutex s_sig_mu;
  static std::unordered_map<uint32_t, SentSig> s_last_sent;
  bool log_it = false;
  {
    std::lock_guard<std::mutex> lock(s_sig_mu);
    auto& prev = s_last_sent[ep.addr_token];
    if (prev.bytes != out_bytes || prev.slot != out_slot || prev.xuid != out_xuid ||
        prev.ok != ok || prev.sha != out_sha) {
      prev = SentSig{out_bytes, out_slot, out_xuid, ok, out_sha};
      log_it = true;
    }
  }
  if (log_it) {
    REXLOG_INFO(
        "CustomAgentP2P: sent ANNOUNCE to {:08X}:{} sock={} bytes={} sha={} slot={} xuid={:016X} ok={}",
        ep.addr_token, ep.port, ep.sock, out_bytes, out_sha, out_slot, out_xuid, ok ? 1 : 0);
  }
}

void CustomAgentP2P::SendStateTo(const PeerEndpoint& ep) {
  std::vector<uint8_t> pkt;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (settings_.policy == P2pPolicy::kOff) return;
    BeginPacket(pkt, kMsgState);
    pkt.push_back(local_slot_);
    pkt.insert(pkt.end(), local_sha256_raw_, local_sha256_raw_ + 32);
    pkt.push_back(local_armor_lv_);
    pkt.push_back(0u);  // morph_override_count
    WrU64(pkt, local_xuid_);
  }
  SendRaw(ep, pkt);
}

void CustomAgentP2P::SendRequest(const PeerEndpoint& ep, const uint8_t sha256[32],
                                 uint32_t start_chunk, uint16_t count) {
  std::vector<uint8_t> pkt;
  BeginPacket(pkt, kMsgRequest);
  pkt.insert(pkt.end(), sha256, sha256 + 32);
  WrU32(pkt, start_chunk);
  WrU16(pkt, count);
  SendRaw(ep, pkt);
}

void CustomAgentP2P::SendCancel(const PeerEndpoint& ep, const uint8_t sha256[32],
                                uint8_t reason) {
  std::vector<uint8_t> pkt;
  BeginPacket(pkt, kMsgCancel);
  pkt.insert(pkt.end(), sha256, sha256 + 32);
  pkt.push_back(reason);
  SendRaw(ep, pkt);
}

bool CustomAgentP2P::HandleIncomingDatagram(uint32_t sock, uint32_t addr_token, uint16_t port,
                                            const uint8_t* data, uint32_t len) {
  if (!data || len < 8u || std::memcmp(data, kMagic, 4) != 0) return false;
  if (data[4] != kProtoVersion) return true;  // swallow unknown CD2A version

  PeerEndpoint ep{};
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!initialized_ || settings_.policy == P2pPolicy::kOff) return true;
    auto& slot = peers_[addr_token];
    slot.sock = sock;
    slot.addr_token = addr_token;
    slot.port = port;
    slot.last_seen_ms = NowMs();
    slot.cd2a_capable = true;
    ep = slot;
  }

  const uint8_t msg_id = data[5];
  const uint8_t* payload = data + 8;
  const uint32_t plen = len - 8u;
  switch (msg_id) {
    case kMsgAnnounce:
      HandleAnnounce(ep, payload, plen);
      break;
    case kMsgRequest:
      HandleRequest(ep, payload, plen);
      break;
    case kMsgChunk:
      HandleChunk(ep, payload, plen);
      break;
    case kMsgState:
      HandleState(ep, payload, plen);
      break;
    case kMsgCancel:
      HandleCancel(ep, payload, plen);
      break;
    default:
      break;
  }
  return true;
}

bool CustomAgentP2P::FindLocalCachedBundleLocked(const std::string& sha256_hex,
                                                 std::string& out_path,
                                                 bool& out_is_p2p_cache) const {
  if (local_shareable_ && sha256_hex == local_sha256_hex_ && !local_path_.empty()) {
    out_path = local_path_;
    out_is_p2p_cache = false;
    return true;
  }
  if (auto it = local_folder_bundles_.find(sha256_hex); it != local_folder_bundles_.end()) {
    std::error_code ec;
    if (!it->second.empty() && std::filesystem::is_regular_file(it->second, ec) && !ec) {
      out_path = it->second;
      out_is_p2p_cache = false;
      return true;
    }
  }
  if (settings_.allow_download && !cache_dir_.empty()) {
    const auto cand = cache_dir_ / (sha256_hex + ".cd2cache");
    if (VerifyCacheFile(cand, sha256_hex, settings_.max_receive_bytes)) {
      out_path = cand.string();
      out_is_p2p_cache = true;
      return true;
    }
  }
  return false;
}

void CustomAgentP2P::BindReadyBundleToShaLocked(const std::string& sha256_hex,
                                                const std::string& path, bool is_p2p_cache) {
  for (auto& rs : remote_states_) {
    if (rs.sha256_hex == sha256_hex) {
      rs.ready_path = path;
      rs.ready_is_p2p_cache = is_p2p_cache;
    }
  }
  uint32_t ready = 0u;
  for (const auto& rs : remote_states_) {
    if (!rs.ready_path.empty()) ++ready;
  }
  ready_remote_count_.store(ready, std::memory_order_release);
}

void CustomAgentP2P::HandleAnnounce(const PeerEndpoint& ep, const uint8_t* p, uint32_t len) {
  if (len < 46u) return;
  const uint8_t player_slot = p[0];
  const uint8_t* sha_raw = p + 1;
  const std::string sha_hex = BytesToHexLower(sha_raw, 32);
  const uint32_t bundle_bytes = RdU32(p + 33);
  const uint16_t chunk_sz = std::clamp<uint16_t>(RdU16(p + 37), 256u, kMaxChunkSize);
  const uint8_t fb_head = std::min<uint8_t>(p[39], 3u);
  const uint8_t fb_color = std::min<uint8_t>(p[40], 3u);
  const uint32_t fb_argb = RdU32(p + 41);
  const uint8_t armor_lv = std::min<uint8_t>(p[45], 4u);
  const uint64_t sender_xuid = (len >= 54u) ? RdU64(p + 46) : 0ull;

  bool should_reply_announce = false;
  uint8_t cancel_reason = 0xFFu;
  uint32_t req_count = 0u;
  uint32_t req_total_chunks = 0u;

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (auto pit = peers_.find(ep.addr_token); pit != peers_.end()) {
      pit->second.remote_xuid = sender_xuid;
      pit->second.remote_slot = player_slot;
      if (pit->second.announce_attempts == 0u) {
        pit->second.announce_attempts = 1u;
        pit->second.last_announce_ms = NowMs();
        should_reply_announce = true;
      }
    }

    RemoteAgentState* rs = nullptr;
    for (auto& s : remote_states_) {
      if ((sender_xuid != 0 && s.xuid == sender_xuid) ||
          (sender_xuid == 0 && s.peer_addr_token == ep.addr_token)) {
        rs = &s;
        break;
      }
    }
    const bool created_state = (rs == nullptr);
    if (!rs) {
      remote_states_.push_back(RemoteAgentState{});
      rs = &remote_states_.back();
    }
    const bool state_changed =
        created_state || rs->xuid != sender_xuid || rs->player_slot != player_slot ||
        rs->sha256_hex != sha_hex || rs->bundle_bytes != bundle_bytes;
    rs->xuid = sender_xuid;
    rs->player_slot = player_slot;
    rs->peer_addr_token = ep.addr_token;
    if (rs->sha256_hex != sha_hex) {
      rs->ready_path.clear();
      rs->ready_is_p2p_cache = false;
    }
    rs->sha256_hex = sha_hex;
    rs->bundle_bytes = bundle_bytes;
    rs->fallback_head = fb_head;
    rs->fallback_color = fb_color;
    rs->fallback_argb = fb_argb;
    rs->armor_lv = armor_lv;
    rs->has_armor_lv = true;
    rs->last_update_ms = NowMs();

    if (bundle_bytes == 0u) {
      rs->ready_path.clear();
      rs->ready_is_p2p_cache = false;
      uint32_t rcnt = 0u;
      for (const auto& s : remote_states_) if (!s.ready_path.empty()) ++rcnt;
      ready_remote_count_.store(rcnt, std::memory_order_release);
      if (state_changed) {
        REXLOG_INFO("CustomAgentP2P: peer {:08X} (xuid={:016X}, slot={}) using VANILLA",
                    ep.addr_token, sender_xuid, player_slot);
      }
    } else {
      std::string ready;
      bool is_cache = false;
      if (FindLocalCachedBundleLocked(sha_hex, ready, is_cache)) {
        const bool was_unbound = rs->ready_path.empty();
        rs->ready_path = ready;
        rs->ready_is_p2p_cache = is_cache;
        uint32_t rcnt = 0u;
        for (const auto& s : remote_states_) if (!s.ready_path.empty()) ++rcnt;
        ready_remote_count_.store(rcnt, std::memory_order_release);
        if (state_changed || was_unbound) {
          REXLOG_INFO("CustomAgentP2P: peer {:08X} (xuid={:016X}, slot={}) bound {} bundle {} (skipping download)",
                      ep.addr_token, sender_xuid, player_slot,
                      is_cache ? "cached" : "local", sha_hex.substr(0, 12));
        }
      } else if (bundle_bytes > settings_.max_receive_bytes) {
        rs->ready_path.clear();
        rejected_sha_[sha_hex] = "over_cap";
        cancel_reason = 1u;
        REXLOG_WARN("CustomAgentP2P: peer {:08X} bundle {} ({} B) exceeds cap",
                    ep.addr_token, sha_hex.substr(0, 12), bundle_bytes);
      } else if (settings_.policy == P2pPolicy::kAuto && settings_.allow_download) {
        if (rejected_sha_.contains(sha_hex)) {
          if (state_changed) {
            REXLOG_INFO("CustomAgentP2P: skipping previously rejected bundle {} ({})",
                        sha_hex.substr(0, 12), rejected_sha_[sha_hex]);
          }
        } else if (!downloads_.contains(sha_hex)) {
          RemoteDownload dl{};
          dl.sha256_hex = sha_hex;
          std::memcpy(dl.sha256_raw, sha_raw, 32);
          dl.total_bytes = bundle_bytes;
          dl.chunk_size = chunk_sz;
          dl.total_chunks = (bundle_bytes + chunk_sz - 1u) / chunk_sz;
          dl.data.resize(bundle_bytes);
          dl.received.assign(dl.total_chunks, 0u);
          dl.sent_ms.assign(dl.total_chunks, 0);
          dl.start_ms = NowMs();
          dl.last_progress_ms = dl.start_ms;
          dl.peer_addr_token = ep.addr_token;
          dl.peer_sock = ep.sock;
          dl.peer_port = ep.port;
          req_total_chunks = dl.total_chunks;
          req_count = std::min<uint32_t>(kMaxInFlightChunks, dl.total_chunks);
          for (uint32_t i = 0; i < req_count; ++i) dl.sent_ms[i] = dl.start_ms;
          downloads_.emplace(sha_hex, std::move(dl));
          REXLOG_INFO("CustomAgentP2P: downloading {} ({} B, {} chunks) from peer {:08X} (xuid={:016X}, slot={})",
                      sha_hex.substr(0, 12), bundle_bytes, req_total_chunks, ep.addr_token,
                      sender_xuid, player_slot);
        }
      } else {
        rs->ready_path.clear();
        cancel_reason = 0u;
        if (state_changed) {
          REXLOG_INFO("CustomAgentP2P: ignoring peer {:08X} bundle {} (policy={}, dl={})",
                      ep.addr_token, sha_hex.substr(0, 12),
                      static_cast<unsigned>(settings_.policy), settings_.allow_download ? 1 : 0);
        }
      }
    }
  }

  if (should_reply_announce) SendAnnounceTo(ep);
  if (cancel_reason != 0xFFu) SendCancel(ep, sha_raw, cancel_reason);
  if (req_count > 0u) SendRequest(ep, sha_raw, 0u, static_cast<uint16_t>(req_count));
}

void CustomAgentP2P::HandleRequest(const PeerEndpoint& ep, const uint8_t* p, uint32_t len) {
  if (len < 38u) return;
  const std::string sha_hex = BytesToHexLower(p, 32);
  const uint32_t start_chunk = RdU32(p + 32);
  const uint16_t count = std::min<uint16_t>(RdU16(p + 36), static_cast<uint16_t>(kMaxChunksPerTickSend));

  std::vector<std::vector<uint8_t>> packets;
  bool can_serve = false;
  bool sha_match = false;
  uint32_t local_sz = 0u;
  {
    std::lock_guard<std::mutex> lock(mu_);
    can_serve = local_shareable_ && !local_bytes_.empty();
    sha_match = (sha_hex == local_sha256_hex_);
    local_sz = static_cast<uint32_t>(local_bytes_.size());
    if (can_serve && sha_match) {
      const uint32_t total = local_sz;
      const uint32_t total_chunks = (total + kDefaultChunkSize - 1u) / kDefaultChunkSize;
      for (uint16_t i = 0; i < count; ++i) {
        const uint32_t ci = start_chunk + i;
        if (ci >= total_chunks) break;
        const uint32_t off = ci * kDefaultChunkSize;
        const uint16_t dlen =
            static_cast<uint16_t>(std::min<uint32_t>(kDefaultChunkSize, total - off));
        std::vector<uint8_t> pkt;
        BeginPacket(pkt, kMsgChunk);
        pkt.insert(pkt.end(), local_sha256_raw_, local_sha256_raw_ + 32);
        WrU32(pkt, ci);
        WrU16(pkt, dlen);
        pkt.insert(pkt.end(), local_bytes_.begin() + static_cast<ptrdiff_t>(off),
                   local_bytes_.begin() + static_cast<ptrdiff_t>(off + dlen));
        packets.push_back(std::move(pkt));
      }
    }
  }
  uint32_t sent_ok = 0u;
  for (const auto& pkt : packets) {
    if (SendRaw(ep, pkt)) ++sent_ok;
  }
  if (start_chunk == 0u || !can_serve || !sha_match || sent_ok != packets.size()) {
    REXLOG_INFO(
        "CustomAgentP2P: REQUEST from {:08X} sha={} start={} count={} serve={} match={} local_bytes={} sent={}/{}",
        ep.addr_token, sha_hex.substr(0, 12), start_chunk, count, can_serve ? 1 : 0,
        sha_match ? 1 : 0, local_sz, sent_ok, packets.size());
  }
}

void CustomAgentP2P::FinalizeDownloadLocked(const std::string& sha256_hex, RemoteDownload& dl) {
  uint8_t digest[32]{};
  if (!ComputeSha256Raw(dl.data.data(), dl.data.size(), digest) ||
      BytesToHexLower(digest, 32) != sha256_hex) {
    REXLOG_WARN("CustomAgentP2P: SHA-256 mismatch on downloaded bundle {}",
                sha256_hex.substr(0, 12));
    rejected_sha_[sha256_hex] = "bad_hash";
    dl.failed = true;
    WipeVec(dl.data);
    return;
  }

  const auto dst = cache_dir_ / (sha256_hex + ".cd2cache");

  // Validate directly in memory against tighter P2P safety caps (never write plaintext zip to disk).
  Cd2AgentBundle test_b{};
  std::string err;
  if (!LoadCd2AgentBundleFromMemory(dl.data.data(), dl.data.size(), dst.string(), test_b, err,
                                    /*p2p_mode=*/true)) {
    REXLOG_WARN("CustomAgentP2P: rejected downloaded bundle {}: {}",
                sha256_hex.substr(0, 12), err);
    rejected_sha_[sha256_hex] = "invalid";
    dl.failed = true;
    WipeVec(dl.data);
    return;
  }

  if (!SealAndWriteCacheFile(dst, dl.data, digest, err)) {
    REXLOG_WARN("CustomAgentP2P: failed sealing cached bundle '{}': {}", dst.string(), err);
    dl.failed = true;
    WipeVec(dl.data);
    return;
  }
  WipeVec(dl.data);
  PruneAvatarCacheDir(cache_dir_, kDefaultMaxCacheFiles, kDefaultMaxCacheBytes);

  BindReadyBundleToShaLocked(sha256_hex, dst.string(), /*is_p2p_cache=*/true);
  REXLOG_INFO("CustomAgentP2P: verified & sealed cache '{}' ({} B) -> hot-binding remote agent",
              sha256_hex.substr(0, 12), dl.total_bytes);
}

void CustomAgentP2P::HandleChunk(const PeerEndpoint& ep, const uint8_t* p, uint32_t len) {
  if (len < 38u) return;
  const std::string sha_hex = BytesToHexLower(p, 32);
  const uint32_t ci = RdU32(p + 32);
  const uint16_t dlen = RdU16(p + 36);
  if (dlen == 0u || 38u + dlen > len) return;

  bool send_bad_hash = false;
  uint8_t sha_copy[32]{};
  std::memcpy(sha_copy, p, 32);
  uint32_t next_start = 0u;
  uint16_t next_count = 0u;

  {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = downloads_.find(sha_hex);
    if (it == downloads_.end()) return;
    auto& dl = it->second;
    if (ci >= dl.total_chunks) return;
    const uint32_t off = ci * dl.chunk_size;
    if (off + dlen > dl.total_bytes) return;

    if (!dl.received[ci]) {
      std::memcpy(dl.data.data() + off, p + 38, dlen);
      dl.received[ci] = 1u;
      ++dl.received_count;
      dl.last_progress_ms = NowMs();
    }

    if (dl.received_count >= dl.total_chunks) {
      FinalizeDownloadLocked(sha_hex, dl);
      send_bad_hash = dl.failed;
      WipeVec(dl.data);
      downloads_.erase(it);
    } else {
      // Request next contiguous missing window cleanly.
      uint32_t inflight = 0u;
      const int64_t now = NowMs();
      for (uint32_t i = 0; i < dl.total_chunks; ++i) {
        if (!dl.received[i] && dl.sent_ms[i] != 0 && (now - dl.sent_ms[i]) < kChunkRetryMs) {
          ++inflight;
        }
      }
      if (inflight < kMaxInFlightChunks) {
        const uint32_t need = kMaxInFlightChunks - inflight;
        uint32_t start = dl.total_chunks;
        uint16_t cnt = 0;
        for (uint32_t i = 0; i < dl.total_chunks && cnt < need; ++i) {
          if (!dl.received[i] && (dl.sent_ms[i] == 0 || (now - dl.sent_ms[i]) >= kChunkRetryMs)) {
            if (start == dl.total_chunks) {
              start = i;
              cnt = 1;
              dl.sent_ms[i] = now;
            } else if (i == start + cnt) {
              ++cnt;
              dl.sent_ms[i] = now;
            } else {
              break;
            }
          }
        }
        next_start = start;
        next_count = cnt;
      }
    }
  }

  if (send_bad_hash) SendCancel(ep, sha_copy, 3u);
  if (next_count > 0u) SendRequest(ep, sha_copy, next_start, next_count);
}

void CustomAgentP2P::HandleState(const PeerEndpoint& ep, const uint8_t* p, uint32_t len) {
  if (len < 35u) return;
  const uint8_t slot = p[0];
  const std::string sha_hex = BytesToHexLower(p + 1, 32);
  const uint8_t armor_lv = std::min<uint8_t>(p[33], 4u);
  const uint8_t ov_count = p[34];
  const uint32_t xuid_off = 35u + static_cast<uint32_t>(ov_count) * 4u;
  const uint64_t sender_xuid = (len >= xuid_off + 8u) ? RdU64(p + xuid_off) : 0ull;

  std::lock_guard<std::mutex> lock(mu_);
  for (auto& s : remote_states_) {
    if ((sender_xuid != 0 && s.xuid == sender_xuid) ||
        (sender_xuid == 0 && s.peer_addr_token == ep.addr_token)) {
      s.player_slot = slot;
      s.armor_lv = armor_lv;
      s.has_armor_lv = true;
      s.last_update_ms = NowMs();
      if (!sha_hex.empty() && s.sha256_hex.empty()) s.sha256_hex = sha_hex;
      break;
    }
  }
}

void CustomAgentP2P::HandleCancel(const PeerEndpoint& /*ep*/, const uint8_t* p, uint32_t len) {
  if (len < 33u) return;
  const std::string sha_hex = BytesToHexLower(p, 32);
  const uint8_t reason = p[32];
  std::lock_guard<std::mutex> lock(mu_);
  if (auto it = downloads_.find(sha_hex); it != downloads_.end()) {
    WipeVec(it->second.data);
    downloads_.erase(it);
  }
  REXLOG_INFO("CustomAgentP2P: received CANCEL for {} (reason={})", sha_hex.substr(0, 12), reason);
}

bool CustomAgentP2P::ResolveRemoteBundle(uint64_t peer_xuid, uint8_t player_slot,
                                         std::string& out_path, bool& out_is_p2p_cache,
                                         uint8_t& out_armor_lv, bool& out_has_armor_lv) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_ || settings_.policy == P2pPolicy::kOff) return false;
  for (const auto& s : remote_states_) {
    const bool match =
        (peer_xuid != 0 && s.xuid != 0 && s.xuid == peer_xuid) ||
        (s.xuid == 0 && s.player_slot != 0xFFu && s.player_slot == player_slot);
    if (!match) continue;
    if (s.ready_path.empty()) return false;
    if (s.ready_is_p2p_cache && !settings_.allow_download) return false;
    out_path = s.ready_path;
    out_is_p2p_cache = s.ready_is_p2p_cache;
    out_armor_lv = s.armor_lv;
    out_has_armor_lv = s.has_armor_lv;
    return true;
  }
  return false;
}

void CustomAgentP2P::WorkerLoop() {
  while (!stop_.load(std::memory_order_acquire)) {
    std::vector<PeerEndpoint> to_announce;
    std::vector<std::tuple<PeerEndpoint, std::array<uint8_t, 32>, uint32_t, uint16_t>> to_request;
    std::vector<std::pair<PeerEndpoint, std::array<uint8_t, 32>>> to_timeout;
    bool busy = false;

    {
      std::lock_guard<std::mutex> lock(mu_);
      const int64_t now = NowMs();

      for (auto it = peers_.begin(); it != peers_.end();) {
        auto& ep = it->second;
        if ((now - ep.last_seen_ms) > kPeerStaleMs) {
          it = peers_.erase(it);
          continue;
        }
        if (settings_.policy != P2pPolicy::kOff) {
          if (!ep.cd2a_capable && ep.announce_attempts < kMaxUnackedAnnounces &&
              (ep.last_announce_ms == 0 || (now - ep.last_announce_ms) >= kAnnounceRetryMs)) {
            ep.last_announce_ms = now;
            ++ep.announce_attempts;
            to_announce.push_back(ep);
          } else if (ep.cd2a_capable && (now - ep.last_announce_ms) >= kAnnounceHeartbeatMs) {
            ep.last_announce_ms = now;
            to_announce.push_back(ep);
          }
        }
        ++it;
      }

      for (auto it = downloads_.begin(); it != downloads_.end();) {
        auto& dl = it->second;
        busy = true;
        PeerEndpoint ep{};
        ep.sock = dl.peer_sock;
        ep.addr_token = dl.peer_addr_token;
        ep.port = dl.peer_port;
        if ((now - dl.last_progress_ms) >= kDownloadTimeoutMs) {
          std::array<uint8_t, 32> sha{};
          std::memcpy(sha.data(), dl.sha256_raw, 32);
          to_timeout.emplace_back(ep, sha);
          REXLOG_WARN("CustomAgentP2P: timed out downloading {}", dl.sha256_hex.substr(0, 12));
          WipeVec(dl.data);
          it = downloads_.erase(it);
          continue;
        }
        uint32_t start = dl.total_chunks;
        uint16_t cnt = 0;
        for (uint32_t i = 0; i < dl.total_chunks && cnt < kMaxInFlightChunks; ++i) {
          if (!dl.received[i] && (dl.sent_ms[i] == 0 || (now - dl.sent_ms[i]) >= kChunkRetryMs)) {
            if (start == dl.total_chunks) {
              start = i;
              cnt = 1;
              dl.sent_ms[i] = now;
            } else if (i == start + cnt) {
              ++cnt;
              dl.sent_ms[i] = now;
            } else {
              break;
            }
          }
        }
        if (cnt > 0u) {
          std::array<uint8_t, 32> sha{};
          std::memcpy(sha.data(), dl.sha256_raw, 32);
          to_request.emplace_back(ep, sha, start, cnt);
        }
        ++it;
      }
    }

    for (const auto& ep : to_announce) SendAnnounceTo(ep);
    for (const auto& [ep, sha] : to_timeout) SendCancel(ep, sha.data(), 2u);
    for (const auto& [ep, sha, start, cnt] : to_request) SendRequest(ep, sha.data(), start, cnt);

    std::this_thread::sleep_for(std::chrono::milliseconds(busy ? 20 : 100));
  }
}

}  // namespace crackdown2::custom_agent
