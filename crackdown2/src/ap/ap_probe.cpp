// crackdown2 - Archipelago Phase 0 probe (--ap_probe, off by default; logs only, changes nothing)
//
// Static findings this checks at runtime (TU 0.0.5.1 image; docs/re-notes.md "Randomizer notes"):
// - Player stats object [0x83800E20] (lis -31872, lwz 3616). sub_8270BA38 registers every orb pickup at load:
//   stats+12+4*n = pickup (n = u32 stats+4012, stored in pickup+128), then counts it by pickup type (+136):
//   4 hidden (+4016 total), 0..3 agility (+4020), 10 online (+4024), plus per-district totals by +140.
// - sub_82709D18(pickup r3, active r4) is the pickup's SetActive. With +160 set and r4 = 0 (collected) it runs
//   the type's stat counter: sub_8270B8D0 agility (+4032, achievements 17/18), sub_8270B778 hidden (+4028),
//   then clears +160. Online orbs (sub_82711240) and audio logs (sub_8270F9B0) override it and call it.
// - cSkillSet: owner character +4, max level byte +8+skill, level byte +14+skill, XP floats +20+4s and +44+4s.
//   Skill order 0 Agility, 1 Driving, 2 Explosives, 3 Strength, 4 Firearms (stats screen sub_822B4EA0).
//   sub_82753CA0(skillset, skill, f1 xp) adds XP and levels up through sub_8232BE00; sub_82753EB8(skillset,
//   skill, level) sets a level (Crackdown 1's 82543BB0 / 82543DB0).

#include "generated/default/crackdown2_init.h"
#include "bridge.h"

#include <bit>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <vector>
#include <fstream>
#include <set>
#include <sstream>
#include <cstdint>
#include <iomanip>
#include <string>

#include <rex/ppc/hook.h>

#include "cd2_log.h"
#include "cd2_settings.h"

#define REXCVAR_GET(name) (crackdown2::GetSettings().name.Get())

namespace {
constexpr uint32_t kStatsPtr = 0x83800E20;

float F32(uint8_t* base, uint32_t ea) { return std::bit_cast<float>(REX_LOAD_U32(ea)); }

uint32_t Stats(uint8_t* base) { return REX_LOAD_U32(kStatsPtr); }

// Writes the registry once it has been stable (same count) for 300 frames, and again if the count changes.
void DumpRegistry(uint8_t* base) {
  static uint32_t last_count = 0, stable = 0, dumped = ~0u;
  const uint32_t stats = Stats(base);
  if (!stats) return;
  const uint32_t count = REX_LOAD_U32(stats + 4012);
  if (count != last_count) {
    last_count = count;
    stable = 0;
    return;
  }
  if (++stable != 300 || count == dumped || count == 0 || count > 1000) return;
  dumped = count;
  REXLOG_INFO("ap_probe: registry count {} totals hidden {} agility {} online {} collected hidden {} agility {} "
              "online {}", count, REX_LOAD_U32(stats + 4016), REX_LOAD_U32(stats + 4020),
              REX_LOAD_U32(stats + 4024), REX_LOAD_U32(stats + 4028), REX_LOAD_U32(stats + 4032),
              REX_LOAD_U32(stats + 4036));
  const std::string& path = REXCVAR_GET(ap_probe_dump);
  if (path.empty()) return;
  std::ofstream f(path);
  if (!f.is_open()) return;
  f << "[\n";
  bool first = true;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t p = REX_LOAD_U32(stats + 12 + 4 * i);
    if (!p) continue;
    f << (first ? "" : ",") << "{\"n\":" << i << ",\"ptr\":\"" << std::uppercase << std::hex
      << std::setw(8) << std::setfill('0') << p << "\",\"vt\":\"" << std::setw(8)
      << REX_LOAD_U32(p) << std::dec << "\",\"reg\":" << REX_LOAD_U32(p + 128)
      << ",\"type\":" << REX_LOAD_U32(p + 136) << ",\"district\":" << REX_LOAD_U32(p + 140)
      << std::fixed << std::setprecision(3) << ",\"pos\":[" << F32(base, p + 144) << ','
      << F32(base, p + 148) << ',' << F32(base, p + 152) << "],\"active\":"
      << uint32_t(REX_LOAD_U8(p + 160)) << "}\n";
    first = false;
  }
  f << "]\n";
  REXLOG_INFO("ap_probe: wrote {} pickups to {}", count, path);
}

