#include "custom_agent/custom_agent_renderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "cd2_log.h"
#include "custom_agent/avatar_cache_crypto.h"
#include "renderer/shader_cache.h"

namespace crackdown2::custom_agent {

namespace {

using crackdown2::renderer::D3D12Backend;
using crackdown2::renderer::ShaderCache;

std::string ReadEnvPath() {
  char* v = nullptr;
  size_t len = 0;
  std::string out;
  if (_dupenv_s(&v, &len, "CD2_CUSTOM_AGENT") == 0 && v) {
    out = v;
    std::free(v);
  }
  return out;
}

const std::string& EnvOverrideBundlePath() {
  static const std::string p = ReadEnvPath();
  return p;
}

struct Champ1JointRef {
  int32_t parent;
  float pos[3];
};

// Canonical CHAMP1L5_Body.B_PSKL hierarchy & rest positions (54 bones, parent < index).
inline constexpr Champ1JointRef kChamp1JointRef[kCanonicalBoneCount] = {
    {-1, {0.0f, 0.0f, 0.0f}},
    {0, {-0.000289f, 0.950618f, 0.019981f}},
    {1, {0.09869f, 0.950619f, 0.019979f}},
    {2, {0.162293f, 0.517683f, -0.000767f}},
    {3, {0.189473f, 0.123925f, -0.136747f}},
    {4, {0.245374f, 0.015561f, 0.042984f}},
    {2, {0.098691f, 0.950618f, 0.019979f}},
    {1, {-0.099267f, 0.950617f, 0.019979f}},
    {7, {-0.16287f, 0.517683f, -0.000766f}},
    {8, {-0.190051f, 0.123925f, -0.136745f}},
    {9, {-0.245953f, 0.015561f, 0.042987f}},
    {7, {-0.099267f, 0.950618f, 0.01998f}},
    {1, {0.0f, 1.044165f, 0.01785f}},
    {12, {0.0f, 1.150643f, 0.02353f}},
    {13, {0.0f, 1.272947f, 0.013657f}},
    {14, {0.04516f, 1.45292f, -0.031732f}},
    {15, {0.184015f, 1.432173f, -0.046348f}},
    {16, {0.413894f, 1.263732f, -0.09999f}},
    {17, {0.413891f, 1.263728f, -0.099991f}},
    {17, {0.616657f, 1.115215f, -0.059894f}},
    {19, {0.622932f, 1.093286f, -0.009889f}},
    {20, {0.620973f, 1.070921f, 0.0133f}},
    {21, {0.622144f, 1.036221f, 0.036386f}},
    {19, {0.678388f, 1.055304f, -0.013197f}},
    {23, {0.702844f, 1.018243f, -0.002331f}},
    {24, {0.69976f, 0.984603f, 0.002833f}},
    {19, {0.680107f, 1.052405f, -0.043175f}},
    {26, {0.716472f, 1.013428f, -0.041535f}},
    {27, {0.719901f, 0.982016f, -0.04073f}},
    {19, {0.68299f, 1.04752f, -0.094912f}},
    {29, {0.701343f, 1.018436f, -0.111297f}},
    {30, {0.699055f, 0.995565f, -0.11897f}},
    {16, {0.184009f, 1.432166f, -0.04635f}},
    {14, {0.0f, 1.532419f, -0.06748f}},
    {33, {-1e-06f, 1.606801f, -0.036471f}},
    {14, {-0.04516f, 1.45292f, -0.031732f}},
    {35, {-0.184015f, 1.432173f, -0.046348f}},
    {36, {-0.413894f, 1.263732f, -0.09999f}},
    {37, {-0.413891f, 1.263728f, -0.09999f}},
    {37, {-0.616659f, 1.115215f, -0.059893f}},
    {39, {-0.657089f, 1.046247f, -0.049477f}},
    {39, {-0.622931f, 1.093286f, -0.009888f}},
    {41, {-0.620972f, 1.070921f, 0.013299f}},
    {42, {-0.622143f, 1.036222f, 0.036386f}},
    {39, {-0.678387f, 1.055304f, -0.013196f}},
    {44, {-0.702843f, 1.018243f, -0.00233f}},
    {45, {-0.69976f, 0.984603f, 0.002834f}},
    {39, {-0.680108f, 1.052405f, -0.043174f}},
    {47, {-0.716471f, 1.013427f, -0.041534f}},
    {48, {-0.7199f, 0.982015f, -0.040729f}},
    {39, {-0.682989f, 1.047519f, -0.094911f}},
    {50, {-0.701344f, 1.018436f, -0.111299f}},
    {51, {-0.699055f, 0.995565f, -0.11897f}},
    {36, {-0.18401f, 1.432166f, -0.046349f}},
};

void RetargetPaletteToAvatarRest(const float champ_pal[kCanonicalBoneCount * 12],
                                 const float avatar_rest_pos[kCanonicalBoneCount * 3],
                                 float out_pal[kCanonicalBoneCount * 12],
                                 float out_joint_pos[kCanonicalBoneCount * 3]) {
  auto mul_r = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10];
  };
  auto mul_rt = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2] + m[3];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6] + m[7];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10] + m[11];
  };

  float w_now[kCanonicalBoneCount][3]{};
  const float leg_ref_y = 0.5f * (avatar_rest_pos[2 * 3 + 1] + avatar_rest_pos[7 * 3 + 1]);
  const float champ_pelv_y = kChamp1JointRef[1].pos[1];
  const float dp_scale =
      (champ_pelv_y > 0.1f && leg_ref_y > 0.1f) ? std::clamp(leg_ref_y / champ_pelv_y, 0.5f, 1.5f) : 1.0f;

  for (uint32_t b = 0u; b < kCanonicalBoneCount; ++b) {
    const float* m = champ_pal + b * 12u;
    const float* p_av = avatar_rest_pos + b * 3u;
    if (b == 0u) {
      mul_rt(m, p_av, w_now[0]);
    } else if (b == 1u) {
      const float* m0 = champ_pal;
      float c_now[3]{}, c_pred[3]{}, av_pred[3]{};
      mul_rt(m, kChamp1JointRef[1].pos, c_now);
      mul_rt(m0, kChamp1JointRef[1].pos, c_pred);
      mul_rt(m0, p_av, av_pred);
      for (int k = 0; k < 3; ++k) w_now[1][k] = av_pred[k] + (c_now[k] - c_pred[k]) * dp_scale;
    } else {
      const int32_t p = kChamp1JointRef[b].parent;
      const float* pp_av = avatar_rest_pos + p * 3u;
      const float d[3] = {p_av[0] - pp_av[0], p_av[1] - pp_av[1], p_av[2] - pp_av[2]};
      float rd[3]{};
      mul_r(champ_pal + p * 12u, d, rd);
      for (int k = 0; k < 3; ++k) w_now[b][k] = w_now[p][k] + rd[k];
    }

    if (out_joint_pos) {
      out_joint_pos[b * 3u + 0] = w_now[b][0];
      out_joint_pos[b * 3u + 1] = w_now[b][1];
      out_joint_pos[b * 3u + 2] = w_now[b][2];
    }

    float r_piv[3]{};
    mul_r(m, p_av, r_piv);
    float* dst = out_pal + b * 12u;
    dst[0] = m[0]; dst[1] = m[1]; dst[2] = m[2];   dst[3] = w_now[b][0] - r_piv[0];
    dst[4] = m[4]; dst[5] = m[5]; dst[6] = m[6];   dst[7] = w_now[b][1] - r_piv[1];
    dst[8] = m[8]; dst[9] = m[9]; dst[10] = m[10]; dst[11] = w_now[b][2] - r_piv[2];
  }
}

