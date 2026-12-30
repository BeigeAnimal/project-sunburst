// crackdown2 - host-side custom agent draw interception hooks (local + co-op remote peers)
// Zero overhead when CD2_CUSTOM_AGENT, local selection, and remote P2P bundles are off.

#include "generated/default/crackdown2_init.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

#include <rex/memory/endian.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>

#include "cd2_log.h"
#include "custom_agent/custom_agent_p2p.h"
#include "custom_agent/custom_agent_registry.h"
#include "custom_agent/custom_agent_renderer.h"

namespace {

constexpr uint32_t kViewIdxAddr = 0x8309CF28u;
constexpr uint32_t kLocalPlayerPtrAddr = 0x83800F88u;
constexpr uint32_t kSlotAgentsTableAddr = 0x83800A80u;  // cAgent* [16]
constexpr uint32_t kPeerTableAddr = 0x8392A838u;        // PeerEntry[16], stride 0x100
constexpr uint32_t kLocalPeerPtrAddr = 0x8392B958u;
constexpr uint32_t kIsClientFlagAddr = 0x8392B960u;
constexpr uint32_t kFrontEndAgentVt = 0x821621E8u;

inline bool ValidGuest(uint32_t ea, uint32_t size = 4u) {
  return ea >= 0x00010000u && ea < 0xF0000000u && (0xF0000000u - ea) >= size;
}

inline uint8_t Ld8(uint8_t* base, uint32_t ea) {
  return ValidGuest(ea, 1u) ? base[ea] : 0u;
}

inline uint32_t Ld32(uint8_t* base, uint32_t ea) {
  return ValidGuest(ea, 4u) ? rex::memory::load_and_swap<uint32_t>(base + ea) : 0u;
}

inline void St32(uint8_t* base, uint32_t ea, uint32_t val) {
  if (ValidGuest(ea, 4u)) rex::memory::store_and_swap<uint32_t>(base + ea, val);
}

inline uint64_t Ld64(uint8_t* base, uint32_t ea) {
  return ValidGuest(ea, 8u) ? rex::memory::load_and_swap<uint64_t>(base + ea) : 0ull;
}

inline float LdF32(uint8_t* base, uint32_t ea) {
  return std::bit_cast<float>(Ld32(base, ea));
}

std::mutex g_local_mu;
uint32_t g_preview_obj = 0u;

void NoteFrontEndAgentObj(uint8_t* base, uint32_t agent) {
  if (!ValidGuest(agent, 256u)) return;
  if (Ld32(base, agent) != kFrontEndAgentVt) return;
  const uint32_t obj244 = Ld32(base, agent + 244u);
  if (!obj244) return;
  std::lock_guard<std::mutex> lock(g_local_mu);
  if (g_preview_obj != obj244) {
    g_preview_obj = obj244;
    REXLOG_INFO("CustomAgent: tracking preview agent={:08X} obj244={:08X}", agent, obj244);
  }
}

uint32_t ResolveLocalGameplayAgent(uint8_t* base) {
  const uint32_t player = Ld32(base, kLocalPlayerPtrAddr);
  if (!ValidGuest(player, 140u)) return 0u;
  const uint32_t holder = Ld32(base, player + 136u);
  return (holder >= 28u) ? (holder - 28u) : 0u;
}

uint32_t ResolveLocalGameplayObj(uint8_t* base) {
  const uint32_t agent = ResolveLocalGameplayAgent(base);
  return (agent && ValidGuest(agent, 256u)) ? Ld32(base, agent + 244u) : 0u;
}

void PushLocalIdentity(uint8_t* base) {
  const uint32_t lp = Ld32(base, kLocalPeerPtrAddr);
  if (!ValidGuest(lp, 96u)) return;
  const uint8_t is_client = Ld8(base, kIsClientFlagAddr);
  const uint8_t raw_slot = Ld8(base, lp + 42u);
  const uint8_t local_slot = is_client ? (raw_slot != 255u ? raw_slot : 0u) : raw_slot;
  const uint64_t local_xuid = Ld64(base, lp + 88u);
  crackdown2::custom_agent::CustomAgentP2P::Instance().UpdateLocalIdentity(local_xuid, local_slot);
}

// Resolves whether `obj` belongs to the local player/preview or a remote co-op player slot.
bool MatchDrawObject(uint8_t* base, uint32_t obj, bool& out_is_local, uint8_t& out_slot,
                     uint64_t& out_xuid, uint32_t& out_agent) {
  out_is_local = false;
  out_slot = 0xFFu;
  out_xuid = 0ull;
  out_agent = 0u;

  {
    std::lock_guard<std::mutex> lock(g_local_mu);
    if (g_preview_obj != 0u && obj == g_preview_obj) {
      out_is_local = true;
      return true;
    }
  }

  const uint32_t local_agent = ResolveLocalGameplayAgent(base);
  if (local_agent && ValidGuest(local_agent, 256u) && Ld32(base, local_agent + 244u) == obj) {
    out_is_local = true;
    out_agent = local_agent;
    return true;
  }

  // Check co-op slot table 0x83800A80[0..15] -> cAgent+1356 -> PeerEntry[slot]+88 (XUID).
  const uint32_t lp = Ld32(base, kLocalPeerPtrAddr);
  const uint8_t is_client = Ld8(base, kIsClientFlagAddr);
  const uint8_t lp_slot = ValidGuest(lp, 44u) ? Ld8(base, lp + 42u) : 255u;
  const uint8_t local_slot = is_client ? (lp_slot != 255u ? lp_slot : 0u) : lp_slot;

  for (uint32_t slot = 0u; slot < 16u; ++slot) {
    const uint32_t agent = Ld32(base, kSlotAgentsTableAddr + slot * 4u);
    if (!agent || !ValidGuest(agent, 256u)) continue;
    if (Ld32(base, agent + 244u) != obj) continue;
    out_agent = agent;
    out_slot = static_cast<uint8_t>(slot);
    if (agent == local_agent || (local_slot != 255u && slot == local_slot)) {
      out_is_local = true;
      return true;
    }
    const uint32_t peer_ea = kPeerTableAddr + (slot << 8);
    if (ValidGuest(peer_ea, 96u)) {
      out_xuid = Ld64(base, peer_ea + 88u);
    }
    return true;
  }
  return false;
}

uint32_t ComputeRemoteArmorLevel(uint8_t* base, uint32_t agent, uint32_t view_slot_lv,
                                 uint8_t p2p_lv, bool has_p2p_lv) {
  if (has_p2p_lv) return std::min<uint32_t>(p2p_lv, 4u);
  if (view_slot_lv > 0u && view_slot_lv <= 4u) return view_slot_lv;
  // Fallback to max replicated skill level (fields 70..75 at cAgent+11605..11610).
  if (agent && ValidGuest(agent + 11605u, 6u)) {
    uint32_t max_lv = 1u;
    for (uint32_t i = 0u; i < 6u; ++i) {
      const uint32_t lv = Ld8(base, agent + 11605u + i);
      if (lv >= 1u && lv <= 5u && lv > max_lv) max_lv = lv;
    }
    return max_lv - 1u;
  }
  return 0u;
}

std::mutex g_diag_mu;
int64_t g_last_coop_scan_ms = 0;
std::string g_last_coop_snapshot;
std::unordered_map<uint32_t, uint64_t> g_logged_match_sig;

void LogCoopTableIfChanged(uint8_t* base) {
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
  {
    std::lock_guard<std::mutex> lock(g_diag_mu);
    if ((now_ms - g_last_coop_scan_ms) < 500) return;
    g_last_coop_scan_ms = now_ms;
  }

  const uint32_t local_agent = ResolveLocalGameplayAgent(base);
  const uint32_t local_obj =
      (local_agent && ValidGuest(local_agent, 256u)) ? Ld32(base, local_agent + 244u) : 0u;
  const uint32_t lp = Ld32(base, kLocalPeerPtrAddr);
  const uint8_t is_client = Ld8(base, kIsClientFlagAddr);
  const uint8_t lp_slot = ValidGuest(lp, 44u) ? Ld8(base, lp + 42u) : 255u;
  const uint64_t lp_xuid = ValidGuest(lp, 96u) ? Ld64(base, lp + 88u) : 0ull;

  char buf[1024]{};
  int pos = std::snprintf(buf, sizeof(buf),
                          "local_agent=%08X local_obj=%08X client=%u lp_slot=%u lp_xuid=%016llX",
                          local_agent, local_obj, static_cast<unsigned>(is_client),
                          static_cast<unsigned>(lp_slot),
                          static_cast<unsigned long long>(lp_xuid));
  uint32_t count = 0u;
  for (uint32_t slot = 0u; slot < 16u && pos < static_cast<int>(sizeof(buf)) - 128; ++slot) {
    const uint32_t agent = Ld32(base, kSlotAgentsTableAddr + slot * 4u);
    if (!agent || !ValidGuest(agent, 256u)) continue;
    const uint32_t obj244 = Ld32(base, agent + 244u);
    const uint8_t net138 = ValidGuest(agent + 1434u, 1u) ? Ld8(base, agent + 1434u) : 0xFFu;
    const uint32_t peer_ea = kPeerTableAddr + (slot << 8);
    const uint8_t pstate = ValidGuest(peer_ea + 40u, 1u) ? Ld8(base, peer_ea + 40u) : 0u;
    const uint8_t pslot = ValidGuest(peer_ea + 42u, 1u) ? Ld8(base, peer_ea + 42u) : 255u;
    const uint64_t pxuid = ValidGuest(peer_ea + 88u, 8u) ? Ld64(base, peer_ea + 88u) : 0ull;
    pos += std::snprintf(
        buf + pos, sizeof(buf) - static_cast<size_t>(pos),
        " | s%u[a=%08X o=%08X n138=%u ps=%u psl=%u x=%016llX]", slot, agent, obj244,
        static_cast<unsigned>(net138), static_cast<unsigned>(pstate), static_cast<unsigned>(pslot),
        static_cast<unsigned long long>(pxuid));
    ++count;
  }
  if (count == 0u && pos < static_cast<int>(sizeof(buf)) - 32) {
    std::snprintf(buf + pos, sizeof(buf) - static_cast<size_t>(pos), " | slots=none");
  }

  std::string snap(buf);
  std::lock_guard<std::mutex> lock(g_diag_mu);
  if (snap != g_last_coop_snapshot) {
    g_last_coop_snapshot = snap;
    REXLOG_INFO("CustomAgentDiag: {}", snap);
  }
}

void LogMatchedDrawOnce(uint32_t obj, uint32_t agent, uint8_t slot, uint64_t xuid, bool is_local,
                        uint32_t bundle_id, uint32_t view_idx, uint32_t vis201, uint32_t lod,
                        uint32_t raw_lv, uint32_t armor_lv, uint32_t pose_ptr, uint32_t pal_ptr) {
  const uint64_t sig = (static_cast<uint64_t>(bundle_id) << 32) |
                       (static_cast<uint64_t>(slot) << 16) |
                       (static_cast<uint64_t>(lod & 0xFu) << 12) |
                       (static_cast<uint64_t>(is_local ? 1u : 0u) << 8) |
                       (static_cast<uint64_t>(vis201 ? 1u : 0u) << 4) |
                       (pal_ptr ? 1u : 0u);
  {
    std::lock_guard<std::mutex> lock(g_diag_mu);
    auto it = g_logged_match_sig.find(obj);
    if (it != g_logged_match_sig.end() && it->second == sig) return;
    g_logged_match_sig[obj] = sig;
  }
  REXLOG_INFO(
      "CustomAgentDiag: match obj={:08X} agent={:08X} slot={} xuid={:016X} local={} bid={} "
      "vidx={} vis={} lod={} raw_lv={} lv={} pose={:08X} pal={:08X}",
      obj, agent, slot, xuid, is_local ? 1 : 0, bundle_id, view_idx, vis201, lod, raw_lv,
      armor_lv, pose_ptr, pal_ptr);
}

struct PreparedNodeDraw {
  uint32_t obj = 0u;
  uint32_t bundle_id = 0u;
  uint32_t armor_lv = 0u;
  uint32_t tint_argb = 0xFFFFFFFFu;
  uint32_t bone_count = crackdown2::custom_agent::kCanonicalBoneCount;
  float world[16]{};
  float bone_pal[crackdown2::custom_agent::kCanonicalBoneCount * 12]{};
};

// Resolves a single sub_8265DF30 linked-list node (node+0 = obj, node+4 = lod, node+8 = next).
// Note: each node draws BOTH body and head for `obj` at distance LOD `lod` (0..5), and buckets
// chain multiple actors via `node+8`.
bool TryResolveCustomNode(uint8_t* base, uint32_t node, bool load_matrices, PreparedNodeDraw& out) {
  if (!ValidGuest(node, 12u)) return false;
  const uint32_t obj = Ld32(base, node);
  if (!obj) return false;
  const uint32_t lod = Ld32(base, node + 4u);

  auto& renderer = crackdown2::custom_agent::CustomAgentRenderer::Instance();
  auto& p2p = crackdown2::custom_agent::CustomAgentP2P::Instance();

  bool is_local = false;
  uint8_t slot = 0xFFu;
  uint64_t xuid = 0ull;
  uint32_t agent = 0u;
  if (!MatchDrawObject(base, obj, is_local, slot, xuid, agent)) return false;

  uint32_t bundle_id = 0u;
  uint8_t p2p_lv = 0u;
  bool has_p2p_lv = false;
  if (is_local) {
    bundle_id = renderer.GetLocalBundleId();
  } else if (p2p.HasReadyRemoteBundles()) {
    std::string remote_path;
    bool is_p2p_cache = false;
    if (p2p.ResolveRemoteBundle(xuid, slot, remote_path, is_p2p_cache, p2p_lv, has_p2p_lv)) {
      bundle_id = renderer.GetOrLoadBundleId(remote_path, is_p2p_cache);
    }
  }

  const uint32_t view_idx = Ld32(base, kViewIdxAddr);
  uint32_t vis201 = 0u;
  uint32_t raw_lv = 0u;
  uint32_t armor_lv = 0u;
  uint32_t pose_ptr = 0u;
  uint32_t pal_ptr = 0u;
  if (view_idx < 8u && ValidGuest(obj + view_idx * 800u + 202u, 1u)) {
    const uint32_t slot_base = obj + view_idx * 800u;
    vis201 = Ld8(base, slot_base + 201u);
    if (vis201 != 0u) {
      const uint32_t view_slot = slot_base + 128u;
      if (ValidGuest(view_slot, 100u)) {
        raw_lv = Ld32(base, view_slot + 80u);
        armor_lv =
            is_local ? raw_lv : ComputeRemoteArmorLevel(base, agent, raw_lv, p2p_lv, has_p2p_lv);
        pose_ptr = Ld32(base, view_slot + 96u);
        pal_ptr = ValidGuest(pose_ptr, 12u) ? Ld32(base, pose_ptr + 8u) : 0u;
      }
    }
  }
  LogMatchedDrawOnce(obj, agent, slot, xuid, is_local, bundle_id, view_idx, vis201, lod, raw_lv,
                     armor_lv, pose_ptr, pal_ptr);
  if (bundle_id == 0u || vis201 == 0u || pal_ptr == 0u) return false;

  const uint32_t asset_set = ValidGuest(obj + 20u, 4u) ? Ld32(base, obj + 20u) : 0u;
  uint32_t bone_count = crackdown2::custom_agent::kCanonicalBoneCount;
  if (ValidGuest(asset_set, 1200u) && armor_lv < 8u) {
    const uint32_t pskl = Ld32(base, asset_set + (armor_lv + 271u) * 4u);
    if (ValidGuest(pskl, 8u)) {
      const uint32_t bc = Ld8(base, pskl + 3u);
      if (bc > 0u && bc <= crackdown2::custom_agent::kCanonicalBoneCount) {
        bone_count = bc;
      }
    }
  }
  if (!ValidGuest(pal_ptr, bone_count * 48u)) return false;

  if (!load_matrices) return true;

  if (is_local && obj == ResolveLocalGameplayObj(base)) {
    PushLocalIdentity(base);
    p2p.UpdateLocalArmorLevel(static_cast<uint8_t>(std::min<uint32_t>(raw_lv, 4u)));
  }
  const uint32_t view_slot = obj + view_idx * 800u + 128u;
  out.obj = obj;
  out.bundle_id = bundle_id;
  out.armor_lv = armor_lv;
  out.tint_argb = ValidGuest(obj + 100u, 4u) ? Ld32(base, obj + 100u) : 0xFFFFFFFFu;
  out.bone_count = bone_count;
  for (uint32_t i = 0; i < 16u; ++i) out.world[i] = LdF32(base, view_slot + i * 4u);
  out.world[15] = 1.0f;
  for (uint32_t i = 0; i < bone_count * 12u; ++i) out.bone_pal[i] = LdF32(base, pal_ptr + i * 4u);
  return true;
}

}  // namespace