// Race manager [0x83801614] (sub_825D1478 stores it at 0x83800D08+2316): its save interface at +8 (vtable
// 0x8215B688, load sub_82840B30) reads one u32 per race into race+940 for the races in the vector at +128..+132.
// Race +940 = -1 until completed; +876 = its game-mode prototype (vcall +56: 4 rooftop, 5 road). Logged once, when
// the vector is filled and unchanged for 300 frames.
void DumpRaces(uint8_t* base) {
  static uint32_t stable = 0, last = 0;
  static bool done = false;
  if (done) return;
  const uint32_t m = REX_LOAD_U32(0x83801614);
  if (!m) return;
  const uint32_t begin = REX_LOAD_U32(m + 128), end = REX_LOAD_U32(m + 132);
  const uint32_t n = (begin && end > begin) ? (end - begin) / 4 : 0;
  if (n != last) { last = n; stable = 0; return; }
  if (!n || n > 200 || ++stable < 300) return;
  done = true;
  REXLOG_INFO("ap_probe: race manager {:08X} vt {:08X} races {} road done {} rooftop done {}", m, REX_LOAD_U32(m), n,
              uint32_t(REX_LOAD_U8(m + 427)), uint32_t(REX_LOAD_U8(m + 428)));
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t r = REX_LOAD_U32(begin + 4 * i);
    if (!r) continue;
    const uint32_t proto = REX_LOAD_U32(r + 876);
    REXLOG_INFO("ap_probe: race {} obj {:08X} vt {:08X} time {:08X} group {:08X} proto {:08X} proto_vt {:08X} "
                "words {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}", i, r, REX_LOAD_U32(r),
                REX_LOAD_U32(r + 940), REX_LOAD_U32(r + 932), proto, proto ? REX_LOAD_U32(proto) : 0,
                REX_LOAD_U32(r + 4), REX_LOAD_U32(r + 8), REX_LOAD_U32(r + 12), REX_LOAD_U32(r + 16),
                REX_LOAD_U32(r + 20), REX_LOAD_U32(r + 24), REX_LOAD_U32(r + 28), REX_LOAD_U32(r + 32));
  }
  // JSON for tools/re/make_ap_catalog.py: ordinal, kind (prototype vtable 0x8215CAA0 road / 0x8215C888 rooftop),
  // group, GUID (+8..+20) and position (+0x70).
  if (const std::string& path = REXCVAR_GET(ap_probe_dump); !path.empty()) {
    if (std::ofstream f(path + ".races.json"); f.is_open()) {
      f << "[\n";
      bool first = true;
      for (uint32_t i = 0; i < n; ++i) {
        const uint32_t r = REX_LOAD_U32(begin + 4 * i);
        if (!r) continue;
        const uint32_t proto = REX_LOAD_U32(r + 876);
        const uint32_t pvt = proto ? REX_LOAD_U32(proto) : 0;
        f << (first ? "" : ",") << "{\"n\":" << i << ",\"kind\":\""
          << (pvt == 0x8215CAA0 ? "road" : pvt == 0x8215C888 ? "rooftop" : "?")
          << "\",\"group\":\"" << std::uppercase << std::hex << std::setfill('0') << std::setw(8)
          << REX_LOAD_U32(r + 932) << "\",\"guid\":\"" << std::setw(8) << REX_LOAD_U32(r + 8)
          << std::setw(8) << REX_LOAD_U32(r + 12) << std::setw(8) << REX_LOAD_U32(r + 16)
          << std::setw(8) << REX_LOAD_U32(r + 20) << std::dec << std::fixed << std::setprecision(3)
          << "\",\"pos\":[" << F32(base, r + 0x70) << ',' << F32(base, r + 0x74) << ','
          << F32(base, r + 0x78) << "],\"time\":" << int32_t(REX_LOAD_U32(r + 940)) << "}\n";
        first = false;
      }
      f << "]\n";
    }
  }
  // One full race object, for finding its name/id fields.
  const uint32_t r0 = REX_LOAD_U32(begin);
  if (r0) {
    for (uint32_t off = 0; off < 1024; off += 32) {
      REXLOG_INFO("ap_probe: race0 +{:03X}: {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}", off,
                  REX_LOAD_U32(r0 + off), REX_LOAD_U32(r0 + off + 4), REX_LOAD_U32(r0 + off + 8),
                  REX_LOAD_U32(r0 + off + 12), REX_LOAD_U32(r0 + off + 16), REX_LOAD_U32(r0 + off + 20),
                  REX_LOAD_U32(r0 + off + 24), REX_LOAD_U32(r0 + off + 28));
    }
  }
}