// World-space Bendy Bones solver: transforms parent matrices into world space so character
// running/turning/jumping creates natural trailing inertia, then converts solved extra-bone
// matrices back into local model space for the GPU skinning shader.
void StepBendyBonesWorldSpace(const std::vector<BendyProfileDef>& profiles,
                              const std::vector<ExtraBoneDef>& bones,
                              const float world[16],
                              const float base_joint_pos[kCanonicalBoneCount * 3],
                              const float rest_bone_pos[kCanonicalBoneCount * 3],
                              bool has_rest_bone_pos,
                              std::vector<BendyParticle>& particles,
                              float& sim_time,
                              float dt_sec,
                              float inout_pal[kMaxTotalBones * 12]) {
  if (bones.empty() || profiles.empty()) return;
  if (particles.size() != bones.size()) particles.assign(bones.size(), BendyParticle{});

  auto len3 = [](const float v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  };
  auto norm3 = [&](float v[3]) -> bool {
    const float l = len3(v);
    if (l < 1e-6f) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
  };
  auto mul_pt_row4 = [](const float p[3], const float m[16], float out[3]) {
    out[0] = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
    out[1] = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
    out[2] = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
  };
  auto mul_dir_row4 = [](const float d[3], const float m[16], float out[3]) {
    out[0] = d[0] * m[0] + d[1] * m[4] + d[2] * m[8];
    out[1] = d[0] * m[1] + d[1] * m[5] + d[2] * m[9];
    out[2] = d[0] * m[2] + d[1] * m[6] + d[2] * m[10];
  };
  auto mul_rt34 = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2] + m[3];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6] + m[7];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10] + m[11];
  };
  auto mul_r34 = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10];
  };
  auto make_rot_from_to = [](const float a[3], const float b[3], float out[9]) {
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
  };
  const float sx = std::sqrt(world[0]*world[0] + world[1]*world[1] + world[2]*world[2]);
  const float wscale = (sx > 1e-5f) ? sx : 1.0f;
  auto push_sphere_safe = [&](float p[3], float v[3], const float c[3], float rad,
                              const float b_rest_tip_m[3], const float col_rest_m[3]) {
    if (rad <= 1e-4f) return;
    const float rdx = b_rest_tip_m[0] - col_rest_m[0];
    const float rdy = b_rest_tip_m[1] - col_rest_m[1];
    const float rdz = b_rest_tip_m[2] - col_rest_m[2];
    const float rest_dist_w = std::sqrt(rdx * rdx + rdy * rdy + rdz * rdz) * wscale;
    const float eff_rad = std::min(rad, rest_dist_w - 0.005f * wscale);
    if (eff_rad <= 1e-4f) return;
    float d[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    const float dist = len3(d);
    if (dist < eff_rad && dist > 1e-5f) {
      const float nx = d[0] / dist, ny = d[1] / dist, nz = d[2] / dist;
      p[0] = c[0] + nx * eff_rad;
      p[1] = c[1] + ny * eff_rad;
      p[2] = c[2] + nz * eff_rad;
      const float vn = v[0] * nx + v[1] * ny + v[2] * nz;
      if (vn < 0.0f) {
        v[0] -= vn * nx; v[1] -= vn * ny; v[2] -= vn * nz;
      }
    }
  };

  // Compute inverse of rigid+uniform-scale row-vector world matrix (for transforming world -> model).
  const float inv_s2 = 1.0f / (wscale * wscale);
  float world_inv_r[9] = {
      world[0] * inv_s2, world[1] * inv_s2, world[2] * inv_s2,
      world[4] * inv_s2, world[5] * inv_s2, world[6] * inv_s2,
      world[8] * inv_s2, world[9] * inv_s2, world[10] * inv_s2,
  };
  auto world_dir_to_model = [&](const float wd[3], float md[3]) {
    md[0] = wd[0] * world_inv_r[0] + wd[1] * world_inv_r[1] + wd[2] * world_inv_r[2];
    md[1] = wd[0] * world_inv_r[3] + wd[1] * world_inv_r[4] + wd[2] * world_inv_r[5];
    md[2] = wd[0] * world_inv_r[6] + wd[1] * world_inv_r[7] + wd[2] * world_inv_r[8];
  };

  const float dt_clamped = std::clamp(dt_sec, 0.0f, 0.05f);
  const int substeps = (dt_clamped > 1e-5f)
                           ? std::clamp(static_cast<int>(std::ceil(dt_clamped * 120.0f)), 1, 6)
                           : 0;
  const float sub_dt = (substeps > 0) ? (dt_clamped / static_cast<float>(substeps)) : 0.0f;
  sim_time += dt_clamped;

  float head_col_w[3]{}, chest_col_w[3]{}, hips_col_w[3]{};
  mul_pt_row4(base_joint_pos + 34u * 3u, world, head_col_w);
  mul_pt_row4(base_joint_pos + 14u * 3u, world, chest_col_w);
  mul_pt_row4(base_joint_pos + 1u * 3u, world, hips_col_w);
  const float* head_rest_m = has_rest_bone_pos ? (rest_bone_pos + 34u * 3u) : kChamp1JointRef[34].pos;
  const float* chest_rest_m = has_rest_bone_pos ? (rest_bone_pos + 14u * 3u) : kChamp1JointRef[14].pos;
  const float* hips_rest_m = has_rest_bone_pos ? (rest_bone_pos + 1u * 3u) : kChamp1JointRef[1].pos;

  for (size_t i = 0; i < bones.size(); ++i) {
    const auto& b = bones[i];
    if (b.bone_idx >= kMaxTotalBones || b.parent_bone_idx >= b.bone_idx) continue;
    const auto& prof = profiles[std::clamp<int32_t>(
        b.profile_idx, 0, static_cast<int32_t>(profiles.size()) - 1)];
    const float* pm = inout_pal + b.parent_bone_idx * 12u;

    float head_m[3]{}, rest_tip_m[3]{}, head_w[3]{}, rest_tip_w[3]{};
    mul_rt34(pm, b.rest_pos, head_m);
    mul_rt34(pm, b.tip_pos, rest_tip_m);
    mul_pt_row4(head_m, world, head_w);
    mul_pt_row4(rest_tip_m, world, rest_tip_w);
    const float seg_len_w = b.seg_len * wscale;

    auto& pt = particles[i];
    if (!pt.initialized || !prof.enabled) {
      std::memcpy(pt.prev_anchor, head_w, 12);
      std::memcpy(pt.cur_tip, rest_tip_w, 12);
      pt.vel[0] = pt.vel[1] = pt.vel[2] = 0.0f;
      pt.initialized = true;
    } else {
      const float adx = head_w[0] - pt.prev_anchor[0];
      const float ady = head_w[1] - pt.prev_anchor[1];
      const float adz = head_w[2] - pt.prev_anchor[2];
      const float adist = std::sqrt(adx * adx + ady * ady + adz * adz);
      if (!std::isfinite(adist) || !std::isfinite(pt.cur_tip[0]) ||
          !std::isfinite(pt.cur_tip[1]) || !std::isfinite(pt.cur_tip[2]) ||
          adist > 2.0f * wscale) {
        std::memcpy(pt.cur_tip, rest_tip_w, 12);
        pt.vel[0] = pt.vel[1] = pt.vel[2] = 0.0f;
      } else if (substeps > 0 && sub_dt > 0.0f) {
        const float imm = std::clamp(prof.immobile, 0.0f, 1.0f);
        const float omega = 4.0f + std::clamp(prof.pull, 0.0f, 1.0f) * 18.0f +
                            std::clamp(prof.spring, 0.0f, 1.0f) * 10.0f;
        const float zeta = 0.45f + std::clamp(prof.damping, 0.0f, 1.0f) * 1.15f;
        const float k = omega * omega;
        const float c = 2.0f * zeta * omega;
        const float denom = 1.0f + c * sub_dt + k * sub_dt * sub_dt;
        const float min_cos = std::cos(prof.max_angle_deg * (3.14159265358979323846f / 180.0f));
        const float pad = (prof.collide_padding + prof.max_radius) * wscale;
        const float max_speed = 3.5f * wscale;

        for (int s = 0; s < substeps; ++s) {
          pt.cur_tip[0] += (adx / static_cast<float>(substeps)) * imm;
          pt.cur_tip[1] += (ady / static_cast<float>(substeps)) * imm;
          pt.cur_tip[2] += (adz / static_cast<float>(substeps)) * imm;

          float ext_x = 0.0f, ext_y = -prof.gravity * 3.0f * wscale, ext_z = 0.0f;
          if (prof.wind_strength > 1e-4f) {
            const float ph = sim_time * 2.1f + static_cast<float>(i) * 0.65f;
            const float wa = prof.wind_strength * 2.4f * wscale;
            ext_x += std::sin(ph) * wa;
            ext_z += std::cos(ph * 0.71f) * wa * 0.65f;
          }

          pt.vel[0] = (pt.vel[0] + sub_dt * (k * (rest_tip_w[0] - pt.cur_tip[0]) + ext_x)) / denom;
          pt.vel[1] = (pt.vel[1] + sub_dt * (k * (rest_tip_w[1] - pt.cur_tip[1]) + ext_y)) / denom;
          pt.vel[2] = (pt.vel[2] + sub_dt * (k * (rest_tip_w[2] - pt.cur_tip[2]) + ext_z)) / denom;

          const float vlen = len3(pt.vel);
          if (vlen > max_speed) {
            const float sc = max_speed / vlen;
            pt.vel[0] *= sc; pt.vel[1] *= sc; pt.vel[2] *= sc;
          }

          pt.cur_tip[0] += pt.vel[0] * sub_dt;
          pt.cur_tip[1] += pt.vel[1] * sub_dt;
          pt.cur_tip[2] += pt.vel[2] * sub_dt;

          if (prof.collide_head) push_sphere_safe(pt.cur_tip, pt.vel, head_col_w, 0.11f * wscale + pad, b.tip_pos, head_rest_m);
          if (prof.collide_chest) push_sphere_safe(pt.cur_tip, pt.vel, chest_col_w, 0.14f * wscale + pad, b.tip_pos, chest_rest_m);
          if (prof.collide_hips) push_sphere_safe(pt.cur_tip, pt.vel, hips_col_w, 0.15f * wscale + pad, b.tip_pos, hips_rest_m);

          float cur_dir[3] = {pt.cur_tip[0] - head_w[0], pt.cur_tip[1] - head_w[1], pt.cur_tip[2] - head_w[2]};
          float rest_dir[3] = {rest_tip_w[0] - head_w[0], rest_tip_w[1] - head_w[1], rest_tip_w[2] - head_w[2]};
          const bool rest_ok = norm3(rest_dir);
          if (!norm3(cur_dir) && rest_ok) std::memcpy(cur_dir, rest_dir, 12);
          if (rest_ok) {
            const float cd = std::clamp(cur_dir[0]*rest_dir[0] + cur_dir[1]*rest_dir[1] + cur_dir[2]*rest_dir[2], -1.0f, 1.0f);
            if (cd < min_cos) {
              float perp[3] = {cur_dir[0] - rest_dir[0]*cd, cur_dir[1] - rest_dir[1]*cd, cur_dir[2] - rest_dir[2]*cd};
              if (norm3(perp)) {
                const float sa = std::sqrt(std::max(0.0f, 1.0f - min_cos * min_cos));
                for (int kk = 0; kk < 3; ++kk) cur_dir[kk] = rest_dir[kk] * min_cos + perp[kk] * sa;
                const float v_out = pt.vel[0]*perp[0] + pt.vel[1]*perp[1] + pt.vel[2]*perp[2];
                if (v_out > 0.0f) {
                  pt.vel[0] -= perp[0] * v_out; pt.vel[1] -= perp[1] * v_out; pt.vel[2] -= perp[2] * v_out;
                }
              } else {
                std::memcpy(cur_dir, rest_dir, 12);
              }
            }
          }
          pt.cur_tip[0] = head_w[0] + cur_dir[0] * seg_len_w;
          pt.cur_tip[1] = head_w[1] + cur_dir[1] * seg_len_w;
          pt.cur_tip[2] = head_w[2] + cur_dir[2] * seg_len_w;
          const float v_rad = pt.vel[0]*cur_dir[0] + pt.vel[1]*cur_dir[1] + pt.vel[2]*cur_dir[2];
          pt.vel[0] -= cur_dir[0] * v_rad; pt.vel[1] -= cur_dir[1] * v_rad; pt.vel[2] -= cur_dir[2] * v_rad;
        }
      }
      std::memcpy(pt.prev_anchor, head_w, 12);
    }

    // Bring solved tip direction back to model space and compose swing with parent rotation.
    float cur_dir_w[3] = {pt.cur_tip[0] - head_w[0], pt.cur_tip[1] - head_w[1], pt.cur_tip[2] - head_w[2]};
    float cur_dir_m[3]{};
    world_dir_to_model(cur_dir_w, cur_dir_m);
    float rest_dir_local[3] = {b.tip_pos[0] - b.rest_pos[0], b.tip_pos[1] - b.rest_pos[1], b.tip_pos[2] - b.rest_pos[2]};
    float rest_dir_p[3]{};
    mul_r34(pm, rest_dir_local, rest_dir_p);
    float r_swing[9]{};
    if (norm3(rest_dir_p) && norm3(cur_dir_m)) {
      make_rot_from_to(rest_dir_p, cur_dir_m, r_swing);
    } else {
      r_swing[0] = r_swing[4] = r_swing[8] = 1.0f;
    }
    const float r_p[9] = {pm[0], pm[1], pm[2], pm[4], pm[5], pm[6], pm[8], pm[9], pm[10]};
    float r_b[9]{};
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        r_b[r * 3 + c] = r_swing[r * 3 + 0] * r_p[0 * 3 + c] +
                         r_swing[r * 3 + 1] * r_p[1 * 3 + c] +
                         r_swing[r * 3 + 2] * r_p[2 * 3 + c];
      }
    }
    const float rpiv[3] = {
        r_b[0] * b.rest_pos[0] + r_b[1] * b.rest_pos[1] + r_b[2] * b.rest_pos[2],
        r_b[3] * b.rest_pos[0] + r_b[4] * b.rest_pos[1] + r_b[5] * b.rest_pos[2],
        r_b[6] * b.rest_pos[0] + r_b[7] * b.rest_pos[1] + r_b[8] * b.rest_pos[2],
    };
    float* dst = inout_pal + b.bone_idx * 12u;
    dst[0] = r_b[0]; dst[1] = r_b[1]; dst[2] = r_b[2];  dst[3] = head_m[0] - rpiv[0];
    dst[4] = r_b[3]; dst[5] = r_b[4]; dst[6] = r_b[5];  dst[7] = head_m[1] - rpiv[1];
    dst[8] = r_b[6]; dst[9] = r_b[7]; dst[10] = r_b[8]; dst[11] = head_m[2] - rpiv[2];
  }
  (void)mul_dir_row4;
}