REX_HOOK_RAW(sub_82538EF0) {
  const uint32_t agent = ctx.r3.u32;
  const uint32_t head_id = ctx.r4.u32;
  __imp__sub_82538EF0(ctx, base);
  NoteFrontEndAgentObj(base, agent);
  PushLocalIdentity(base);
  if (crackdown2::custom_agent::CustomAgentRegistry::Instance().IsScreen13Active() &&
      ValidGuest(agent, 4u) && Ld32(base, agent) == kFrontEndAgentVt) {
    crackdown2::custom_agent::CustomAgentRegistry::Instance().RecordVanillaHead(head_id);
  }
}

REX_HOOK_RAW(sub_82538FE8) {
  const uint32_t agent = ctx.r3.u32;
  const uint32_t color_id = ctx.r4.u32;
  const uint32_t argb = ctx.r5.u32;
  __imp__sub_82538FE8(ctx, base);
  NoteFrontEndAgentObj(base, agent);
  PushLocalIdentity(base);
  if (crackdown2::custom_agent::CustomAgentRegistry::Instance().IsScreen13Active() &&
      ValidGuest(agent, 4u) && Ld32(base, agent) == kFrontEndAgentVt) {
    crackdown2::custom_agent::CustomAgentRegistry::Instance().RecordVanillaColor(color_id, argb);
  }
}