// Objective tracker (sub_82760628 returns the static object at 0x83A3D500 in single player): lists of 16-byte
// GUIDs (object+592) of finished objectives, {+4 begin, +8 end}: +3044 Freak Breaches (achievements 10/11),
// +3060 absorption units (1/2), +3076 tactical locations (9). Campaign totals: bytes [0x838009CC]+40..+46
// (sub_823C3050). Logged once, 60 s after the registry is complete.
void DumpTracker(uint8_t* base) {
  static int frames = 0;
  const uint32_t stats = Stats(base);
  if (!stats || REX_LOAD_U32(stats + 4012) != 932 || ++frames != 3600) return;
  constexpr uint32_t t = 0x83A3D500;
  const uint32_t campaign = REX_LOAD_U32(0x838009CC);
  REXLOG_INFO("ap_probe: tracker {:08X} vt {:08X}; campaign {:08X} bytes40 {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X}",
              t, REX_LOAD_U32(t), campaign, campaign ? REX_LOAD_U8(campaign + 40) : 0,
              campaign ? REX_LOAD_U8(campaign + 41) : 0, campaign ? REX_LOAD_U8(campaign + 42) : 0,
              campaign ? REX_LOAD_U8(campaign + 43) : 0, campaign ? REX_LOAD_U8(campaign + 44) : 0,
              campaign ? REX_LOAD_U8(campaign + 45) : 0, campaign ? REX_LOAD_U8(campaign + 46) : 0);
  for (uint32_t off = 2980; off <= 3140; off += 16) {
    const uint32_t b = REX_LOAD_U32(t + off + 4), e = REX_LOAD_U32(t + off + 8);
    REXLOG_INFO("ap_probe: tracker +{}: {:08X} {:08X} {:08X} {:08X} ({} x16)", off, REX_LOAD_U32(t + off), b, e,
                REX_LOAD_U32(t + off + 12), (e >= b && e - b < 0x10000) ? (e - b) / 16 : 0);
  }
  for (uint32_t list : {3044u, 3060u, 3076u}) {
    const uint32_t b = REX_LOAD_U32(t + list + 4), e = REX_LOAD_U32(t + list + 8);
    if (!b || e <= b) continue;
    for (uint32_t a = b; a < e && (a - b) < 16 * 64; a += 16)
      REXLOG_INFO("ap_probe: tracker list +{} guid {:08X}{:08X}{:08X}{:08X}", list, REX_LOAD_U32(a), REX_LOAD_U32(a + 4),
                  REX_LOAD_U32(a + 8), REX_LOAD_U32(a + 12));
  }
}

// Campaign manager [0x838009CC]: the vector at +12..+16 holds an interface pointer (object+16) per campaign
// objective. The per-type counters (sub_824728E0 Freak Breaches with total byte +41, sub_82478AA0 +42,
// sub_82465A08 +43) walk it, keep the entries whose class matches (vcall +4) and count those whose interface
// vcall +80 returns true (finished). Dumped once on the game thread: vtables, GUID (object+8..+20), position
// (object+0x70) and the +80 result, to tell the objective types apart.
void DumpCampaign(PPCContext& ctx, uint8_t* base) {
  static int frames = 0;
  const uint32_t stats = Stats(base);
  if (!stats || REX_LOAD_U32(stats + 4012) != 932 || ++frames != 3600) return;
  const uint32_t c = REX_LOAD_U32(0x838009CC);
  if (!c) return;
  const uint32_t begin = REX_LOAD_U32(c + 12), end = REX_LOAD_U32(c + 16);
  const uint32_t n = (begin && end > begin && end - begin < 0x4000) ? (end - begin) / 4 : 0;
  REXLOG_INFO("ap_probe: campaign {:08X} objectives {} bytes40 {} {} {} {} {} {} {}", c, n,
              uint32_t(REX_LOAD_U8(c + 40)), uint32_t(REX_LOAD_U8(c + 41)), uint32_t(REX_LOAD_U8(c + 42)),
              uint32_t(REX_LOAD_U8(c + 43)), uint32_t(REX_LOAD_U8(c + 44)), uint32_t(REX_LOAD_U8(c + 45)),
              uint32_t(REX_LOAD_U8(c + 46)));
  const std::string& path = REXCVAR_GET(ap_probe_dump);
  std::ofstream f;
  if (!path.empty()) {
    f.open(path + ".campaign.json");
    if (f.is_open()) f << "[\n";
  }
  bool first = true;
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t iface = REX_LOAD_U32(begin + 4 * i);
    if (iface < 16) continue;
    const uint32_t vt = REX_LOAD_U32(iface);
    if (!vt) continue;
    const uint32_t obj = iface - 16;
    const PPCContext saved = ctx;
    ctx.r3.u64 = iface;
    ctx.ctr.u64 = REX_LOAD_U32(vt + 80);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t done = ctx.r3.u32 & 0xFF;
    ctx = saved;
    REXLOG_INFO("ap_probe: objective {} obj {:08X} vt {:08X} iface_vt {:08X} guid {:08X}{:08X}{:08X}{:08X} done {} "
                "pos {:.1f} {:.1f} {:.1f}", i, obj, REX_LOAD_U32(obj), vt, REX_LOAD_U32(obj + 8),
                REX_LOAD_U32(obj + 12), REX_LOAD_U32(obj + 16), REX_LOAD_U32(obj + 20), done, F32(base, obj + 0x70),
                F32(base, obj + 0x74), F32(base, obj + 0x78));
    if (f.is_open()) {
      f << (first ? "" : ",") << "{\"n\":" << i << ",\"vt\":\"" << std::uppercase << std::hex
        << std::setfill('0') << std::setw(8) << REX_LOAD_U32(obj) << "\",\"guid\":\""
        << std::setw(8) << REX_LOAD_U32(obj + 8) << std::setw(8) << REX_LOAD_U32(obj + 12)
        << std::setw(8) << REX_LOAD_U32(obj + 16) << std::setw(8) << REX_LOAD_U32(obj + 20)
        << std::dec << "\",\"done\":" << done << std::fixed << std::setprecision(3) << ",\"pos\":["
        << F32(base, obj + 0x70) << ',' << F32(base, obj + 0x74) << ',' << F32(base, obj + 0x78)
        << "]}\n";
      first = false;
    }
  }
  if (f.is_open()) f << "]\n";
}