struct GuestDrawTls {
  bool active = false;
  bool consumed = false;
  uint32_t owner_obj = 0;
  uint32_t bundle_id = 0;
  uint32_t pass = 0;
  uint32_t armor_lv = 0;
  uint32_t tint_argb = 0xFFFFFFFFu;
  uint32_t bone_count = 0;
  float world[16]{};
  float bone_pal[kCanonicalBoneCount * 12]{};
};

thread_local GuestDrawTls t_guest_draw{};

struct alignas(256) DrawCB {
  float world[16];
  float view_proj[16];
  float bone_rows[kMaxTotalBones * 3 * 4];
  float tint_color[4];
  float params[4];        // x=tint_policy, y=emissive_intensity, z=alpha_cutoff, w=has_normal
  float params2[4];       // x=encode_srgb, y=alpha_mode, z=has_mask, w=has_emissive
  float jitter[4];        // x=jx_ndc, y=jy_ndc, z=shading_mode, w=alpha_scale
  float cam_pos[4];       // xyz=world camera eye, w=has_cam_pos
  float toon_params[4];   // x=shadow_threshold, y=shadow_softness, z=rim_strength, w=rim_power
  float toon_shadow[4];   // rgb=shadow tint (linear)
  float toon_rim[4];      // rgb=rim tint (linear)
  float toon_spec[4];     // x=spec_strength, y=spec_smoothness, z=is_outline, w=outline_width
  float outline_color[4]; // rgb=outline color (linear), a=emissive_tint_with_agent
};

const char* kCustomAgentVsHlsl = R"HLSL(
cbuffer DrawCB : register(b0) {
    float4 g_World[4];
    float4 g_ViewProj[4];
    float4 g_BoneRows[1536]; // 512 * 3
    float4 g_TintColor;
    float4 g_Params;
    float4 g_Params2;
    float4 g_Jitter;
    float4 g_CamPos;
    float4 g_ToonParams;
    float4 g_ToonShadow;
    float4 g_ToonRim;
    float4 g_ToonSpec;
    float4 g_OutlineColor;
};

struct VSIn {
    float3 pos     : POSITION;
    float3 norm    : NORMAL;
    float4 tang    : TANGENT;
    float2 uv0     : TEXCOORD0;
    uint4  indices : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

struct VSOut {
    float4 pos       : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float4 worldTang : TEXCOORD2;
    float2 uv0       : TEXCOORD3;
};

VSOut main(VSIn v) {
    float4 p4 = float4(v.pos, 1.0);
    float3 sp = float3(0.0, 0.0, 0.0);
    float3 sn = float3(0.0, 0.0, 0.0);
    float3 st = float3(0.0, 0.0, 0.0);

    float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4) {
        float4 nw = v.weights / wsum;
        [unroll]
        for (int i = 0; i < 4; ++i) {
            float w = nw[i];
            if (w > 0.0) {
                uint bi = min(v.indices[i], 511u) * 3u;
                float4 r0 = g_BoneRows[bi + 0u];
                float4 r1 = g_BoneRows[bi + 1u];
                float4 r2 = g_BoneRows[bi + 2u];
                sp += w * float3(dot(r0, p4), dot(r1, p4), dot(r2, p4));
                sn += w * float3(dot(r0.xyz, v.norm), dot(r1.xyz, v.norm), dot(r2.xyz, v.norm));
                st += w * float3(dot(r0.xyz, v.tang.xyz), dot(r1.xyz, v.tang.xyz), dot(r2.xyz, v.tang.xyz));
            }
        }
    } else {
        sp = v.pos;
        sn = v.norm;
        st = v.tang.xyz;
    }

    float3 wn = sn.x * g_World[0].xyz + sn.y * g_World[1].xyz + sn.z * g_World[2].xyz;
    float3 wnDir = wn / max(length(wn), 1e-5);
    float3 wt = st.x * g_World[0].xyz + st.y * g_World[1].xyz + st.z * g_World[2].xyz;
    float3 wtDir = wt / max(length(wt), 1e-5);

    float4 worldPos = sp.x * g_World[0] + sp.y * g_World[1] + sp.z * g_World[2] + g_World[3];
    if (g_ToonSpec.z > 0.5) {
        worldPos.xyz += wnDir * g_ToonSpec.w;
    }
    float4 clipPos = float4(
        dot(g_ViewProj[0], worldPos),
        dot(g_ViewProj[1], worldPos),
        dot(g_ViewProj[2], worldPos),
        dot(g_ViewProj[3], worldPos));
    clipPos.x += g_Jitter.x * clipPos.w;
    clipPos.y += g_Jitter.y * clipPos.w;

    VSOut o;
    o.pos = clipPos;
    o.worldPos = worldPos.xyz;
    o.worldNorm = wnDir;
    o.worldTang = float4(wtDir, v.tang.w);
    o.uv0 = v.uv0;
    return o;
}
)HLSL";

const char* kCustomAgentPsHlsl = R"HLSL(
cbuffer DrawCB : register(b0) {
    float4 g_World[4];
    float4 g_ViewProj[4];
    float4 g_BoneRows[1536];
    float4 g_TintColor;
    float4 g_Params;
    float4 g_Params2;
    float4 g_Jitter;
    float4 g_CamPos;
    float4 g_ToonParams;
    float4 g_ToonShadow;
    float4 g_ToonRim;
    float4 g_ToonSpec;
    float4 g_OutlineColor;
};

Texture2D<float4> g_Albedo   : register(t0);
Texture2D<float4> g_Normal   : register(t1);
Texture2D<float4> g_Mask     : register(t2);
Texture2D<float4> g_Emissive : register(t3);
SamplerState g_Samp : register(s0);

struct PSIn {
    float4 pos       : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float4 worldTang : TEXCOORD2;
    float2 uv0       : TEXCOORD3;
};