REX_HOOK_RAW(sub_8289BD78) {
  const uint32_t player = ctx.r3.u32;
  __imp__sub_8289BD78(ctx, base);
  const uint32_t holder = ValidGuest(player + 136u) ? Ld32(base, player + 136u) : 0u;
  const uint32_t agent = holder >= 28u ? holder - 28u : 0u;
  if (agent) NoteFrontEndAgentObj(base, agent);
  PushLocalIdentity(base);
}

REX_HOOK_RAW(sub_8289AD08) {
  const uint32_t screen = ctx.r3.u32;
  if (ValidGuest(screen, 780u) && Ld32(base, screen + 412u) != 0u) {
    const uint32_t holder = Ld32(base, screen + 412u);
    const uint32_t agent = holder >= 28u ? (holder - 28u) : 0u;
    if (agent) NoteFrontEndAgentObj(base, agent);
    auto& reg = crackdown2::custom_agent::CustomAgentRegistry::Instance();
    int32_t panel_idx = -1;
    int32_t item_idx = -1;
    if (ValidGuest(screen + 32u, 20u)) {
      const uint32_t raw_panel = Ld32(base, screen + 32u);
      const uint32_t panels_beg = Ld32(base, screen + 48u);
      const uint32_t panels_end = Ld32(base, screen + 52u);
      if (raw_panel < 8u && panels_beg && panels_end > panels_beg &&
          (raw_panel * 4u) < (panels_end - panels_beg)) {
        panel_idx = static_cast<int32_t>(raw_panel);
        const uint32_t panel_ptr = Ld32(base, panels_beg + raw_panel * 4u);
        if (ValidGuest(panel_ptr + 24u, 4u)) {
          item_idx = static_cast<int32_t>(Ld32(base, panel_ptr + 24u));
        }
      }
    }
    reg.NotifyScreen13Tick(Ld32(base, screen + 772u), panel_idx, item_idx);
    uint8_t fb_head = 0u;
    uint8_t fb_color = 0u;
    uint32_t fb_argb = 0xFF273B61u;
    bool advance_to_color = false;
    if (agent && ValidGuest(agent, 4u) && Ld32(base, agent) == kFrontEndAgentVt &&
        reg.ConsumePendingFallback(fb_head, fb_color, fb_argb, advance_to_color)) {
      const PPCContext saved_ctx = ctx;
      ctx.r3.u64 = agent;
      ctx.r4.u64 = fb_head;
      __imp__sub_82538EF0(ctx, base);
      ctx.r3.u64 = agent;
      ctx.r4.u64 = fb_color;
      ctx.r5.u64 = fb_argb;
      __imp__sub_82538FE8(ctx, base);
      if (advance_to_color) {
        const uint32_t game_mode = Ld32(base, screen + 772u);
        if (game_mode < 32u && ValidGuest(screen + (game_mode + 104u) * 4u, 4u)) {
          St32(base, screen + (game_mode + 104u) * 4u, fb_head);
        }
        ctx.r3.u64 = screen;
        sub_8289C018(ctx, base);
      }
      ctx = saved_ctx;
    }
  }
  __imp__sub_8289AD08(ctx, base);
}

