#include "bendy_bones.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace agent_builder {

namespace {

inline void XfPtRow4(const float p[3], const float m[16], float out[3]) {
  out[0] = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
  out[1] = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
  out[2] = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
}

inline void MulR3x4(const float* m, const float v[3], float out[3]) {
  out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2];
  out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6];
  out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10];
}

inline void MulRT3x4(const float* m, const float v[3], float out[3]) {
  out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2] + m[3];
  out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6] + m[7];
  out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10] + m[11];
}

inline float Len3(const float v[3]) {
  return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

inline bool Norm3Safe(float v[3]) {
  const float l = Len3(v);
  if (l < 1e-6f) return false;
  v[0] /= l; v[1] /= l; v[2] /= l;
  return true;
}

// Builds a column-vector 3x3 rotation matrix mapping unit vector a -> b.
void MakeRotFromTo3(const float a[3], const float b[3], float out[9]) {
  const float dot = std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0f, 1.0f);
  if (dot > 0.9999f) {
    out[0] = 1.0f; out[1] = 0.0f; out[2] = 0.0f;
    out[3] = 0.0f; out[4] = 1.0f; out[5] = 0.0f;
    out[6] = 0.0f; out[7] = 0.0f; out[8] = 1.0f;
    return;
  }
  float kx = a[1] * b[2] - a[2] * b[1];
  float ky = a[2] * b[0] - a[0] * b[2];
  float kz = a[0] * b[1] - a[1] * b[0];
  float kl = std::sqrt(kx * kx + ky * ky + kz * kz);
  if (kl < 1e-6f) {
    const float rx = (std::fabs(a[2]) > 0.9f) ? 1.0f : 0.0f;
    const float rz = (std::fabs(a[2]) > 0.9f) ? 0.0f : 1.0f;
    kx = a[1] * rz;
    ky = a[2] * rx - a[0] * rz;
    kz = -a[1] * rx;
    kl = std::sqrt(kx * kx + ky * ky + kz * kz);
    if (kl < 1e-6f) {
      out[0] = 1.0f; out[1] = 0.0f; out[2] = 0.0f;
      out[3] = 0.0f; out[4] = 1.0f; out[5] = 0.0f;
      out[6] = 0.0f; out[7] = 0.0f; out[8] = 1.0f;
      return;
    }
  }
  kx /= kl; ky /= kl; kz /= kl;
  const float ang = std::acos(dot);
  const float c = std::cos(ang), s = std::sin(ang), t = 1.0f - c;
  out[0] = t * kx * kx + c;      out[1] = t * kx * ky - s * kz; out[2] = t * kx * kz + s * ky;
  out[3] = t * kx * ky + s * kz; out[4] = t * ky * ky + c;      out[5] = t * ky * kz - s * kx;
  out[6] = t * kx * kz - s * ky; out[7] = t * ky * kz + s * kx; out[8] = t * kz * kz + c;
}

void Mul3x3(const float a[9], const float b[9], float out[9]) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r * 3 + c] = a[r * 3 + 0] * b[0 * 3 + c] +
                       a[r * 3 + 1] * b[1 * 3 + c] +
                       a[r * 3 + 2] * b[2 * 3 + c];
    }
  }
}

uint64_t HashTopology(const std::vector<CompiledBendyBone>& bones) {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ull; };
  mix(bones.size());
  for (const auto& b : bones) {
    mix(b.bone_idx);
    mix(b.parent_bone_idx);
    mix(static_cast<uint64_t>(b.profile_idx + 1));
    uint32_t u = 0;
    std::memcpy(&u, &b.seg_len, 4);
    mix(u);
  }
  return h;
}

bool IsCoreMapped(const BoneMap& map, int32_t src_idx) {
  return src_idx >= 0 && src_idx < static_cast<int32_t>(map.src_to_champ1.size()) &&
         map.src_to_champ1[src_idx] >= 0;
}

}  // namespace