float4 main(PSIn p, bool isFrontFace : SV_IsFrontFace) : SV_Target {
    float4 albSample = g_Albedo.Sample(g_Samp, p.uv0);
    float alphaMode = g_Params2.y;
    if (alphaMode > 0.5 && alphaMode < 1.5) {
        clip(albSample.a - g_Params.z);
    }
    if (g_ToonSpec.z > 0.5) {
        float3 oc = g_OutlineColor.rgb;
        if (g_Params2.x > 0.5) oc = pow(max(oc, 0.0), 1.0 / 2.2);
        return float4(saturate(oc), 0.0);
    }
    // Crackdown 2's scene RT0.a is a bloom/effect mask (1.0 triggers 1.5x emissive bloom
    // boost and desaturation washout in post-process), not opacity; keep opaque output at 0.0.
    float blendA = (alphaMode > 1.5) ? saturate(albSample.a * g_Jitter.w * g_TintColor.a) : 0.0;
    if (alphaMode > 1.5) clip(blendA - 0.004);

    float3 N = normalize(p.worldNorm);
    if (!isFrontFace) N = -N;
    if (g_Params.w > 0.5) {
        float3 T = normalize(p.worldTang.xyz - N * dot(N, p.worldTang.xyz) + float3(1e-5, 0.0, 0.0));
        float3 B = normalize(cross(N, T)) * (p.worldTang.w < 0.0 ? -1.0 : 1.0);
        float2 nxy = g_Normal.Sample(g_Samp, p.uv0).xy * 2.0 - 1.0;
        float nz = sqrt(saturate(1.0 - dot(nxy, nxy)));
        N = normalize(T * nxy.x + B * (-nxy.y) + N * nz);
    }

    float3 albedo = albSample.rgb;
    float3 mask = g_Mask.Sample(g_Samp, p.uv0).rgb;
    float tintPolicy = g_Params.x;
    if (tintPolicy > 0.5 && tintPolicy < 1.5) {
        albedo = lerp(albedo, albedo * g_TintColor.rgb, saturate(mask.r));
    } else if (tintPolicy >= 1.5) {
        albedo *= g_TintColor.rgb;
    }

    float3 emis = float3(0.0, 0.0, 0.0);
    if (g_Params2.w > 0.5) {
        float3 emTex = g_Emissive.Sample(g_Samp, p.uv0).rgb;
        if (g_OutlineColor.w > 0.5) {
            float emMag = max(emTex.r, max(emTex.g, emTex.b));
            emTex = emMag * g_TintColor.rgb;
        }
        emis = emTex * g_Params.y;
    }

    float3 Lkey = normalize(float3(0.45, 0.78, 0.43));
    float3 Lfill = normalize(float3(-0.62, 0.28, -0.73));
    // Attenuate fixed lighting to match Crackdown 2's scene bloom threshold & grading curve.
    const float kSceneExposure = 0.45;
    float3 color = float3(0.0, 0.0, 0.0);
    if (g_Jitter.z > 0.5) {
        float3 toCam = g_CamPos.xyz - p.worldPos;
        float3 V = (g_CamPos.w > 0.5 && dot(toCam, toCam) > 1e-6) ? normalize(toCam) : normalize(float3(0.0, 0.15, 1.0));
        float halfL = dot(N, Lkey) * 0.5 + 0.5;
        float soft = max(g_ToonParams.y, 0.005);
        float shade = smoothstep(g_ToonParams.x - soft, g_ToonParams.x + soft, halfL);
        float fillBand = smoothstep(0.42, 0.58, dot(N, Lfill) * 0.5 + 0.5) * 0.12;
        float3 litTint = lerp(g_ToonShadow.rgb, float3(1.0, 1.0, 1.0), saturate(shade + fillBand));

        float3 H = normalize(Lkey + V);
        float ndh = saturate(dot(N, H));
        float specPow = exp2(2.0 + g_ToonSpec.y * 8.0);
        float specBand = smoothstep(0.35, 0.45, pow(ndh, specPow)) * g_ToonSpec.x * (0.25 + 0.75 * shade);

        float fresnel = pow(1.0 - saturate(dot(N, V)), max(g_ToonParams.w, 1.0));
        float rimMask = smoothstep(0.35, 0.65, fresnel) * (0.35 + 0.65 * saturate(halfL));
        float3 rim = g_ToonRim.rgb * rimMask * g_ToonParams.z;

        color = (albedo * litTint + specBand + rim) * kSceneExposure + emis;
    } else {
        float ndlKey = saturate(dot(N, Lkey));
        float ndlFill = saturate(dot(N, Lfill));
        float hemi = N.y * 0.5 + 0.5;
        float3 ambient = lerp(float3(0.14, 0.16, 0.20), float3(0.46, 0.52, 0.62), hemi);
        float3 lighting = ambient + ndlKey * float3(1.05, 1.00, 0.92) + ndlFill * float3(0.28, 0.34, 0.44);
        float3 spec = pow(saturate(ndlKey), 24.0) * float3(0.28, 0.30, 0.34);
        color = (albedo * lighting + spec) * kSceneExposure + emis;
    }
    if (g_Params2.x > 0.5) {
        color = pow(max(color, 0.0), 1.0 / 2.2);
    }
    return float4(saturate(color), blendA);
}
)HLSL";

const char* kCustomAgentShadowVsHlsl = R"HLSL(
cbuffer DrawCB : register(b0) {
    float4 g_World[4];
    float4 g_ViewProj[4];
    float4 g_BoneRows[1536];
    float4 g_TintColor;
    float4 g_Params;
    float4 g_Params2;
    float4 g_Jitter;
    float4 g_CamPos;
    float4 g_ToonParams;
    float4 g_ToonShadow;
    float4 g_ToonRim;
    float4 g_ToonSpec;
    float4 g_OutlineColor;
};

struct VSIn {
    float3 pos     : POSITION;
    float3 norm    : NORMAL;
    float4 tang    : TANGENT;
    float2 uv0     : TEXCOORD0;
    uint4  indices : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

float4 main(VSIn v) : SV_Position {
    float4 p4 = float4(v.pos, 1.0);
    float3 sp = float3(0.0, 0.0, 0.0);
    float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4) {
        float4 nw = v.weights / wsum;
        [unroll]
        for (int i = 0; i < 4; ++i) {
            float w = nw[i];
            if (w > 0.0) {
                uint bi = min(v.indices[i], 511u) * 3u;
                sp += w * float3(
                    dot(g_BoneRows[bi + 0u], p4),
                    dot(g_BoneRows[bi + 1u], p4),
                    dot(g_BoneRows[bi + 2u], p4));
            }
        }
    } else {
        sp = v.pos;
    }
    float4 worldPos = sp.x * g_World[0] + sp.y * g_World[1] + sp.z * g_World[2] + g_World[3];
    return float4(
        dot(g_ViewProj[0], worldPos),
        dot(g_ViewProj[1], worldPos),
        dot(g_ViewProj[2], worldPos),
        dot(g_ViewProj[3], worldPos));
}
)HLSL";

bool IsBlockCompressedFormat(DXGI_FORMAT fmt) {
  switch (fmt) {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC4_UNORM:
    case DXGI_FORMAT_BC5_UNORM:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
      return true;
    default:
      return false;
  }
}

bool ShouldEncodeSrgb(DXGI_FORMAT fmt) {
  switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
      return true;
    default:
      return false;
  }
}

float SrgbToLinear(float c) {
  return std::pow(std::max(c, 0.0f), 2.2f);
}

void RecordBarrier(ID3D12GraphicsCommandList* cmd, ID3D12Resource* res,
                   D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
  if (!cmd || !res || before == after) return;
  D3D12_RESOURCE_BARRIER b{};
  b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  b.Transition.pResource = res;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = before;
  b.Transition.StateAfter = after;
  cmd->ResourceBarrier(1, &b);
}

bool CreateDefaultBuffer(ID3D12Device* dev, uint64_t bytes, ComPtr<ID3D12Resource>& out) {
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  rd.Width = bytes;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_UNKNOWN;
  rd.SampleDesc.Count = 1;
  rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  return SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                  D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                  IID_PPV_ARGS(&out)));
}

void NormalizeVec3(float v[3]) {
  const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (len > 1e-6f) {
    const float inv = 1.0f / len;
    v[0] *= inv;
    v[1] *= inv;
    v[2] *= inv;
  }
}

void ApplyScalePolicy(float world[16], bool inherit_game_scale, float scale_override) {
  if (!inherit_game_scale) {
    for (int r = 0; r < 3; ++r) {
      float* row = world + r * 4;
      const float len = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
      if (len > 1e-5f) {
        const float s = scale_override / len;
        row[0] *= s;
        row[1] *= s;
        row[2] *= s;
      }
    }
  }
  world[3] = 0.0f;
  world[7] = 0.0f;
  world[11] = 0.0f;
  world[15] = 1.0f;
}

}  // namespace

CustomAgentRenderer& CustomAgentRenderer::Instance() {
  static CustomAgentRenderer inst;
  return inst;
}

bool CustomAgentRenderer::HasEnvOverride() const {
  return !EnvOverrideBundlePath().empty();
}

std::string CustomAgentRenderer::GetEnvOverridePath() const {
  return EnvOverrideBundlePath();
}

bool CustomAgentRenderer::IsLocalEnabled() const {
  return !EnvOverrideBundlePath().empty() || local_enabled_.load(std::memory_order_acquire);
}

void CustomAgentRenderer::SetActiveBundlePath(const std::string& path) {
  std::lock_guard<std::mutex> lock(mu_);
  if (local_desired_path_ == path) return;
  local_desired_path_ = path;
  local_enabled_.store(!local_desired_path_.empty(), std::memory_order_release);
}