void LogSkills(uint8_t* base, uint32_t set, const char* what) {
  if (!set) return;
  REXLOG_INFO("ap_probe: {} skillset {:08X} owner {:08X} max {} {} {} {} {} level {} {} {} {} {} xp {:.1f} {:.1f} "
              "{:.1f} {:.1f} {:.1f}", what, set, REX_LOAD_U32(set + 4), (int8_t)REX_LOAD_U8(set + 8),
              (int8_t)REX_LOAD_U8(set + 9), (int8_t)REX_LOAD_U8(set + 10), (int8_t)REX_LOAD_U8(set + 11),
              (int8_t)REX_LOAD_U8(set + 12), (int8_t)REX_LOAD_U8(set + 14), (int8_t)REX_LOAD_U8(set + 15),
              (int8_t)REX_LOAD_U8(set + 16), (int8_t)REX_LOAD_U8(set + 17), (int8_t)REX_LOAD_U8(set + 18),
              F32(base, set + 44), F32(base, set + 48), F32(base, set + 52), F32(base, set + 56), F32(base, set + 60));
}
}  // namespace

namespace crackdown2 { void SetTestButtons(uint16_t buttons); }

namespace crackdown2::ap {
void ProbeFrame(uint8_t* base) {
  static const bool on = REXCVAR_GET(ap_probe);
  if (on) {
    DumpRegistry(base);
    DumpRaces(base);
    DumpTracker(base);
  }
}
}  // namespace crackdown2::ap

namespace crackdown2::ap {
// Called by bridge.cpp's SetActive hook before the native body.
void ProbeSetActive(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(ap_probe);
  if (!on) return;
  const uint32_t p = ctx.r3.u32;
  if (!p) return;
  REXLOG_INFO("ap_probe: SetActive pickup {:08X} vt {:08X} reg {} type {} district {} active {} -> {} pos {:.1f} "
              "{:.1f} {:.1f} lr {:08X}", p, REX_LOAD_U32(p), REX_LOAD_U32(p + 128), REX_LOAD_U32(p + 136),
              REX_LOAD_U32(p + 140), uint32_t(REX_LOAD_U8(p + 160)), ctx.r4.u32 & 0xFF, F32(base, p + 144),
              F32(base, p + 148), F32(base, p + 152), (uint32_t)ctx.lr);
}

// Called by bridge.cpp's AddXP hook when the XP is not dropped: runs the native body.
void ProbeAddXP(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(ap_probe);
  const uint32_t set = ctx.r3.u32, skill = ctx.r4.u32;
  const double xp = ctx.f1.f64;
  const uint32_t lr = (uint32_t)ctx.lr;
  __imp__sub_82753CA0(ctx, base);
  if (on) {
    REXLOG_INFO("ap_probe: AddXP skill {} xp {:.2f} lr {:08X}", skill, xp, lr);
    LogSkills(base, set, "after AddXP");
  }
}
}  // namespace crackdown2::ap