uint32_t CountBendyChainBones(const std::vector<SourceBoneInfo>& src_bones,
                              const BoneMap& bone_map, int32_t root_src_idx,
                              const std::vector<std::string>& ignore_bones,
                              const std::vector<std::string>& all_roots,
                              bool ignore_other_roots) {
  if (root_src_idx < 0 || root_src_idx >= static_cast<int32_t>(src_bones.size())) return 0u;
  if (IsCoreMapped(bone_map, root_src_idx)) return 0u;

  std::unordered_set<std::string> ign(ignore_bones.begin(), ignore_bones.end());
  std::unordered_set<std::string> roots(all_roots.begin(), all_roots.end());
  if (ign.count(src_bones[root_src_idx].name) > 0u) return 0u;

  std::vector<std::vector<int32_t>> children(src_bones.size());
  for (size_t i = 0; i < src_bones.size(); ++i) {
    const int32_t p = src_bones[i].parent;
    if (p >= 0 && p < static_cast<int32_t>(src_bones.size())) children[p].push_back(static_cast<int32_t>(i));
  }

  uint32_t count = 0u;
  std::vector<int32_t> stack = {root_src_idx};
  std::unordered_set<int32_t> visited;
  while (!stack.empty()) {
    const int32_t cur = stack.back();
    stack.pop_back();
    if (!visited.insert(cur).second) continue;
    ++count;
    for (int32_t ch : children[cur]) {
      if (IsCoreMapped(bone_map, ch)) continue;
      if (ign.count(src_bones[ch].name) > 0u) continue;
      if (ignore_other_roots && roots.count(src_bones[ch].name) > 0u) continue;
      stack.push_back(ch);
    }
  }
  return count;
}