uint32_t CustomAgentRenderer::GetOrLoadBundleId(const std::string& path, bool p2p_mode) {
  if (path.empty()) return 0u;
  std::lock_guard<std::mutex> lock(mu_);
  if (auto it = path_to_id_.find(path); it != path_to_id_.end()) return it->second;
  if (failed_paths_.contains(path)) return 0u;

  Cd2AgentBundle loaded{};
  std::string err;
  bool ok = false;
  if (IsSealedCachePath(path)) {
    std::vector<uint8_t> plain;
    ScopedWipeBytes wipe{plain};
    const uint32_t max_bytes = p2p_mode ? kMaxP2pArchiveBytes : kMaxLocalArchiveBytes;
    if (UnsealCacheFile(path, max_bytes, "", plain, err)) {
      ok = LoadCd2AgentBundleFromMemory(plain.data(), plain.size(), path, loaded, err, p2p_mode);
    }
  } else {
    ok = LoadCd2AgentBundle(path, loaded, err, p2p_mode);
  }
  if (!ok) {
    REXLOG_ERROR("CustomAgent: failed to load '{}' (p2p={}): {}", path, p2p_mode ? 1 : 0, err);
    failed_paths_[path] = 1u;
    return 0u;
  }

  // Deduplicate identical bundles already loaded under another path via SHA-256.
  for (const auto& [bid, lb] : bundles_) {
    if (lb && lb->data.sha256_hex == loaded.sha256_hex) {
      path_to_id_[path] = bid;
      return bid;
    }
  }

  const uint32_t id = next_bundle_id_++;
  auto lb = std::make_unique<LoadedBundle>();
  lb->id = id;
  lb->path = path;
  lb->p2p_mode = p2p_mode;
  lb->data = std::move(loaded);
  REXLOG_INFO(
      "CustomAgent: loaded id={} '{}' (name='{}', sha256={}, meshes={}, textures={}, p2p={})",
      id, path, lb->data.display_name, lb->data.sha256_hex.substr(0, 12),
      lb->data.meshes.size(), lb->data.textures.size(), p2p_mode ? 1 : 0);
  bundles_.emplace(id, std::move(lb));
  path_to_id_[path] = id;
  return id;
}

uint32_t CustomAgentRenderer::GetLocalBundleId() {
  std::string target;
  {
    std::lock_guard<std::mutex> lock(mu_);
    target = !EnvOverrideBundlePath().empty() ? EnvOverrideBundlePath() : local_desired_path_;
  }
  if (target.empty()) return 0u;
  return GetOrLoadBundleId(target, /*p2p_mode=*/false);
}

void CustomAgentRenderer::Shutdown() {
  auto& backend = D3D12Backend::Instance();
  auto free_tex = [&](GpuTexture& t) {
    if (t.srv.valid()) {
      backend.FreeSrv(t.srv.index);
      t.srv = {};
    }
    t.resource.Reset();
  };
  std::lock_guard<std::mutex> lock(mu_);
  psos_.clear();
  root_sig_.Reset();
  free_tex(default_white_);
  free_tex(default_black_);
  free_tex(default_normal_);
  for (auto& [bid, lb] : bundles_) {
    if (!lb) continue;
    for (auto& [k, t] : lb->gpu_textures) free_tex(t);
    lb->gpu_textures.clear();
    lb->gpu_meshes.clear();
  }
  bundles_.clear();
  instances_.clear();
  path_to_id_.clear();
  failed_paths_.clear();
  vs_dxil_.clear();
  ps_dxil_.clear();
  vs_shadow_dxil_.clear();
  gpu_init_ = false;
}

void CustomAgentRenderer::BeginGuestDraw(uint32_t owner_obj, uint32_t bundle_id, uint32_t pass,
                                         uint32_t armor_lv, uint32_t tint_argb,
                                         const float world[16], const float bone_pal[54 * 12],
                                         uint32_t bone_count) {
  t_guest_draw.active = true;
  t_guest_draw.consumed = false;
  t_guest_draw.owner_obj = owner_obj;
  t_guest_draw.bundle_id = bundle_id;
  t_guest_draw.pass = pass;
  t_guest_draw.armor_lv = armor_lv;
  t_guest_draw.tint_argb = tint_argb;
  t_guest_draw.bone_count = std::min<uint32_t>(bone_count, kCanonicalBoneCount);
  std::memcpy(t_guest_draw.world, world, 16 * sizeof(float));
  t_guest_draw.world[15] = 1.0f;
  if (bone_pal && t_guest_draw.bone_count > 0) {
    std::memcpy(t_guest_draw.bone_pal, bone_pal,
                static_cast<size_t>(t_guest_draw.bone_count) * 12u * sizeof(float));
  }
  for (uint32_t b = t_guest_draw.bone_count; b < kCanonicalBoneCount; ++b) {
    float* dst = t_guest_draw.bone_pal + b * 12u;
    std::memset(dst, 0, 12u * sizeof(float));
    dst[0] = 1.0f;
    dst[5] = 1.0f;
    dst[10] = 1.0f;
  }
}

void CustomAgentRenderer::EndGuestDraw() {
  t_guest_draw.active = false;
  t_guest_draw.consumed = false;
}

bool CustomAgentRenderer::IsGuestDrawActive() const {
  return t_guest_draw.active;
}

bool CustomAgentRenderer::ConsumeGuestDrawOnce(uint32_t& out_owner_obj, uint32_t& out_bundle_id,
                                               uint32_t& out_pass, uint32_t& out_armor_lv,
                                               uint32_t& out_tint_argb, float out_world[16],
                                               float out_bone_pal[54 * 12],
                                               uint32_t& out_bone_count) {
  if (!t_guest_draw.active || t_guest_draw.consumed) return false;
  t_guest_draw.consumed = true;
  out_owner_obj = t_guest_draw.owner_obj;
  out_bundle_id = t_guest_draw.bundle_id;
  out_pass = t_guest_draw.pass;
  out_armor_lv = t_guest_draw.armor_lv;
  out_tint_argb = t_guest_draw.tint_argb;
  out_bone_count = t_guest_draw.bone_count;
  std::memcpy(out_world, t_guest_draw.world, 16 * sizeof(float));
  std::memcpy(out_bone_pal, t_guest_draw.bone_pal, kCanonicalBoneCount * 12u * sizeof(float));
  return true;
}

bool CustomAgentRenderer::CreateDefaultTexture(ID3D12GraphicsCommandList* cmd,
                                               const uint8_t rgba[4], DXGI_FORMAT fmt,
                                               GpuTexture& out) {
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = 1;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.Format = fmt;
  rd.SampleDesc.Count = 1;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                          D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                          IID_PPV_ARGS(&out.resource)))) {
    return false;
  }
  auto up = backend.AllocateUpload(256u, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
  if (!up.cpu_ptr) return false;
  std::memcpy(up.cpu_ptr, rgba, 4);
  D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
  dst.pResource = out.resource.Get();
  dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  src.pResource = up.buffer;
  src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src.PlacedFootprint.Offset = up.offset;
  src.PlacedFootprint.Footprint.Format = fmt;
  src.PlacedFootprint.Footprint.Width = 1;
  src.PlacedFootprint.Footprint.Height = 1;
  src.PlacedFootprint.Footprint.Depth = 1;
  src.PlacedFootprint.Footprint.RowPitch = 256u;
  cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  RecordBarrier(cmd, out.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

  out.srv = backend.AllocateSrv();
  if (!out.srv.valid()) return false;
  D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = fmt;
  srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvd.Texture2D.MipLevels = 1;
  dev->CreateShaderResourceView(out.resource.Get(), &srvd, out.srv.cpu);
  return true;
}

bool CustomAgentRenderer::UploadDdsTexture(ID3D12GraphicsCommandList* cmd,
                                           const DdsTextureData& tex, GpuTexture& out) {
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = tex.width;
  rd.Height = tex.height;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = static_cast<UINT16>(tex.mip_count);
  rd.Format = tex.format;
  rd.SampleDesc.Count = 1;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                          D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                          IID_PPV_ARGS(&out.resource)))) {
    REXLOG_ERROR("CustomAgent: failed creating texture '{}'", tex.path);
    return false;
  }

  const bool is_bc = IsBlockCompressedFormat(tex.format);
  for (uint32_t mip = 0; mip < tex.mip_count && mip < tex.mips.size(); ++mip) {
    const auto& ml = tex.mips[mip];
    const uint32_t num_rows = is_bc ? std::max(1u, (ml.height + 3u) / 4u) : ml.height;
    const uint32_t aligned_rp = (ml.row_pitch + 255u) & ~255u;
    const uint32_t total_bytes = aligned_rp * num_rows;
    auto up = backend.AllocateUpload(total_bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    if (!up.cpu_ptr) {
      REXLOG_ERROR("CustomAgent: upload ring full while uploading '{}'", tex.path);
      return false;
    }
    const uint8_t* src_base = tex.pixels.data() + ml.data_offset;
    auto* dst_base = static_cast<uint8_t*>(up.cpu_ptr);
    for (uint32_t r = 0; r < num_rows; ++r) {
      std::memcpy(dst_base + static_cast<size_t>(r) * aligned_rp,
                  src_base + static_cast<size_t>(r) * ml.row_pitch, ml.row_pitch);
    }
    const uint32_t fp_w = is_bc ? std::max(4u, (ml.width + 3u) & ~3u) : ml.width;
    const uint32_t fp_h = is_bc ? std::max(4u, (ml.height + 3u) & ~3u) : ml.height;
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = out.resource.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = mip;
    src.pResource = up.buffer;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = up.offset;
    src.PlacedFootprint.Footprint.Format = tex.format;
    src.PlacedFootprint.Footprint.Width = fp_w;
    src.PlacedFootprint.Footprint.Height = fp_h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = aligned_rp;
    cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  }
  RecordBarrier(cmd, out.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

  out.srv = backend.AllocateSrv();
  if (!out.srv.valid()) return false;
  D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = tex.format;
  srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvd.Texture2D.MipLevels = tex.mip_count;
  dev->CreateShaderResourceView(out.resource.Get(), &srvd, out.srv.cpu);
  return true;
}

bool CustomAgentRenderer::EnsurePipelineResources(ID3D12GraphicsCommandList* cmd) {
  if (gpu_init_) return true;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !cmd) return false;
  ID3D12Device* dev = backend.device();

  D3D12_DESCRIPTOR_RANGE1 ranges[4]{};
  for (uint32_t i = 0; i < 4u; ++i) {
    ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[i].NumDescriptors = 1;
    ranges[i].BaseShaderRegister = i;
  }

  D3D12_ROOT_PARAMETER1 params[5]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
  params[0].Descriptor.ShaderRegister = 0;
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  for (uint32_t i = 0; i < 4u; ++i) {
    params[1u + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1u + i].DescriptorTable.NumDescriptorRanges = 1;
    params[1u + i].DescriptorTable.pDescriptorRanges = &ranges[i];
    params[1u + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  }

  D3D12_STATIC_SAMPLER_DESC samp{};
  samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.MaxAnisotropy = 4;
  samp.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
  samp.MaxLOD = D3D12_FLOAT32_MAX;
  samp.ShaderRegister = 0;
  samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC rsd{};
  rsd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  rsd.Desc_1_1.NumParameters = 5;
  rsd.Desc_1_1.pParameters = params;
  rsd.Desc_1_1.NumStaticSamplers = 1;
  rsd.Desc_1_1.pStaticSamplers = &samp;
  rsd.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

  ComPtr<ID3DBlob> sig, err;
  if (FAILED(D3D12SerializeVersionedRootSignature(&rsd, &sig, &err))) return false;
  if (FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                                      IID_PPV_ARGS(&root_sig_)))) {
    return false;
  }

  vs_dxil_ = ShaderCache::Instance().CompileHlsl(kCustomAgentVsHlsl, false);
  ps_dxil_ = ShaderCache::Instance().CompileHlsl(kCustomAgentPsHlsl, true);
  vs_shadow_dxil_ = ShaderCache::Instance().CompileHlsl(kCustomAgentShadowVsHlsl, false);
  if (vs_dxil_.empty() || ps_dxil_.empty() || vs_shadow_dxil_.empty()) return false;

  const uint8_t white[4] = {255, 255, 255, 255};
  const uint8_t black[4] = {0, 0, 0, 255};
  const uint8_t flat_norm[4] = {128, 128, 255, 255};
  if (!CreateDefaultTexture(cmd, white, DXGI_FORMAT_R8G8B8A8_UNORM, default_white_) ||
      !CreateDefaultTexture(cmd, black, DXGI_FORMAT_R8G8B8A8_UNORM, default_black_) ||
      !CreateDefaultTexture(cmd, flat_norm, DXGI_FORMAT_R8G8B8A8_UNORM, default_normal_)) {
    return false;
  }

  gpu_init_ = true;
  return true;
}