REX_HOOK_RAW(sub_82753EB8) {
  static const bool on = REXCVAR_GET(ap_probe);
  const uint32_t set = ctx.r3.u32, skill = ctx.r4.u32, level = ctx.r5.u32 & 0xFF;
  const uint32_t lr = (uint32_t)ctx.lr;
  __imp__sub_82753EB8(ctx, base);
  if (on) {
    REXLOG_INFO("ap_probe: SetLevel skill {} level {} lr {:08X}", skill, level, lr);
    LogSkills(base, set, "after SetLevel");
  }
}

// --ap_dev_teleport_orb / --ap_dev_sweep (Crackdown 1's --teleport, hooks_diag_physics.cpp, on Crackdown 2's
// controller). The character controller update sub_822498F8 (fp match 0.18 to Crackdown 1's sub_822A9E78) keeps
// the controller's position at +656 (Crackdown 1: +336) and the Havok character proxy at +560 (+660); setPosition
// is sub_82BFEC28 (identical 5-instruction body to Crackdown 1's sub_829D3560). +304 is the owning character, so
// only the agent's controller is moved: [[0x83800F88]+136]-28.
//
// --ap_dev_sweep=pickups: teleport onto every registry pickup in [--ap_dev_sweep_from, --ap_dev_sweep_to] (online
// orbs skipped), wait until the agent settles, and write a CSV row: whether the pickup was collected and where the
// agent landed (the surface under it). With --ap_dev_sweep_ring, pickups that are not ground-tier (agility type
// >= 1, or y >= 150) also get four drops from 2 m above the orb at 12 m around it: the surfaces a player climbs from.
// --ap_dev_sweep=jump: on the spot where the agent stands, set Agility 1..5 (sub_82753EB8) and hold A for 0.3 s and
// 1.5 s; each row is the jump's apex above the start.
namespace {
using Clock = std::chrono::steady_clock;
struct Target {
  std::string what;
  uint32_t ordinal = 0;
  int sample = 0;
  float pos[3]{};
  int level = 0, hold_ms = 0;
  int retries = 0;
};
struct Sweep {
  bool started = false, active = false;
  std::atomic<bool> done{false};
  std::vector<Target> targets;
  size_t next = 0;
  Clock::time_point step_start{}, start{};
  float last_y = 0, base_y = 0, max_y = 0;
  int still = 0;
  Clock::time_point release_until{};  // a stuck agent (hanging from a ledge) lets go before the next teleport
  std::ofstream out;
};
Sweep g_sweep;
uint32_t g_controller = 0;  // the agent's character controller (sub_822498F8 r3)
// Last time the sweep ran (ms since the steady epoch). The game update stops on the death screen, where only a pad
// press (A = Regenerate) continues, so the input hook pulses A when this goes stale (run crackdown2_015).
std::atomic<int64_t> g_sweep_alive_ms{0};
int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

uint32_t AgentCharacter(uint8_t* base) {
  const uint32_t player = REX_LOAD_U32(0x83800F88);
  const uint32_t component = player ? REX_LOAD_U32(player + 136) : 0;
  return component >= 28 ? component - 28 : 0;
}

void Teleport(PPCContext& ctx, uint8_t* base, uint32_t controller, const float (&v)[3]) {
  const uint32_t proxy = REX_LOAD_U32(controller + 560);
  if (!proxy) return;
  const uint32_t pos = controller + 656;
  for (int i = 0; i < 3; ++i) REX_STORE_U32(pos + 4 * i, std::bit_cast<uint32_t>(v[i]));
  for (uint32_t i = 0; i < 16; i += 4) REX_STORE_U32(proxy + 16 + i, 0);
  const PPCContext saved = ctx;
  ctx.r3.u64 = proxy;
  ctx.r4.u64 = pos;
  sub_82BFEC28(ctx, base);
  ctx = saved;
}

void BuildTargets(uint8_t* base, uint32_t controller) {
  const std::string mode = REXCVAR_GET(ap_dev_sweep);
  auto& t = g_sweep.targets;
  const uint32_t stats = Stats(base);
  if (const int32_t ordinal = REXCVAR_GET(ap_dev_teleport_orb); ordinal >= 0 && mode.empty()) {
    if (stats && uint32_t(ordinal) < REX_LOAD_U32(stats + 4012)) {
      const uint32_t p = REX_LOAD_U32(stats + 12 + 4 * ordinal);
      if (p) {
        Target x{"pickup", uint32_t(ordinal)};
        for (int i = 0; i < 3; ++i) x.pos[i] = F32(base, p + 144 + 4 * i);
        t.push_back(x);
      }
    }
  } else if (mode == "pickups") {
    const uint32_t count = stats ? REX_LOAD_U32(stats + 4012) : 0;
    const int32_t to = REXCVAR_GET(ap_dev_sweep_to);
    const uint32_t last =
        (to < 0) ? 0u : std::min<uint32_t>(count, (to == INT32_MAX) ? count : uint32_t(to) + 1u);
    std::set<uint32_t> skip;  // resume: a sweep stops when the agent dies (it cannot regenerate it)
    std::stringstream files(REXCVAR_GET(ap_dev_sweep_skip));
    for (std::string file; std::getline(files, file, ',');) {
      std::ifstream in(file);
      for (std::string line; std::getline(in, line);) {
        if (line.rfind("pickup,", 0) == 0) {
          uint32_t ord = 0;
          const char* first = line.data() + 7;
          const char* end = line.data() + line.size();
          if (auto [ptr, ec] = std::from_chars(first, end, ord); ec == std::errc{}) {
            skip.insert(ord);
          }
        }
      }
    }
    for (uint32_t i = uint32_t(std::max(0, REXCVAR_GET(ap_dev_sweep_from))); i < last; ++i) {
      if (skip.contains(i)) continue;
      const uint32_t p = REX_LOAD_U32(stats + 12 + 4 * i);
      if (!p) continue;
      const uint32_t type = REX_LOAD_U32(p + 136);
      if (type == 10) continue;  // online orbs: Xbox Live co-op only
      const float orb[3] = {F32(base, p + 144), F32(base, p + 148), F32(base, p + 152)};
      Target x{"pickup", i};
      std::copy(orb, orb + 3, x.pos);
      t.push_back(x);
      if (REXCVAR_GET(ap_dev_sweep_ring) && ((type >= 1 && type <= 3) || orb[1] >= 150.0f)) {
        for (int k = 0; k < 4; ++k) {
          Target r{"ring", i, k};
          r.pos[0] = orb[0] + (k == 0 ? 12.f : k == 1 ? -12.f : 0.f);
          r.pos[1] = orb[1] + 2.f;
          r.pos[2] = orb[2] + (k == 2 ? 12.f : k == 3 ? -12.f : 0.f);
          t.push_back(r);
        }
      }
    }
    // Visit pickups nearest-first (each with its ring drops), so the world around the next target is mostly
    // streamed in already.
    std::vector<std::vector<Target>> groups;
    for (const auto& x : t) {
      if (x.what == "pickup") groups.emplace_back();
      groups.back().push_back(x);
    }
    std::vector<Target> ordered;
    std::vector<bool> used(groups.size());
    float at[3] = {F32(base, controller + 656), F32(base, controller + 660), F32(base, controller + 664)};
    for (size_t n = 0; n < groups.size(); ++n) {
      size_t best = 0;
      float best_d = 1e30f;
      for (size_t i = 0; i < groups.size(); ++i) {
        if (used[i]) continue;
        const float* q = groups[i][0].pos;
        const float d = (q[0] - at[0]) * (q[0] - at[0]) + (q[2] - at[2]) * (q[2] - at[2]);
        if (d < best_d) best_d = d, best = i;
      }
      used[best] = true;
      std::copy(groups[best][0].pos, groups[best][0].pos + 3, at);
      ordered.insert(ordered.end(), groups[best].begin(), groups[best].end());
    }
    t = std::move(ordered);
  } else if (mode == "jump") {
    const float here[3] = {F32(base, controller + 656), F32(base, controller + 660), F32(base, controller + 664)};
    for (int level = 1; level <= 5; ++level) {
      for (int hold : {300, 1500}) {
        Target x{"jump"};
        std::copy(here, here + 3, x.pos);
        x.level = level;
        x.hold_ms = hold;
        t.push_back(x);
      }
    }
  }
  const std::string& path = REXCVAR_GET(ap_dev_sweep_out);
  if (g_sweep.out.is_open()) g_sweep.out.close();
  if (!path.empty()) {
    g_sweep.out.open(path);
    if (g_sweep.out.is_open()) {
      g_sweep.out << "what,ordinal,sample,type,tx,ty,tz,x,y,z,collected,level,hold_ms,apex,seconds,retries\n";
    }
  }
  REXLOG_INFO("ap_dev_sweep: {} targets ({})", t.size(), mode.empty() ? "teleport_orb" : mode);
}

// Caps the agent's fall speed at 8 m/s: the Havok proxy's velocity (proxy+16, y at +20) and the controller's
// own velocity vector at +672 (y at +676; Crackdown 1 zeroed the matching +352 for --teleport).
void ClampFall(uint8_t* base, uint32_t controller) {
  constexpr float kMax = -8.0f;
  const uint32_t proxy = REX_LOAD_U32(controller + 560);
  if (proxy && F32(base, proxy + 20) < kMax) REX_STORE_U32(proxy + 20, std::bit_cast<uint32_t>(kMax));
  if (F32(base, controller + 676) < kMax) REX_STORE_U32(controller + 676, std::bit_cast<uint32_t>(kMax));
}

void SetAgility(PPCContext& ctx, uint8_t* base, int level) {
  const uint32_t character = AgentCharacter(base);
  const uint32_t skills = character + 11460;
  if (!character || REX_LOAD_U32(skills + 4) != character) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = skills;
  ctx.r4.u64 = 0;
  ctx.r5.u64 = uint32_t(level);
  __imp__sub_82753EB8(ctx, base);
  ctx = saved;
}

void StepSweep(PPCContext& ctx, uint8_t* base, uint32_t controller) {
  auto& w = g_sweep;
  if (w.done) return;
  const uint32_t character = AgentCharacter(base);
  if (!character || REX_LOAD_U32(controller + 304) != character) return;
  // Only a live agent counts: a dead one (deep water, run crackdown2_016) keeps the update running but loses its
  // controller, and the watchdog's A press regenerates it.
  g_sweep_alive_ms.store(NowMs(), std::memory_order_relaxed);
  const auto now = Clock::now();
  if (!w.started) {
    if (!Stats(base) || REX_LOAD_U32(Stats(base) + 4012) == 0 || !REX_LOAD_U32(controller + 560)) return;
    if (w.start == Clock::time_point{}) w.start = now;
    if (now - w.start < std::chrono::duration<double>(REXCVAR_GET(ap_dev_teleport_delay_s))) return;
    w.started = true;
    BuildTargets(base, controller);
    // Pickup sweeps run at Agility 5: the ring drops fall up to ~60 m and killed an Agility 1 agent.
    if (REXCVAR_GET(ap_dev_sweep) == "pickups") SetAgility(ctx, base, 5);
  }
  const float y = F32(base, controller + 660);
  const double elapsed = std::chrono::duration<double>(now - w.step_start).count();
  if (w.active) {
    const Target& t = w.targets[w.next - 1];
    bool finished = false;
    if (t.what == "jump") {
      const bool hold = elapsed > 1.0 && elapsed * 1000.0 < 1000.0 + t.hold_ms;
      crackdown2::SetTestButtons(hold ? 0x1000 : 0);
      if (elapsed < 1.0) w.base_y = w.max_y = y;
      w.max_y = std::max(w.max_y, y);
      finished = elapsed > 1.0 + t.hold_ms / 1000.0 + 3.0;
    } else {
      // Long drops kill the agent even at Agility 5 (runs crackdown2_014/016/018): cap the fall speed.
      ClampFall(base, controller);
      // Hold the agent at the target for 0.8 s so the area's collision streams in first: falling through unloaded
      // ground after a long teleport killed it (run crackdown2_020, pickup 375).
      if (elapsed < 0.8) {
        Teleport(ctx, base, controller, t.pos);
        w.still = 0;
        w.last_y = y;
        return;
      }
      w.still = std::fabs(y - w.last_y) < 0.01f ? w.still + 1 : 0;
      finished = (elapsed > 1.3 && w.still >= 20) || elapsed > 20.0;
    }
    w.last_y = y;
    if (!finished) return;
    w.active = false;
    // Teleports don't move an agent that hangs from a ledge (sweep run crackdown2_012). If the agent is not where
    // it was sent, press B (let go), then send it again; up to three times.
    Target& cur = w.targets[w.next - 1];
    const float dx = F32(base, controller + 656) - cur.pos[0], dz = F32(base, controller + 664) - cur.pos[2];
    if (cur.what != "jump" && dx * dx + dz * dz > 9.0f && cur.retries < 3) {
      ++cur.retries;
      --w.next;
      w.release_until = now + std::chrono::milliseconds(500);
      // B lets go of a ledge; A also regenerates a dead agent (falls kill at low Agility, run crackdown2_014).
      crackdown2::SetTestButtons(cur.retries == 1 ? 0x2000 : 0x1000);
      return;
    }
    uint32_t type = 0, collected = 0;
    if (t.what != "jump") {
      const uint32_t stats = Stats(base);
      const uint32_t p = stats ? REX_LOAD_U32(stats + 12 + 4 * t.ordinal) : 0;
      if (p) {
        type = REX_LOAD_U32(p + 136);
        collected = REX_LOAD_U8(p + 160) == 0;
      }
    }
    if (w.out.is_open()) {
      w.out << t.what << ',' << t.ordinal << ',' << t.sample << ',' << type << std::fixed
            << std::setprecision(2) << ',' << t.pos[0] << ',' << t.pos[1] << ',' << t.pos[2] << ','
            << F32(base, controller + 656) << ',' << y << ',' << F32(base, controller + 664) << ','
            << collected << ',' << t.level << ',' << t.hold_ms << ',' << (w.max_y - w.base_y) << ','
            << elapsed << ',' << t.retries << '\n';
      w.out.flush();
    }
  }
  if (w.next >= w.targets.size()) {
    w.done.store(true, std::memory_order_relaxed);
    if (w.out.is_open()) w.out.close();
    crackdown2::SetTestButtons(0);
    REXLOG_INFO("ap_dev_sweep: done, {} targets", w.targets.size());
    return;
  }
  if (now < w.release_until) return;
  if (w.release_until != Clock::time_point{}) {
    w.release_until = {};
    crackdown2::SetTestButtons(0);
  }
  if (!REX_LOAD_U32(controller + 560)) return;  // no character proxy yet (crash at guest 0x10, run crackdown2_011)
  const Target& t = w.targets[w.next++];
  if (t.what == "jump") SetAgility(ctx, base, t.level);
  Teleport(ctx, base, controller, t.pos);
  REXLOG_INFO("ap_dev_sweep: {} {} sample {} -> ({:.1f} {:.1f} {:.1f})", t.what, t.ordinal, t.sample, t.pos[0],
              t.pos[1], t.pos[2]);
  w.active = true;
  w.step_start = now;
  w.still = 0;
  w.last_y = w.base_y = w.max_y = t.pos[1];
}
}  // namespace

