#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace crackdown2::custom_agent {

enum class P2pPolicy : uint8_t {
  kAuto = 0,
  kPrompt = 1,
  kOff = 2,
};

struct P2pSettings {
  P2pPolicy policy = P2pPolicy::kAuto;
  bool allow_download = true;
  uint32_t max_receive_bytes = 12u * 1024u * 1024u;  // default 12 MiB
};

class CustomAgentP2P {
 public:
  using SendFn = std::function<bool(uint32_t sock, uint32_t addr_token, uint16_t port,
                                    const uint8_t* data, uint32_t len)>;

  static CustomAgentP2P& Instance();

  void Initialize(const std::filesystem::path& user_data_root, const P2pSettings& settings);
  void SetSendCallback(SendFn fn);
  void Shutdown();

  void SetSettings(const P2pSettings& settings);
  P2pSettings GetSettings() const;

  // Called when the local player's active custom agent changes (empty = VANILLA).
  void SetLocalBundle(const std::string& path, bool allow_p2p_share, uint8_t fallback_head,
                      uint8_t fallback_color, uint32_t fallback_argb);
  // Publishes sha256_hex -> file_path for all valid bundles in the user's custom_agents folders
  // so matching remote agents skip P2P download and load locally regardless of allow_download.
  void SetLocalFolderBundles(const std::unordered_map<std::string, std::string>& sha_to_path);
  // Called when the local player's live XUID/slot or armor_lv updates.
  void UpdateLocalIdentity(uint64_t xuid, uint8_t player_slot);
  void UpdateLocalArmorLevel(uint8_t armor_lv);

  // Called from hooks_live.cpp on non-CD2A game traffic (recvfrom & sendto).
  void NotePeerEndpoint(uint32_t sock, uint32_t addr_token, uint16_t port);
  void OnSocketClosed(uint32_t sock);

  // Called from TryRecvFromLiveless. Returns true if packet starts with "CD2A" and was consumed.
  bool HandleIncomingDatagram(uint32_t sock, uint32_t addr_token, uint16_t port,
                              const uint8_t* data, uint32_t len);

  // Resolves a remote peer's ready-to-render cached bundle path (empty if none/downloading/VANILLA).
  bool HasReadyRemoteBundles() const {
    return ready_remote_count_.load(std::memory_order_acquire) != 0u;
  }
  bool ResolveRemoteBundle(uint64_t peer_xuid, uint8_t player_slot, std::string& out_path,
                           bool& out_is_p2p_cache, uint8_t& out_armor_lv, bool& out_has_armor_lv);

 private:
  CustomAgentP2P() = default;
  ~CustomAgentP2P();

  struct PeerEndpoint {
    uint32_t sock = 0;
    uint32_t addr_token = 0;
    uint16_t port = 0;
    int64_t last_seen_ms = 0;
    bool cd2a_capable = false;
    uint32_t announce_attempts = 0;
    int64_t last_announce_ms = 0;
    uint64_t remote_xuid = 0;
    uint8_t remote_slot = 0xFFu;
  };

  struct RemoteDownload {
    std::string sha256_hex;
    uint8_t sha256_raw[32]{};
    uint32_t total_bytes = 0;
    uint16_t chunk_size = 1024;
    uint32_t total_chunks = 0;
    std::vector<uint8_t> data;
    std::vector<uint8_t> received;   // 0=missing, 1=received
    std::vector<int64_t> sent_ms;    // per-chunk request timestamp
    uint32_t received_count = 0;
    int64_t start_ms = 0;
    int64_t last_progress_ms = 0;
    uint32_t peer_addr_token = 0;
    uint32_t peer_sock = 0;
    uint16_t peer_port = 0;
    bool failed = false;
  };

  struct RemoteAgentState {
    uint64_t xuid = 0;
    uint8_t player_slot = 0xFFu;
    uint32_t peer_addr_token = 0;
    std::string sha256_hex;
    uint32_t bundle_bytes = 0;
    uint8_t fallback_head = 0;
    uint8_t fallback_color = 0;
    uint32_t fallback_argb = 0xFF273B61u;
    uint8_t armor_lv = 0;
    bool has_armor_lv = false;
    std::string ready_path;
    bool ready_is_p2p_cache = false;
    int64_t last_update_ms = 0;
  };

  void WorkerLoop();
  void HandleAnnounce(const PeerEndpoint& ep, const uint8_t* p, uint32_t len);
  void HandleRequest(const PeerEndpoint& ep, const uint8_t* p, uint32_t len);
  void HandleChunk(const PeerEndpoint& ep, const uint8_t* p, uint32_t len);
  void HandleState(const PeerEndpoint& ep, const uint8_t* p, uint32_t len);
  void HandleCancel(const PeerEndpoint& ep, const uint8_t* p, uint32_t len);

  void SendAnnounceTo(const PeerEndpoint& ep);
  void SendStateTo(const PeerEndpoint& ep);
  void SendRequest(const PeerEndpoint& ep, const uint8_t sha256[32], uint32_t start_chunk,
                   uint16_t count);
  void SendCancel(const PeerEndpoint& ep, const uint8_t sha256[32], uint8_t reason);
  bool SendRaw(const PeerEndpoint& ep, const std::vector<uint8_t>& pkt);

  bool FindLocalCachedBundleLocked(const std::string& sha256_hex, std::string& out_path,
                                   bool& out_is_p2p_cache) const;
  void FinalizeDownloadLocked(const std::string& sha256_hex, RemoteDownload& dl);
  void BindReadyBundleToShaLocked(const std::string& sha256_hex, const std::string& path,
                                  bool is_p2p_cache);

  mutable std::mutex mu_;
  bool initialized_ = false;
  std::filesystem::path user_data_root_;
  std::filesystem::path cache_dir_;
  P2pSettings settings_{};
  SendFn send_fn_;

  // Local shared bundle payload (empty if VANILLA, disallowed, or > max_receive_bytes).
  std::string local_path_;
  std::string local_sha256_hex_;
  uint8_t local_sha256_raw_[32]{};
  std::vector<uint8_t> local_bytes_;
  bool local_shareable_ = false;
  std::unordered_map<std::string, std::string> local_folder_bundles_;
  uint8_t local_fallback_head_ = 0;
  uint8_t local_fallback_color_ = 0;
  uint32_t local_fallback_argb_ = 0xFF273B61u;
  uint64_t local_xuid_ = 0;
  uint8_t local_slot_ = 0xFFu;
  uint8_t local_armor_lv_ = 0;
  uint8_t last_sent_armor_lv_ = 0xFFu;

  std::unordered_map<uint32_t, PeerEndpoint> peers_;  // keyed by addr_token (0xAB0000nn)
  std::unordered_map<std::string, RemoteDownload> downloads_;
  std::unordered_map<std::string, std::string> rejected_sha_;  // sha -> reason (avoids retry loop)
  std::vector<RemoteAgentState> remote_states_;
  std::atomic<uint32_t> ready_remote_count_{0u};

  std::atomic<bool> stop_{false};
  std::thread worker_;
};

}  // namespace crackdown2::custom_agent