ID3D12PipelineState* CustomAgentRenderer::GetOrCreatePso(const PsoKey& key) {
  auto it = psos_.find(key);
  if (it != psos_.end()) return it->second.Get();

  D3D12_INPUT_ELEMENT_DESC layout[6]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Cd2Vertex, pos),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Cd2Vertex, norm),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Cd2Vertex, tang),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Cd2Vertex, uv0),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, offsetof(Cd2Vertex, bone_indices),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(Cd2Vertex, bone_weights),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };

  D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
  pso.pRootSignature = root_sig_.Get();
  pso.InputLayout = {layout, 6};
  pso.SampleMask = UINT_MAX;
  pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pso.RasterizerState.CullMode =
      key.outline ? D3D12_CULL_MODE_FRONT
                  : (key.double_sided ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK);
  pso.RasterizerState.FrontCounterClockwise = TRUE;
  pso.RasterizerState.DepthClipEnable = key.shadow ? FALSE : TRUE;
  if (key.shadow) {
    pso.RasterizerState.DepthBias = 64;
    pso.RasterizerState.SlopeScaledDepthBias = 2.0f;
  }

  pso.DepthStencilState.DepthEnable = key.z_enable ? TRUE : FALSE;
  pso.DepthStencilState.DepthWriteMask =
      key.z_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
  pso.DepthStencilState.DepthFunc = static_cast<D3D12_COMPARISON_FUNC>(key.z_func);
  pso.DSVFormat = key.dsv_fmt;

  if (key.shadow || key.num_rts == 0u) {
    pso.VS = {vs_shadow_dxil_.data(), vs_shadow_dxil_.size()};
    pso.PS = {nullptr, 0};
    pso.NumRenderTargets = 0;
  } else {
    pso.VS = {vs_dxil_.data(), vs_dxil_.size()};
    pso.PS = {ps_dxil_.data(), ps_dxil_.size()};
    pso.NumRenderTargets = std::min<uint32_t>(key.num_rts, 4u);
    for (uint32_t i = 0; i < pso.NumRenderTargets; ++i) {
      pso.RTVFormats[i] = key.rtv_fmts[i];
      auto& rt = pso.BlendState.RenderTarget[i];
      rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
      if (key.alpha_mode == static_cast<uint8_t>(AlphaMode::kBlend)) {
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
        rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
      }
    }
  }
  pso.SampleDesc.Count = 1;
  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

  ComPtr<ID3D12PipelineState> out;
  const HRESULT hr = D3D12Backend::Instance().device()->CreateGraphicsPipelineState(
      &pso, IID_PPV_ARGS(&out));
  if (FAILED(hr)) {
    REXLOG_ERROR("CustomAgent: CreateGraphicsPipelineState failed hr=0x{:08X}",
                 static_cast<uint32_t>(hr));
    return nullptr;
  }
  ID3D12PipelineState* raw = out.Get();
  psos_.emplace(key, std::move(out));
  return raw;
}