namespace crackdown2 {
// Called from the pad hook (hooks_autoinput.cpp): extra buttons while a running sweep is stuck outside gameplay.
uint16_t SweepWatchdogButtons() {
  const int64_t alive = g_sweep_alive_ms.load(std::memory_order_relaxed);
  if (!alive || g_sweep.done.load(std::memory_order_relaxed)) return 0;
  const int64_t now = NowMs();
  if (now - alive <= 4000) return 0;
  const int64_t phase = (now / 400) % 4;  // A (Regenerate), then Y (Regenerate at nearest drop point)
  return phase == 0 ? 0x1000 : phase == 2 ? 0x8000 : 0;
}
}  // namespace crackdown2

namespace crackdown2::ap {
// Runs the sweep from the game update (hooks_framerate.cpp), not from the controller update: the controller update
// stops while the agent hangs from a ledge (sweep run crackdown2_010 stalled there).
void ProbeUpdate(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(ap_dev_teleport_orb) >= 0 || !REXCVAR_GET(ap_dev_sweep).empty();
  if (on && g_controller) StepSweep(ctx, base, g_controller);
  static const bool probe = REXCVAR_GET(ap_probe);
  if (probe) DumpCampaign(ctx, base);
  static const int32_t race = REXCVAR_GET(ap_dev_complete_race);
  static int frames = 0;
  if (race >= 0 && g_controller && ++frames == 1200) {
    const uint32_t m = REX_LOAD_U32(0x83801614);
    const uint32_t begin = m ? REX_LOAD_U32(m + 128) : 0, end = m ? REX_LOAD_U32(m + 132) : 0;
    if (begin && end > begin && uint32_t(race) < (end - begin) / 4) {
      if (const uint32_t r = REX_LOAD_U32(begin + 4 * race)) {
        REX_STORE_U32(r + 940, 60000);
        REXLOG_WARN("ap_dev_complete_race: race {} +940 = 60000 (synthetic)", race);
      }
    }
  }
}
}  // namespace crackdown2::ap

// Remembers the agent's controller for ProbeUpdate.
REX_HOOK_RAW(sub_822498F8) {
  static const bool on = REXCVAR_GET(ap_dev_teleport_orb) >= 0 || !REXCVAR_GET(ap_dev_sweep).empty() ||
                         REXCVAR_GET(ap_dev_complete_race) >= 0;
  if (on) {
    const uint32_t character = AgentCharacter(base);
    if (character && ctx.r3.u32 && REX_LOAD_U32(ctx.r3.u32 + 304) == character) {
      g_controller = ctx.r3.u32;
      if (g_sweep.active && g_sweep.next && g_sweep.targets[g_sweep.next - 1].what != "jump")
        ClampFall(base, ctx.r3.u32);
    }
  }
  __imp__sub_822498F8(ctx, base);
}