void CompileBendyBones(const std::vector<SourceBoneInfo>& src_bones,
                       const BoneMap& bone_map,
                       const std::vector<SourceBoneInfo>& transformed_bones,
                       const float retarget_pos_mats[kChamp1BoneCount * 16],
                       const std::vector<BendyProfile>& profiles,
                       std::vector<CompiledBendyBone>& out_bones,
                       std::unordered_map<int32_t, uint16_t>& out_src_to_extra) {
  out_bones.clear();
  out_src_to_extra.clear();
  if (src_bones.empty() || transformed_bones.size() != src_bones.size() || profiles.empty()) {
    return;
  }

  std::unordered_map<std::string, int32_t> name_to_src;
  std::vector<std::vector<int32_t>> children(src_bones.size());
  for (size_t i = 0; i < src_bones.size(); ++i) {
    name_to_src[src_bones[i].name] = static_cast<int32_t>(i);
    const int32_t p = src_bones[i].parent;
    if (p >= 0 && p < static_cast<int32_t>(src_bones.size())) {
      children[p].push_back(static_cast<int32_t>(i));
    }
  }

  // Gather all active root bone source indices so ignore_other_roots works across profiles.
  std::unordered_set<int32_t> all_root_srcs;
  for (const auto& prof : profiles) {
    if (!prof.enabled) continue;
    for (const auto& rname : prof.root_bones) {
      auto it = name_to_src.find(rname);
      if (it != name_to_src.end() && !IsCoreMapped(bone_map, it->second)) {
        all_root_srcs.insert(it->second);
      }
    }
  }

  // Compute each source bone's baked rest position (transformed by its nearest mapped CHAMP1 parent).
  auto baked_src_pos = [&](int32_t sidx, float out[3]) {
    const int32_t champ_p = ResolveBoneToChamp1(sidx, src_bones, bone_map);
    const int32_t cp = std::clamp<int32_t>(champ_p, 0, static_cast<int32_t>(kChamp1BoneCount) - 1);
    XfPtRow4(transformed_bones[sidx].model_pos, retarget_pos_mats + cp * 16u, out);
  };

  struct RootEntry {
    size_t prof_idx = 0u;
    int32_t root_s = -1;
    int32_t depth = 0;
  };
  auto bone_depth = [&](int32_t idx) -> int32_t {
    int32_t d = 0;
    int32_t cur = idx;
    while (cur >= 0 && cur < static_cast<int32_t>(src_bones.size()) && d < 512) {
      cur = src_bones[cur].parent;
      ++d;
    }
    return d;
  };
  std::vector<RootEntry> sorted_roots;
  for (size_t pi = 0; pi < profiles.size(); ++pi) {
    const auto& prof = profiles[pi];
    if (!prof.enabled) continue;
    std::unordered_set<std::string> ign(prof.ignore_bones.begin(), prof.ignore_bones.end());
    for (const auto& rname : prof.root_bones) {
      auto rit = name_to_src.find(rname);
      if (rit == name_to_src.end()) continue;
      const int32_t root_s = rit->second;
      if (IsCoreMapped(bone_map, root_s) || ign.count(rname) > 0u) continue;
      sorted_roots.push_back({pi, root_s, bone_depth(root_s)});
    }
  }
  std::stable_sort(sorted_roots.begin(), sorted_roots.end(),
                   [](const RootEntry& a, const RootEntry& b) { return a.depth < b.depth; });

  std::unordered_set<int32_t> claimed;
  for (const auto& re : sorted_roots) {
    if (out_bones.size() >= kMaxExtraBones) break;
    const size_t pi = re.prof_idx;
    const auto& prof = profiles[pi];
    const int32_t root_s = re.root_s;
    if (claimed.count(root_s) > 0u) continue;
    std::unordered_set<std::string> ign(prof.ignore_bones.begin(), prof.ignore_bones.end());

      // BFS ensures parent always precedes child (parent_bone_idx < bone_idx).
      struct QItem { int32_t src; uint16_t parent_idx; bool is_root; };
      uint16_t root_parent_idx = static_cast<uint16_t>(std::clamp<int32_t>(
          ResolveBoneToChamp1(src_bones[root_s].parent, src_bones, bone_map),
          0, static_cast<int32_t>(kChamp1BoneCount) - 1));
      if (!prof.ignore_other_roots) {
        int32_t p = src_bones[root_s].parent;
        for (int guard = 0; guard < 512 && p >= 0 && p < static_cast<int32_t>(src_bones.size()); ++guard) {
          if (IsCoreMapped(bone_map, p)) break;
          if (auto eit = out_src_to_extra.find(p); eit != out_src_to_extra.end()) {
            root_parent_idx = eit->second;
            break;
          }
          p = src_bones[p].parent;
        }
      }
      std::vector<QItem> queue = {{root_s, root_parent_idx, true}};
      size_t head = 0u;
      while (head < queue.size() && out_bones.size() < kMaxExtraBones) {
        const QItem it = queue[head++];
        if (!claimed.insert(it.src).second) continue;

        const uint16_t bidx = static_cast<uint16_t>(kChamp1BoneCount + out_bones.size());
        CompiledBendyBone cb{};
        cb.bone_idx = bidx;
        cb.parent_bone_idx = it.parent_idx;
        cb.src_bone_idx = it.src;
        cb.profile_idx = static_cast<int32_t>(pi);
        cb.name = src_bones[it.src].name;
        cb.is_root = it.is_root;
        baked_src_pos(it.src, cb.rest_pos);

        // Enqueue eligible children.
        std::vector<int32_t> kept_children;
        for (int32_t ch : children[it.src]) {
          if (IsCoreMapped(bone_map, ch)) continue;
          if (ign.count(src_bones[ch].name) > 0u) continue;
          if (claimed.count(ch) > 0u) continue;
          if (prof.ignore_other_roots && all_root_srcs.count(ch) > 0u) continue;
          kept_children.push_back(ch);
        }

        if (!kept_children.empty()) {
          float sum[3]{};
          for (int32_t ch : kept_children) {
            float cp[3]{};
            baked_src_pos(ch, cp);
            for (int k = 0; k < 3; ++k) sum[k] += cp[k];
          }
          const float inv = 1.0f / static_cast<float>(kept_children.size());
          for (int k = 0; k < 3; ++k) cb.tip_pos[k] = sum[k] * inv;
          for (int32_t ch : kept_children) {
            queue.push_back({ch, bidx, false});
          }
        } else {
          // Extrapolate leaf tail along parent -> self vector (or downward fallback).
          float dir[3] = {0.0f, -1.0f, 0.0f};
          if (src_bones[it.src].parent >= 0) {
            float pp[3]{};
            baked_src_pos(src_bones[it.src].parent, pp);
            float dv[3] = {cb.rest_pos[0] - pp[0], cb.rest_pos[1] - pp[1], cb.rest_pos[2] - pp[2]};
            if (Len3(dv) > 1e-3f) {
              const float l = std::clamp(Len3(dv), 0.05f, 0.16f);
              Norm3Safe(dv);
              dir[0] = dv[0] * l; dir[1] = dv[1] * l; dir[2] = dv[2] * l;
            } else {
              dir[1] = -0.08f;
            }
          } else {
            dir[1] = -0.08f;
          }
          for (int k = 0; k < 3; ++k) cb.tip_pos[k] = cb.rest_pos[k] + dir[k];
        }

        const float dvec[3] = {cb.tip_pos[0] - cb.rest_pos[0],
                               cb.tip_pos[1] - cb.rest_pos[1],
                               cb.tip_pos[2] - cb.rest_pos[2]};
        cb.seg_len = Len3(dvec);
        if (cb.seg_len < 0.015f) {
          cb.tip_pos[1] -= 0.06f;
          const float ndv[3] = {cb.tip_pos[0] - cb.rest_pos[0],
                                cb.tip_pos[1] - cb.rest_pos[1],
                                cb.tip_pos[2] - cb.rest_pos[2]};
          cb.seg_len = std::max(0.015f, Len3(ndv));
        }

        out_src_to_extra[it.src] = bidx;
        out_bones.push_back(std::move(cb));
      }
  }
}