bool CustomAgentRenderer::EnsureBundleGpuUploaded(ID3D12GraphicsCommandList* cmd,
                                                    LoadedBundle& lb) {
  if (lb.gpu_ready) return true;
  if (lb.gpu_failed) return false;
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();

  for (const auto& [tpath, tdata] : lb.data.textures) {
    GpuTexture gt{};
    if (!UploadDdsTexture(cmd, tdata, gt)) {
      lb.gpu_failed = true;
      return false;
    }
    lb.gpu_textures.emplace(tpath, std::move(gt));
  }

  lb.gpu_meshes.resize(lb.data.meshes.size());
  for (size_t i = 0; i < lb.data.meshes.size(); ++i) {
    const auto& mesh = lb.data.meshes[i];
    auto& gm = lb.gpu_meshes[i];
    gm.vertex_count = static_cast<uint32_t>(mesh.vertices.size());
    gm.index_count = static_cast<uint32_t>(mesh.indices.size());

    const uint32_t vb_bytes = gm.vertex_count * static_cast<uint32_t>(sizeof(Cd2Vertex));
    const uint32_t ib_bytes = gm.index_count * static_cast<uint32_t>(sizeof(uint32_t));
    if (!CreateDefaultBuffer(dev, vb_bytes, gm.vb) ||
        !CreateDefaultBuffer(dev, ib_bytes, gm.ib)) {
      lb.gpu_failed = true;
      return false;
    }
    auto vb_up = backend.AllocateUpload(vb_bytes, 16u);
    auto ib_up = backend.AllocateUpload(ib_bytes, 16u);
    if (!vb_up.cpu_ptr || !ib_up.cpu_ptr) {
      lb.gpu_failed = true;
      return false;
    }
    std::memcpy(vb_up.cpu_ptr, mesh.vertices.data(), vb_bytes);
    std::memcpy(ib_up.cpu_ptr, mesh.indices.data(), ib_bytes);
    cmd->CopyBufferRegion(gm.vb.Get(), 0, vb_up.buffer, vb_up.offset, vb_bytes);
    cmd->CopyBufferRegion(gm.ib.Get(), 0, ib_up.buffer, ib_up.offset, ib_bytes);
    RecordBarrier(cmd, gm.vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                  D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    RecordBarrier(cmd, gm.ib.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                  D3D12_RESOURCE_STATE_INDEX_BUFFER);

    gm.vbv = {gm.vb->GetGPUVirtualAddress(), vb_bytes, static_cast<UINT>(sizeof(Cd2Vertex))};
    gm.ibv = {gm.ib->GetGPUVirtualAddress(), ib_bytes, DXGI_FORMAT_R32_UINT};
    gm.ready = true;
  }

  lb.gpu_ready = true;
  REXLOG_INFO("CustomAgent: uploaded bundle id={} ({} meshes, {} textures)",
              lb.id, lb.gpu_meshes.size(), lb.gpu_textures.size());
  return true;
}

bool CustomAgentRenderer::EnsureMorphVbInitialized(ID3D12GraphicsCommandList* cmd,
                                                     const Cd2MeshData& mesh,
                                                     AgentMorphMesh& mm) {
  if (mm.vb_ready) return true;
  auto& backend = D3D12Backend::Instance();
  const uint32_t vb_bytes =
      static_cast<uint32_t>(mesh.vertices.size()) * static_cast<uint32_t>(sizeof(Cd2Vertex));
  if (!CreateDefaultBuffer(backend.device(), vb_bytes, mm.vb)) return false;
  auto vb_up = backend.AllocateUpload(vb_bytes, 16u);
  if (!vb_up.cpu_ptr) return false;
  std::memcpy(vb_up.cpu_ptr, mesh.vertices.data(), vb_bytes);
  cmd->CopyBufferRegion(mm.vb.Get(), 0, vb_up.buffer, vb_up.offset, vb_bytes);
  RecordBarrier(cmd, mm.vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
  mm.vbv = {mm.vb->GetGPUVirtualAddress(), vb_bytes, static_cast<UINT>(sizeof(Cd2Vertex))};
  const size_t tc = mesh.morphs.targets.size();
  mm.current_weights.assign(tc, 0.0f);
  mm.target_weights.assign(tc, 0.0f);
  mm.morphed_cpu = mesh.vertices;
  mm.weights_dirty = true;
  mm.vb_ready = true;
  return true;
}

void CustomAgentRenderer::UpdateMorphsForInstance(ID3D12GraphicsCommandList* cmd,
                                                  const Cd2AgentBundle& bundle,
                                                  const Cd2MeshData& mesh, AgentMorphMesh& mm,
                                                  const std::vector<MorphWeightDef>& desired,
                                                  float dt) {
  if (!mesh.has_morphs || mesh.morphs.targets.empty()) return;
  if (!EnsureMorphVbInitialized(cmd, mesh, mm)) return;

  const size_t tc = mesh.morphs.targets.size();
  std::vector<float> new_targets(tc, 0.0f);
  for (const auto& wd : desired) {
    for (size_t i = 0; i < tc; ++i) {
      if (mesh.morphs.targets[i].target_id == wd.target_id) {
        new_targets[i] = std::clamp(wd.weight, 0.0f, 1.0f);
        break;
      }
    }
  }
  for (size_t i = 0; i < tc; ++i) {
    if (std::fabs(new_targets[i] - mm.target_weights[i]) > 1e-4f) {
      mm.target_weights[i] = new_targets[i];
      mm.weights_dirty = true;
    }
  }

  bool any_animating = false;
  if (mm.weights_dirty) {
    const float dur = bundle.morph_transition_sec;
    const float step = (dur > 1e-3f && dt > 0.0f) ? (dt / dur) : (dur <= 1e-3f ? 1.0f : 0.0f);
    for (size_t i = 0; i < tc; ++i) {
      const float diff = mm.target_weights[i] - mm.current_weights[i];
      if (std::fabs(diff) <= 1e-4f || step >= 1.0f) {
        mm.current_weights[i] = mm.target_weights[i];
      } else if (step > 0.0f) {
        if (std::fabs(diff) <= step) {
          mm.current_weights[i] = mm.target_weights[i];
        } else {
          mm.current_weights[i] += (diff > 0.0f ? step : -step);
          any_animating = true;
        }
      } else {
        any_animating = true;
      }
    }

    mm.morphed_cpu = mesh.vertices;
    for (size_t i = 0; i < tc; ++i) {
      const float w = mm.current_weights[i];
      if (std::fabs(w) <= 1e-5f) continue;
      const auto& t = mesh.morphs.targets[i];
      for (uint32_t d = 0; d < t.delta_count; ++d) {
        const auto& dl = mesh.morphs.deltas[t.delta_start + d];
        auto& v = mm.morphed_cpu[dl.vertex_index];
        v.pos[0] += w * dl.dpos[0];
        v.pos[1] += w * dl.dpos[1];
        v.pos[2] += w * dl.dpos[2];
        v.norm[0] += w * dl.dnorm[0];
        v.norm[1] += w * dl.dnorm[1];
        v.norm[2] += w * dl.dnorm[2];
        if (mesh.morphs.has_dtang) {
          v.tang[0] += w * dl.dtang[0];
          v.tang[1] += w * dl.dtang[1];
          v.tang[2] += w * dl.dtang[2];
        }
      }
    }
    for (auto& v : mm.morphed_cpu) {
      NormalizeVec3(v.norm);
      if (mesh.morphs.has_dtang) NormalizeVec3(v.tang);
    }

    const uint32_t vb_bytes =
        static_cast<uint32_t>(mesh.vertices.size()) * static_cast<uint32_t>(sizeof(Cd2Vertex));
    auto vb_up = D3D12Backend::Instance().AllocateUpload(vb_bytes, 16u);
    if (vb_up.cpu_ptr) {
      std::memcpy(vb_up.cpu_ptr, mm.morphed_cpu.data(), vb_bytes);
      RecordBarrier(cmd, mm.vb.Get(), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                    D3D12_RESOURCE_STATE_COPY_DEST);
      cmd->CopyBufferRegion(mm.vb.Get(), 0, vb_up.buffer, vb_up.offset, vb_bytes);
      RecordBarrier(cmd, mm.vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                    D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    }
    mm.weights_dirty = any_animating;
  }
}

bool CustomAgentRenderer::DrawOnCommandList(ID3D12GraphicsCommandList* cmd,
                                            const CustomAgentDrawParams& params) {
  if (!cmd || params.bundle_id == 0u) return false;
  std::lock_guard<std::mutex> lock(mu_);
  auto bit = bundles_.find(params.bundle_id);
  if (bit == bundles_.end() || !bit->second) return false;
  LoadedBundle& lb = *bit->second;
  if (!EnsurePipelineResources(cmd) || !EnsureBundleGpuUploaded(cmd, lb)) return false;

  const uint32_t tier_idx = std::min<uint32_t>(params.armor_lv, 4u);
  const auto& lvl = lb.data.levels[tier_idx];
  if (lvl.parts.empty()) return false;

  const uint64_t inst_key = (static_cast<uint64_t>(params.owner_obj) << 32) | params.bundle_id;
  auto& inst = instances_[inst_key];
  if (inst.morph_meshes.size() != lb.data.meshes.size()) {
    inst.morph_meshes.resize(lb.data.meshes.size());
  }

  const uint64_t now_ms = GetTickCount64();
  float dt = 0.0f;
  if (inst.last_draw_tick_ms != 0 && now_ms > inst.last_draw_tick_ms) {
    dt = std::clamp(static_cast<float>(now_ms - inst.last_draw_tick_ms) * 0.001f, 0.0f, 0.1f);
  }
  inst.last_draw_tick_ms = now_ms;

  if (tier_idx != inst.last_tier) {
    inst.last_tier = tier_idx;
    REXLOG_INFO("CustomAgent: obj={:08X} id={} switched to tier L{} (pass={}, rts={})",
                params.owner_obj, lb.id, tier_idx + 1u, params.pass, params.num_rts);
  }
  if (params.is_shadow_cast && lb.shadow_log_count < 3u) {
    ++lb.shadow_log_count;
    REXLOG_INFO("CustomAgent: id={} shadow draw pass={} dsv_fmt={} bones={}",
                lb.id, params.pass, static_cast<uint32_t>(params.dsv_format), params.bone_count);
  } else if (!params.is_shadow_cast && lb.draw_log_count < 4u) {
    ++lb.draw_log_count;
    REXLOG_INFO(
        "CustomAgent: id={} obj={:08X} draw#{} pass={} lv={} rts={} rt0={} dsv={} bones={}",
        lb.id, params.owner_obj, lb.draw_log_count, params.pass, tier_idx + 1u, params.num_rts,
        static_cast<uint32_t>(params.rtv_formats[0]), static_cast<uint32_t>(params.dsv_format),
        params.bone_count);
  }

  auto& backend = D3D12Backend::Instance();
  ID3D12DescriptorHeap* heaps[2] = {backend.srv_heap(), backend.sampler_heap()};
  cmd->SetDescriptorHeaps(2, heaps);
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  float world[16]{};
  std::memcpy(world, params.world, sizeof(world));
  ApplyScalePolicy(world, lb.data.inherit_game_scale, lb.data.scale_override);

  const float tr = SrgbToLinear(((params.tint_argb >> 16) & 0xFFu) / 255.0f);
  const float tg = SrgbToLinear(((params.tint_argb >> 8) & 0xFFu) / 255.0f);
  const float tb = SrgbToLinear((params.tint_argb & 0xFFu) / 255.0f);
  const float ta = ((params.tint_argb >> 24) & 0xFFu) / 255.0f;

  DrawCB base_cb{};
  std::memcpy(base_cb.world, world, sizeof(world));
  std::memcpy(base_cb.view_proj, params.view_proj, sizeof(base_cb.view_proj));
  const uint32_t copy_bones = std::min<uint32_t>(params.bone_count, kCanonicalBoneCount);
  float base_joint_pos[kCanonicalBoneCount * 3]{};
  if (params.bone_pal && copy_bones == kCanonicalBoneCount && lb.data.has_rest_bone_pos) {
    RetargetPaletteToAvatarRest(params.bone_pal, lb.data.rest_bone_pos, base_cb.bone_rows,
                                base_joint_pos);
  } else {
    if (params.bone_pal && copy_bones > 0) {
      std::memcpy(base_cb.bone_rows, params.bone_pal,
                  static_cast<size_t>(copy_bones) * 12u * sizeof(float));
    }
    for (uint32_t b = copy_bones; b < kCanonicalBoneCount; ++b) {
      float* dst = base_cb.bone_rows + b * 12u;
      dst[0] = 1.0f;
      dst[5] = 1.0f;
      dst[10] = 1.0f;
    }
    for (uint32_t b = 0u; b < kCanonicalBoneCount; ++b) {
      const float* m = base_cb.bone_rows + b * 12u;
      const float* p = kChamp1JointRef[b].pos;
      base_joint_pos[b * 3u + 0] = p[0] * m[0] + p[1] * m[1] + p[2] * m[2] + m[3];
      base_joint_pos[b * 3u + 1] = p[0] * m[4] + p[1] * m[5] + p[2] * m[6] + m[7];
      base_joint_pos[b * 3u + 2] = p[0] * m[8] + p[1] * m[9] + p[2] * m[10] + m[11];
    }
  }
  for (uint32_t b = kCanonicalBoneCount; b < kMaxTotalBones; ++b) {
    float* dst = base_cb.bone_rows + b * 12u;
    dst[0] = 1.0f;
    dst[5] = 1.0f;
    dst[10] = 1.0f;
  }
  if (!lb.data.extra_bones.empty() && !lb.data.bendy_profiles.empty()) {
    // Crackdown 2 submits the agent in multiple non-shadow passes against the same depth buffer
    // (clearing color in between). Step bendy bones at most once per presented frame so every pass
    // skins to identical matrices and passes depth testing.
    const uint64_t cur_frame = backend.worker_frame_number();
    const bool should_step =
        (!params.is_shadow_cast && inst.bendy_frame_id != cur_frame) || !inst.bendy_pal_valid;
    if (should_step) {
      const uint64_t now_us = static_cast<uint64_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::steady_clock::now().time_since_epoch())
              .count());
      float bdt = 0.0f;
      if (inst.last_bendy_us != 0 && now_us > inst.last_bendy_us) {
        bdt = std::clamp(static_cast<float>(now_us - inst.last_bendy_us) * 1e-6f, 0.0f, 0.05f);
      }
      inst.last_bendy_us = now_us;
      StepBendyBonesWorldSpace(lb.data.bendy_profiles, lb.data.extra_bones, world, base_joint_pos,
                               lb.data.rest_bone_pos, lb.data.has_rest_bone_pos,
                               inst.bendy_particles, inst.bendy_sim_time, bdt, base_cb.bone_rows);
      std::memcpy(inst.bendy_pal_cache, base_cb.bone_rows + kCanonicalBoneCount * 12u,
                  kMaxExtraBones * 12u * sizeof(float));
      inst.bendy_pal_valid = true;
      if (!params.is_shadow_cast) inst.bendy_frame_id = cur_frame;
    } else {
      std::memcpy(base_cb.bone_rows + kCanonicalBoneCount * 12u, inst.bendy_pal_cache,
                  kMaxExtraBones * 12u * sizeof(float));
    }
  }
  base_cb.tint_color[0] = tr;
  base_cb.tint_color[1] = tg;
  base_cb.tint_color[2] = tb;
  base_cb.tint_color[3] = ta;
  base_cb.jitter[0] = params.is_shadow_cast ? 0.0f : params.jitter_ndc_x;
  base_cb.jitter[1] = params.is_shadow_cast ? 0.0f : params.jitter_ndc_y;

  auto extract_eye = [](const float vp[16], float out_eye[3]) -> bool {
    const float a[3][3] = {
        {vp[0], vp[1], vp[2]},
        {vp[4], vp[5], vp[6]},
        {vp[12], vp[13], vp[14]},
    };
    const float b[3] = {-vp[3], -vp[7], -vp[15]};
    const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const float c01 = -(a[1][0] * a[2][2] - a[1][2] * a[2][0]);
    const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (!std::isfinite(det) || std::fabs(det) < 1e-6f) return false;
    const float inv = 1.0f / det;
    const float c10 = -(a[0][1] * a[2][2] - a[0][2] * a[2][1]);
    const float c11 = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    const float c12 = -(a[0][0] * a[2][1] - a[0][1] * a[2][0]);
    const float c20 = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    const float c21 = -(a[0][0] * a[1][2] - a[0][2] * a[1][0]);
    const float c22 = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    out_eye[0] = (c00 * b[0] + c10 * b[1] + c20 * b[2]) * inv;
    out_eye[1] = (c01 * b[0] + c11 * b[1] + c21 * b[2]) * inv;
    out_eye[2] = (c02 * b[0] + c12 * b[1] + c22 * b[2]) * inv;
    return std::isfinite(out_eye[0]) && std::isfinite(out_eye[1]) && std::isfinite(out_eye[2]);
  };
  float eye_xyz[3]{};
  const bool have_eye = extract_eye(params.view_proj, eye_xyz);
  base_cb.cam_pos[0] = eye_xyz[0];
  base_cb.cam_pos[1] = eye_xyz[1];
  base_cb.cam_pos[2] = eye_xyz[2];
  base_cb.cam_pos[3] = have_eye ? 1.0f : 0.0f;

  const bool encode_srgb =
      !params.is_shadow_cast && params.num_rts > 0u && ShouldEncodeSrgb(params.rtv_formats[0]);

  auto find_srv = [&](const std::string& p, const GpuTexture& fallback) -> DescriptorHandle {
    if (p.empty()) return fallback.srv;
    auto it = lb.gpu_textures.find(p);
    return (it != lb.gpu_textures.end() && it->second.srv.valid()) ? it->second.srv : fallback.srv;
  };

  // Three passes: 0=opaque/cutout, 1=toon outlines, 2=transparent (depth write disabled).
  const int pass_count = params.is_shadow_cast ? 1 : 3;
  for (int dp = 0; dp < pass_count; ++dp) {
    for (const auto& part : lvl.parts) {
      if (!part.visible) continue;
      auto mit = lb.data.mesh_index_by_id.find(part.mesh_id);
      if (mit == lb.data.mesh_index_by_id.end()) continue;
      const uint32_t mesh_idx = mit->second;
      const auto& mesh = lb.data.meshes[mesh_idx];
      const auto& gm = lb.gpu_meshes[mesh_idx];
      if (!gm.ready) continue;

      D3D12_VERTEX_BUFFER_VIEW active_vbv = gm.vbv;
      if (mesh.has_morphs) {
        auto& mm = inst.morph_meshes[mesh_idx];
        if (dp == 0 && !params.is_shadow_cast) {
          UpdateMorphsForInstance(cmd, lb.data, mesh, mm, part.morph_weights, dt);
        }
        if (mm.vb_ready) active_vbv = mm.vbv;
      }

      cmd->IASetVertexBuffers(0, 1, &active_vbv);
      cmd->IASetIndexBuffer(&gm.ibv);

      for (const auto& sm : mesh.submeshes) {
        if (sm.index_count == 0u || sm.material_index >= lb.data.materials.size()) continue;
        const auto& mat = lb.data.materials[sm.material_index];
        const bool is_blend = (mat.alpha_mode == AlphaMode::kBlend);
        const bool is_outline =
            (mat.shading_mode == ShadingMode::kToon && mat.outline_enable &&
             mat.outline_width > 1e-5f && !is_blend);
        if (!params.is_shadow_cast) {
          if (dp == 0 && is_blend) continue;
          if (dp == 1 && !is_outline) continue;
          if (dp == 2 && !is_blend) continue;
        }
        const bool draw_outline = (!params.is_shadow_cast && dp == 1);

        PsoKey pk{};
        pk.num_rts = params.is_shadow_cast ? 0u : std::min<uint32_t>(params.num_rts, 4u);
        for (uint32_t r = 0; r < pk.num_rts; ++r) pk.rtv_fmts[r] = params.rtv_formats[r];
        pk.dsv_fmt = params.dsv_format;
        pk.alpha_mode = draw_outline ? 0u : static_cast<uint8_t>(mat.alpha_mode);
        pk.double_sided = (!draw_outline && mat.double_sided) ? 1u : 0u;
        pk.z_enable = params.z_enable ? 1u : 0u;
        pk.z_write = (params.z_write && !is_blend) ? 1u : 0u;
        pk.z_func = static_cast<uint8_t>(params.z_func);
        pk.shadow = params.is_shadow_cast ? 1u : 0u;
        pk.outline = draw_outline ? 1u : 0u;

        ID3D12PipelineState* pso = GetOrCreatePso(pk);
        if (!pso) continue;
        cmd->SetPipelineState(pso);

        auto cb_up = backend.AllocateUpload(sizeof(DrawCB), 256u);
        if (!cb_up.cpu_ptr) continue;
        DrawCB cb = base_cb;
        cb.params[0] = static_cast<float>(mat.tint_policy);
        cb.params[1] = mat.emissive_intensity;
        cb.params[2] = mat.alpha_cutoff;
        cb.params[3] = mat.normal_path.empty() ? 0.0f : 1.0f;
        cb.params2[0] = encode_srgb ? 1.0f : 0.0f;
        cb.params2[1] = static_cast<float>(mat.alpha_mode);
        cb.params2[2] = mat.mask_path.empty() ? 0.0f : 1.0f;
        cb.params2[3] = mat.emissive_path.empty() ? 0.0f : 1.0f;
        cb.jitter[2] = static_cast<float>(mat.shading_mode);
        cb.jitter[3] = mat.alpha_scale;
        cb.toon_params[0] = mat.shadow_threshold;
        cb.toon_params[1] = mat.shadow_softness;
        cb.toon_params[2] = mat.rim_strength;
        cb.toon_params[3] = mat.rim_power;
        cb.toon_shadow[0] = SrgbToLinear(mat.shadow_color[0]);
        cb.toon_shadow[1] = SrgbToLinear(mat.shadow_color[1]);
        cb.toon_shadow[2] = SrgbToLinear(mat.shadow_color[2]);
        cb.toon_rim[0] = SrgbToLinear(mat.rim_color[0]);
        cb.toon_rim[1] = SrgbToLinear(mat.rim_color[1]);
        cb.toon_rim[2] = SrgbToLinear(mat.rim_color[2]);
        cb.toon_spec[0] = mat.spec_strength;
        cb.toon_spec[1] = mat.spec_smoothness;
        cb.toon_spec[2] = draw_outline ? 1.0f : 0.0f;
        cb.toon_spec[3] = mat.outline_width;
        cb.outline_color[0] = SrgbToLinear(mat.outline_color[0]);
        cb.outline_color[1] = SrgbToLinear(mat.outline_color[1]);
        cb.outline_color[2] = SrgbToLinear(mat.outline_color[2]);
        cb.outline_color[3] = mat.emissive_tint_with_agent ? 1.0f : 0.0f;
        std::memcpy(cb_up.cpu_ptr, &cb, sizeof(DrawCB));
        cmd->SetGraphicsRootConstantBufferView(0, cb_up.gpu_addr);

        if (!params.is_shadow_cast) {
          cmd->SetGraphicsRootDescriptorTable(1, find_srv(mat.albedo_path, default_white_).gpu);
          cmd->SetGraphicsRootDescriptorTable(2, find_srv(mat.normal_path, default_normal_).gpu);
          cmd->SetGraphicsRootDescriptorTable(3, find_srv(mat.mask_path, default_black_).gpu);
          cmd->SetGraphicsRootDescriptorTable(4, find_srv(mat.emissive_path, default_black_).gpu);
        }

        cmd->DrawIndexedInstanced(sm.index_count, 1, sm.index_start, 0, 0);
      }
    }
  }
  return true;
}

}  // namespace crackdown2::custom_agent