REX_HOOK_RAW(sub_8265DF30) {
  auto& renderer = crackdown2::custom_agent::CustomAgentRenderer::Instance();
  auto& p2p = crackdown2::custom_agent::CustomAgentP2P::Instance();
  const bool any_custom = renderer.IsLocalEnabled() || p2p.HasReadyRemoteBundles();
  if (!any_custom) {
    __imp__sub_8265DF30(ctx, base);
    return;
  }

  const uint32_t pass = ctx.r3.u32;
  const uint32_t head_node = ctx.r4.u32;
  if (!ValidGuest(head_node, 12u)) {
    __imp__sub_8265DF30(ctx, base);
    return;
  }

  LogCoopTableIfChanged(base);

  // Fast scan the bucket linked list (node+8 = next) to see if ANY node uses a custom agent.
  bool list_has_custom = false;
  PreparedNodeDraw unused{};
  constexpr uint32_t kMaxBucketNodes = 256u;
  uint32_t cur = head_node;
  for (uint32_t n = 0u; n < kMaxBucketNodes && cur && ValidGuest(cur, 12u); ++n) {
    if (TryResolveCustomNode(base, cur, /*load_matrices=*/false, unused)) {
      list_has_custom = true;
      break;
    }
    cur = Ld32(base, cur + 8u);
  }
  if (!list_has_custom) {
    __imp__sub_8265DF30(ctx, base);
    return;
  }

  // Split the bucket per-node so custom replacement neither suppresses following vanilla actors
  // nor gets bypassed when a vanilla actor precedes a custom actor in the same bucket.
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_lr = ctx.lr;
  cur = head_node;
  for (uint32_t n = 0u; n < kMaxBucketNodes && cur && ValidGuest(cur, 12u); ++n) {
    const uint32_t next = Ld32(base, cur + 8u);
    PreparedNodeDraw draw{};
    const bool is_custom = TryResolveCustomNode(base, cur, /*load_matrices=*/true, draw);
    St32(base, cur + 8u, 0u);
    ctx.r3.u64 = pass;
    ctx.r4.u64 = cur;
    if (is_custom) {
      renderer.BeginGuestDraw(draw.obj, draw.bundle_id, pass, draw.armor_lv, draw.tint_argb,
                              draw.world, draw.bone_pal, draw.bone_count);
      __imp__sub_8265DF30(ctx, base);
      renderer.EndGuestDraw();
    } else {
      __imp__sub_8265DF30(ctx, base);
    }
    St32(base, cur + 8u, next);
    cur = next;
  }
  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.lr = saved_lr;
}