void StepBendyBones(const std::vector<BendyProfile>& profiles,
                    const std::vector<CompiledBendyBone>& bones,
                    BendySimState& state,
                    float dt_sec,
                    const float champ_joint_pos[kChamp1BoneCount * 3],
                    float inout_pal[kMaxTotalBones * 12],
                    std::vector<float>* out_anchors_xyz,
                    std::vector<float>* out_tips_xyz,
                    const float avatar_rest_pos[kChamp1BoneCount * 3]) {
  if (out_anchors_xyz) out_anchors_xyz->resize(bones.size() * 3u);
  if (out_tips_xyz) out_tips_xyz->resize(bones.size() * 3u);
  if (bones.empty() || profiles.empty()) {
    state.particles.clear();
    return;
  }

  const uint64_t sig = HashTopology(bones);
  if (state.topology_sig != sig || state.particles.size() != bones.size()) {
    state.particles.assign(bones.size(), BendySimParticle{});
    state.topology_sig = sig;
  }

  const float dt_clamped = std::clamp(dt_sec, 0.0f, 0.05f);
  const int substeps = (dt_clamped > 1e-5f)
                           ? std::clamp(static_cast<int>(std::ceil(dt_clamped * 120.0f)), 1, 6)
                           : 0;
  const float sub_dt = (substeps > 0) ? (dt_clamped / static_cast<float>(substeps)) : 0.0f;
  const float imp[3] = {state.pending_impulse[0], state.pending_impulse[1], state.pending_impulse[2]};
  state.pending_impulse[0] = state.pending_impulse[1] = state.pending_impulse[2] = 0.0f;
  state.sim_time += dt_clamped;

  // Rest-safe sphere collider: never pushes farther than the bone's own rest clearance,
  // so bones anchored inside/near a body sphere (like tails or bangs) never explode at rest.
  auto push_sphere_safe = [](float p[3], float v[3], const float c[3], float rad,
                             const float b_rest_tip[3], const float col_rest[3]) {
    if (rad <= 1e-4f) return;
    const float rest_dx = b_rest_tip[0] - col_rest[0];
    const float rest_dy = b_rest_tip[1] - col_rest[1];
    const float rest_dz = b_rest_tip[2] - col_rest[2];
    const float rest_dist = std::sqrt(rest_dx * rest_dx + rest_dy * rest_dy + rest_dz * rest_dz);
    const float eff_rad = std::min(rad, rest_dist - 0.005f);
    if (eff_rad <= 1e-4f) return;
    float d[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    const float dist = Len3(d);
    if (dist < eff_rad) {
      if (dist > 1e-5f) {
        const float nx = d[0] / dist, ny = d[1] / dist, nz = d[2] / dist;
        p[0] = c[0] + nx * eff_rad;
        p[1] = c[1] + ny * eff_rad;
        p[2] = c[2] + nz * eff_rad;
        const float vn = v[0] * nx + v[1] * ny + v[2] * nz;
        if (vn < 0.0f) {
          v[0] -= vn * nx;
          v[1] -= vn * ny;
          v[2] -= vn * nz;
        }
      }
    }
  };

  for (size_t i = 0; i < bones.size(); ++i) {
    const auto& b = bones[i];
    if (b.bone_idx >= kMaxTotalBones || b.parent_bone_idx >= b.bone_idx) continue;
    const size_t pi = static_cast<size_t>(
        std::clamp<int32_t>(b.profile_idx, 0, static_cast<int32_t>(profiles.size()) - 1));
    const auto& prof = profiles[pi];
    const float* pm = inout_pal + b.parent_bone_idx * 12u;

    float head_now[3]{}, rest_tip[3]{};
    MulRT3x4(pm, b.rest_pos, head_now);
    MulRT3x4(pm, b.tip_pos, rest_tip);

    auto& pt = state.particles[i];
    if (!pt.initialized || !prof.enabled) {
      std::memcpy(pt.prev_anchor, head_now, 12);
      std::memcpy(pt.cur_tip, rest_tip, 12);
      pt.vel[0] = pt.vel[1] = pt.vel[2] = 0.0f;
      pt.initialized = true;
    } else {
      const float adx = head_now[0] - pt.prev_anchor[0];
      const float ady = head_now[1] - pt.prev_anchor[1];
      const float adz = head_now[2] - pt.prev_anchor[2];
      const float adist = std::sqrt(adx * adx + ady * ady + adz * adz);
      if (!std::isfinite(adist) || !std::isfinite(pt.cur_tip[0]) ||
          !std::isfinite(pt.cur_tip[1]) || !std::isfinite(pt.cur_tip[2]) || adist > 2.0f) {
        std::memcpy(pt.cur_tip, rest_tip, 12);
        pt.vel[0] = pt.vel[1] = pt.vel[2] = 0.0f;
      } else if (substeps > 0 && sub_dt > 0.0f) {
        // Apply optional test impulse gently, scaled by bone freedom.
        const float imp_scale = b.is_root ? 0.35f : 0.65f;
        pt.vel[0] += imp[0] * imp_scale;
        pt.vel[1] += imp[1] * imp_scale;
        pt.vel[2] += imp[2] * imp_scale;

        const float imm = std::clamp(prof.immobile, 0.0f, 1.0f);
        // Unconditionally stable implicit Euler harmonic spring (identical feel at any FPS).
        const float omega = 4.0f + std::clamp(prof.pull, 0.0f, 1.0f) * 18.0f +
                            std::clamp(prof.spring, 0.0f, 1.0f) * 10.0f;
        const float zeta = 0.45f + std::clamp(prof.damping, 0.0f, 1.0f) * 1.15f;
        const float k = omega * omega;
        const float c = 2.0f * zeta * omega;
        const float denom = 1.0f + c * sub_dt + k * sub_dt * sub_dt;
        const float max_ang_rad = std::clamp(prof.max_angle_deg, 0.0f, 170.0f) *
                                  (3.14159265358979323846f / 180.0f);
        const float min_cos = std::cos(max_ang_rad);
        const float pad = std::max(0.0f, prof.collide_padding) + std::max(0.0f, prof.max_radius);
        const float max_speed = 3.5f;

        for (int s = 0; s < substeps; ++s) {
          // Move tip with fraction of parent motion to suppress extreme sprint drag.
          pt.cur_tip[0] += (adx / static_cast<float>(substeps)) * imm;
          pt.cur_tip[1] += (ady / static_cast<float>(substeps)) * imm;
          pt.cur_tip[2] += (adz / static_cast<float>(substeps)) * imm;

          float ext_x = 0.0f, ext_y = -prof.gravity * 3.0f, ext_z = 0.0f;
          if (prof.wind_strength > 1e-4f) {
            const float ph = state.sim_time * 2.1f + static_cast<float>(i) * 0.65f;
            const float wa = prof.wind_strength * 2.4f;
            ext_x += std::sin(ph) * wa;
            ext_z += std::cos(ph * 0.71f) * wa * 0.65f;
          }

          pt.vel[0] = (pt.vel[0] + sub_dt * (k * (rest_tip[0] - pt.cur_tip[0]) + ext_x)) / denom;
          pt.vel[1] = (pt.vel[1] + sub_dt * (k * (rest_tip[1] - pt.cur_tip[1]) + ext_y)) / denom;
          pt.vel[2] = (pt.vel[2] + sub_dt * (k * (rest_tip[2] - pt.cur_tip[2]) + ext_z)) / denom;

          const float vlen = Len3(pt.vel);
          if (vlen > max_speed) {
            const float sc = max_speed / vlen;
            pt.vel[0] *= sc; pt.vel[1] *= sc; pt.vel[2] *= sc;
          }

          pt.cur_tip[0] += pt.vel[0] * sub_dt;
          pt.cur_tip[1] += pt.vel[1] * sub_dt;
          pt.cur_tip[2] += pt.vel[2] * sub_dt;

          if (champ_joint_pos) {
            const float* hd_rest = avatar_rest_pos ? (avatar_rest_pos + 34u * 3u) : kChamp1Bones[34].model_pos;
            const float* ch_rest = avatar_rest_pos ? (avatar_rest_pos + 14u * 3u) : kChamp1Bones[14].model_pos;
            const float* hp_rest = avatar_rest_pos ? (avatar_rest_pos + 1u * 3u) : kChamp1Bones[1].model_pos;
            if (prof.collide_head) {
              push_sphere_safe(pt.cur_tip, pt.vel, champ_joint_pos + 34u * 3u, 0.11f + pad,
                               b.tip_pos, hd_rest);
            }
            if (prof.collide_chest) {
              push_sphere_safe(pt.cur_tip, pt.vel, champ_joint_pos + 14u * 3u, 0.14f + pad,
                               b.tip_pos, ch_rest);
            }
            if (prof.collide_hips) {
              push_sphere_safe(pt.cur_tip, pt.vel, champ_joint_pos + 1u * 3u, 0.15f + pad,
                               b.tip_pos, hp_rest);
            }
          }

          // Direction cone limit + velocity tangent projection (no fake bounce energy).
          float cur_dir[3] = {pt.cur_tip[0] - head_now[0],
                              pt.cur_tip[1] - head_now[1],
                              pt.cur_tip[2] - head_now[2]};
          float rest_dir[3] = {rest_tip[0] - head_now[0],
                               rest_tip[1] - head_now[1],
                               rest_tip[2] - head_now[2]};
          const bool rest_ok = Norm3Safe(rest_dir);
          if (!Norm3Safe(cur_dir) && rest_ok) std::memcpy(cur_dir, rest_dir, 12);
          if (rest_ok) {
            const float cd = std::clamp(
                cur_dir[0] * rest_dir[0] + cur_dir[1] * rest_dir[1] + cur_dir[2] * rest_dir[2],
                -1.0f, 1.0f);
            if (cd < min_cos) {
              float perp[3] = {cur_dir[0] - rest_dir[0] * cd,
                               cur_dir[1] - rest_dir[1] * cd,
                               cur_dir[2] - rest_dir[2] * cd};
              if (Norm3Safe(perp)) {
                const float sin_a = std::sqrt(std::max(0.0f, 1.0f - min_cos * min_cos));
                for (int kk = 0; kk < 3; ++kk) {
                  cur_dir[kk] = rest_dir[kk] * min_cos + perp[kk] * sin_a;
                }
                const float v_out = pt.vel[0] * perp[0] + pt.vel[1] * perp[1] + pt.vel[2] * perp[2];
                if (v_out > 0.0f) {
                  pt.vel[0] -= perp[0] * v_out;
                  pt.vel[1] -= perp[1] * v_out;
                  pt.vel[2] -= perp[2] * v_out;
                }
              } else {
                std::memcpy(cur_dir, rest_dir, 12);
              }
            }
          }

          // Hard segment length constraint + strip radial velocity (zero stretch, zero ringing).
          pt.cur_tip[0] = head_now[0] + cur_dir[0] * b.seg_len;
          pt.cur_tip[1] = head_now[1] + cur_dir[1] * b.seg_len;
          pt.cur_tip[2] = head_now[2] + cur_dir[2] * b.seg_len;
          const float v_rad = pt.vel[0] * cur_dir[0] + pt.vel[1] * cur_dir[1] + pt.vel[2] * cur_dir[2];
          pt.vel[0] -= cur_dir[0] * v_rad;
          pt.vel[1] -= cur_dir[1] * v_rad;
          pt.vel[2] -= cur_dir[2] * v_rad;
        }
      }
      std::memcpy(pt.prev_anchor, head_now, 12);
    }

    if (out_anchors_xyz) std::memcpy(out_anchors_xyz->data() + i * 3u, head_now, 12);
    if (out_tips_xyz) std::memcpy(out_tips_xyz->data() + i * 3u, pt.cur_tip, 12);

    // Build exact skinning matrix pivoting at b.rest_pos -> head_now with swing R_swing * R_p.
    float rest_dir_local[3] = {b.tip_pos[0] - b.rest_pos[0],
                               b.tip_pos[1] - b.rest_pos[1],
                               b.tip_pos[2] - b.rest_pos[2]};
    float rest_dir_p[3]{};
    MulR3x4(pm, rest_dir_local, rest_dir_p);
    float cur_dir[3] = {pt.cur_tip[0] - head_now[0],
                        pt.cur_tip[1] - head_now[1],
                        pt.cur_tip[2] - head_now[2]};
    float r_swing[9]{};
    if (Norm3Safe(rest_dir_p) && Norm3Safe(cur_dir)) {
      MakeRotFromTo3(rest_dir_p, cur_dir, r_swing);
    } else {
      r_swing[0] = r_swing[4] = r_swing[8] = 1.0f;
    }
    const float r_p[9] = {pm[0], pm[1], pm[2], pm[4], pm[5], pm[6], pm[8], pm[9], pm[10]};
    float r_b[9]{};
    Mul3x3(r_swing, r_p, r_b);

    const float rpiv[3] = {
        r_b[0] * b.rest_pos[0] + r_b[1] * b.rest_pos[1] + r_b[2] * b.rest_pos[2],
        r_b[3] * b.rest_pos[0] + r_b[4] * b.rest_pos[1] + r_b[5] * b.rest_pos[2],
        r_b[6] * b.rest_pos[0] + r_b[7] * b.rest_pos[1] + r_b[8] * b.rest_pos[2],
    };
    float* dst = inout_pal + b.bone_idx * 12u;
    dst[0] = r_b[0]; dst[1] = r_b[1]; dst[2] = r_b[2];  dst[3] = head_now[0] - rpiv[0];
    dst[4] = r_b[3]; dst[5] = r_b[4]; dst[6] = r_b[5];  dst[7] = head_now[1] - rpiv[1];
    dst[8] = r_b[6]; dst[9] = r_b[7]; dst[10] = r_b[8]; dst[11] = head_now[2] - rpiv[2];
  }
}

}  // namespace agent_builder
