#include "fbx_importer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <unordered_map>
#ifdef _WIN32
#include <windows.h>
#endif

#include "ufbx.h"

namespace agent_builder {

namespace {

namespace fs = std::filesystem;

std::string PathToUtf8(const fs::path& p) {
#ifdef _WIN32
  const std::wstring& w = p.native();
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(n > 0 ? n - 1 : 0, '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
  return out;
#else
  return p.string();
#endif
}

fs::path Utf8ToPath(const std::string& s) {
#ifdef _WIN32
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
  return fs::path(std::move(out));
#else
  return fs::path(s);
#endif
}

inline std::string ToStd(ufbx_string s) {
  return (s.data && s.length > 0) ? std::string(s.data, s.length) : std::string();
}

inline std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string SanitizeId(const std::string& raw, const std::string& fallback) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
      out.push_back(static_cast<char>(std::tolower(c)));
    } else if (c == ' ' || c == '-' || c == '.') {
      if (!out.empty() && out.back() != '_') out.push_back('_');
    }
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  return out.empty() ? fallback : out;
}

ufbx_vec3 TransformPoint(const ufbx_matrix& m, ufbx_vec3 v) {
  return ufbx_transform_position(&m, v);
}

ufbx_vec3 TransformDir(const ufbx_matrix& m, ufbx_vec3 v) {
  ufbx_vec3 d = ufbx_transform_direction(&m, v);
  const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
  if (len > 1e-8) {
    d.x /= len;
    d.y /= len;
    d.z /= len;
  } else {
    d = {0.0, 1.0, 0.0};
  }
  return d;
}

void ExtractTexRef(const ufbx_material_map& map, const fs::path& fbx_dir,
                   ImportedTextureRef& out) {
  const ufbx_texture* tex = map.texture;
  if (!tex) return;

  if (tex->content.data && tex->content.size > 0) {
    std::string err;
    std::string label = ToStd(tex->filename);
    if (label.empty()) label = ToStd(tex->name);
    if (label.empty()) label = "embedded_texture.png";
    if (LoadImageRgbaFromMemory(static_cast<const uint8_t*>(tex->content.data), tex->content.size,
                                label, out.embedded_image, err)) {
      out.has_embedded = true;
      out.path = label;
      return;
    }
  }

  std::string fp = ToStd(tex->filename);
  if (fp.empty()) fp = ToStd(tex->absolute_filename);
  if (fp.empty()) fp = ToStd(tex->relative_filename);
  if (fp.empty()) return;

  std::error_code ec;
  fs::path cand = Utf8ToPath(fp);
  if (fs::exists(cand, ec)) {
    out.path = PathToUtf8(cand);
    return;
  }
  const std::string rel = ToStd(tex->relative_filename);
  if (!rel.empty()) {
    fs::path r = fbx_dir / Utf8ToPath(rel);
    if (fs::exists(r, ec)) {
      out.path = PathToUtf8(r);
      return;
    }
  }
  fs::path by_name = fbx_dir / cand.filename();
  if (fs::exists(by_name, ec)) {
    out.path = PathToUtf8(by_name);
    return;
  }
  // Search common texture subfolders (including Unity/Blender *.fbm folders).
  const fs::path target_name = cand.filename();
  if (!target_name.empty()) {
    static const char* kSubDirs[] = {"Materials", "Textures", "Tex", "Images", "Recolor"};
    for (const char* sd : kSubDirs) {
      fs::path s = fbx_dir / sd / target_name;
      if (fs::exists(s, ec)) {
        out.path = PathToUtf8(s);
        return;
      }
    }
    if (fs::exists(fbx_dir, ec) && fs::is_directory(fbx_dir, ec)) {
      fs::directory_iterator it(fbx_dir, fs::directory_options::skip_permission_denied, ec);
      const fs::directory_iterator end;
      while (!ec && it != end) {
        std::error_code entry_ec;
        if (it->is_directory(entry_ec) && !entry_ec) {
          fs::path s = it->path() / target_name;
          if (fs::exists(s, entry_ec) && !entry_ec) {
            out.path = PathToUtf8(s);
            return;
          }
        }
        it.increment(ec);
        if (ec) break;
      }
    }
    // Check relative tail under parent dirs (handles moved Unity Assets\... trees).
    std::string norm_fp = fp;
    std::replace(norm_fp.begin(), norm_fp.end(), '\\', '/');
    const size_t assets_pos = norm_fp.find("/Assets/");
    if (assets_pos != std::string::npos) {
      const std::string tail = norm_fp.substr(assets_pos + 1u);
      fs::path p = fbx_dir;
      for (int up = 0; up < 5; ++up) {
        fs::path c = p / Utf8ToPath(tail);
        if (fs::exists(c, ec)) {
          out.path = PathToUtf8(c);
          return;
        }
        if (p.filename() == L"Assets") {
          fs::path c2 = p.parent_path() / Utf8ToPath(tail);
          if (fs::exists(c2, ec)) {
            out.path = PathToUtf8(c2);
            return;
          }
        }
        if (!p.has_parent_path() || p == p.parent_path()) break;
        p = p.parent_path();
      }
    }
  }
  out.path = fp;
}

void NormalizeVec3(float v[3]) {
  const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (len > 1e-6f) {
    v[0] /= len;
    v[1] /= len;
    v[2] /= len;
  }
}

void ComputeTangents(std::vector<BakedVertex>& verts, const std::vector<uint32_t>& indices) {
  std::vector<float> tan1(verts.size() * 3u, 0.0f);
  std::vector<float> tan2(verts.size() * 3u, 0.0f);

  for (size_t i = 0; i + 2 < indices.size(); i += 3u) {
    const uint32_t i0 = indices[i + 0u];
    const uint32_t i1 = indices[i + 1u];
    const uint32_t i2 = indices[i + 2u];
    const auto& v0 = verts[i0];
    const auto& v1 = verts[i1];
    const auto& v2 = verts[i2];

    const float x1 = v1.pos[0] - v0.pos[0];
    const float y1 = v1.pos[1] - v0.pos[1];
    const float z1 = v1.pos[2] - v0.pos[2];
    const float x2 = v2.pos[0] - v0.pos[0];
    const float y2 = v2.pos[1] - v0.pos[1];
    const float z2 = v2.pos[2] - v0.pos[2];

    const float s1 = v1.uv0[0] - v0.uv0[0];
    const float t1 = v1.uv0[1] - v0.uv0[1];
    const float s2 = v2.uv0[0] - v0.uv0[0];
    const float t2 = v2.uv0[1] - v0.uv0[1];

    const float denom = s1 * t2 - s2 * t1;
    if (!std::isfinite(denom) || std::fabs(denom) < 1e-7f) continue;
    const float r = std::clamp(1.0f / denom, -1e4f, 1e4f);

    const float tx = (t2 * x1 - t1 * x2) * r;
    const float ty = (t2 * y1 - t1 * y2) * r;
    const float tz = (t2 * z1 - t1 * z2) * r;

    const float bx = (s1 * x2 - s2 * x1) * r;
    const float by = (s1 * y2 - s2 * y1) * r;
    const float bz = (s1 * z2 - s2 * z1) * r;

    const uint32_t tri[3] = {i0, i1, i2};
    for (uint32_t idx : tri) {
      tan1[idx * 3 + 0] += tx;
      tan1[idx * 3 + 1] += ty;
      tan1[idx * 3 + 2] += tz;
      tan2[idx * 3 + 0] += bx;
      tan2[idx * 3 + 1] += by;
      tan2[idx * 3 + 2] += bz;
    }
  }

  for (size_t i = 0; i < verts.size(); ++i) {
    float n[3] = {verts[i].norm[0], verts[i].norm[1], verts[i].norm[2]};
    NormalizeVec3(n);
    verts[i].norm[0] = n[0];
    verts[i].norm[1] = n[1];
    verts[i].norm[2] = n[2];

    const float* t = &tan1[i * 3];
    const float ndott = n[0] * t[0] + n[1] * t[1] + n[2] * t[2];
    float ot[3] = {t[0] - n[0] * ndott, t[1] - n[1] * ndott, t[2] - n[2] * ndott};
    const float tlen = std::sqrt(ot[0] * ot[0] + ot[1] * ot[1] + ot[2] * ot[2]);
    if (tlen < 1e-6f) {
      // Pick arbitrary orthogonal tangent.
      if (std::fabs(n[1]) < 0.9f) {
        ot[0] = n[2]; ot[1] = 0.0f; ot[2] = -n[0];
      } else {
        ot[0] = 1.0f; ot[1] = 0.0f; ot[2] = 0.0f;
      }
      const float dt = n[0] * ot[0] + n[1] * ot[1] + n[2] * ot[2];
      ot[0] -= n[0] * dt; ot[1] -= n[1] * dt; ot[2] -= n[2] * dt;
      NormalizeVec3(ot);
      verts[i].tang[0] = ot[0];
      verts[i].tang[1] = ot[1];
      verts[i].tang[2] = ot[2];
      verts[i].tang[3] = 1.0f;
    } else {
      ot[0] /= tlen; ot[1] /= tlen; ot[2] /= tlen;
      const float cx = n[1] * ot[2] - n[2] * ot[1];
      const float cy = n[2] * ot[0] - n[0] * ot[2];
      const float cz = n[0] * ot[1] - n[1] * ot[0];
      const float* b = &tan2[i * 3];
      const float handed = (cx * b[0] + cy * b[1] + cz * b[2]) < 0.0f ? -1.0f : 1.0f;
      verts[i].tang[0] = ot[0];
      verts[i].tang[1] = ot[1];
      verts[i].tang[2] = ot[2];
      verts[i].tang[3] = handed;
    }
  }
}

void ResetBbox(float bmin[3], float bmax[3]) {
  for (int i = 0; i < 3; ++i) {
    bmin[i] = std::numeric_limits<float>::max();
    bmax[i] = std::numeric_limits<float>::lowest();
  }
}

void ExpandBbox(float bmin[3], float bmax[3], const float p[3]) {
  for (int i = 0; i < 3; ++i) {
    bmin[i] = std::min(bmin[i], p[i]);
    bmax[i] = std::max(bmax[i], p[i]);
  }
}

void FinalizeBbox(float bmin[3], float bmax[3]) {
  if (bmin[0] > bmax[0]) {
    bmin[0] = bmin[1] = bmin[2] = 0.0f;
    bmax[0] = bmax[1] = bmax[2] = 0.0f;
  }
}

}  // namespace

bool ImportFbxFile(const std::string& path, ImportedFbx& out, std::string& err) {
  ufbx_load_opts opts{};
  opts.target_axes = ufbx_axes_right_handed_y_up;
  opts.target_unit_meters = 1.0;
  opts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
  opts.ignore_missing_external_files = true;
  opts.load_external_files = false;
  opts.generate_missing_normals = true;

  ufbx_error uerr{};
  ufbx_scene* scene = ufbx_load_file(path.c_str(), &opts, &uerr);
  if (!scene) {
    err = std::string("ufbx failed loading '") + path + "': " + uerr.description.data;
    return false;
  }
  struct SceneGuard {
    ufbx_scene* s;
    ~SceneGuard() { ufbx_free_scene(s); }
  } guard{scene};

  ImportedFbx res{};
  res.path = path;
  const fs::path fbx_path = Utf8ToPath(path);
  const fs::path fbx_dir = fbx_path.parent_path();
  res.display_name = PathToUtf8(fbx_path.stem());

  // 1. Collect skeleton bone nodes referenced by skin clusters (plus their ancestor chains).
  std::unordered_map<const ufbx_node*, int32_t> node_to_bone;
  std::vector<const ufbx_node*> bone_nodes;

  auto register_bone = [&](const ufbx_node* node) -> int32_t {
    if (!node) return -1;
    if (auto it = node_to_bone.find(node); it != node_to_bone.end()) return it->second;
    const int32_t idx = static_cast<int32_t>(bone_nodes.size());
    node_to_bone[node] = idx;
    bone_nodes.push_back(node);
    return idx;
  };

  for (size_t i = 0; i < scene->skin_deformers.count; ++i) {
    const ufbx_skin_deformer* skin = scene->skin_deformers.data[i];
    for (size_t c = 0; c < skin->clusters.count; ++c) {
      const ufbx_node* bn = skin->clusters.data[c]->bone_node;
      // Register chain top-down so parents come before children when possible.
      std::vector<const ufbx_node*> chain;
      for (const ufbx_node* cur = bn; cur && !cur->is_root; cur = cur->parent) {
        if (cur->attrib_type == UFBX_ELEMENT_MESH) break;
        chain.push_back(cur);
      }
      for (auto it = chain.rbegin(); it != chain.rend(); ++it) register_bone(*it);
    }
  }
  // If no skin deformer existed, gather explicit bone/skeleton nodes anyway.
  if (bone_nodes.empty()) {
    for (size_t i = 0; i < scene->bones.count; ++i) {
      const ufbx_node* bn = scene->bones.data[i]->element.instances.count > 0
                                ? scene->bones.data[i]->element.instances.data[0]
                                : nullptr;
      if (bn) register_bone(bn);
    }
  }

  res.bones.reserve(bone_nodes.size());
  for (size_t i = 0; i < bone_nodes.size(); ++i) {
    const ufbx_node* n = bone_nodes[i];
    SourceBoneInfo bi{};
    bi.index = static_cast<int32_t>(i);
    if (n->parent) {
      if (auto pit = node_to_bone.find(n->parent); pit != node_to_bone.end()) {
        bi.parent = pit->second;
      }
    }
    bi.name = ToStd(n->name);
    if (bi.name.empty()) bi.name = "bone_" + std::to_string(i);
    const ufbx_vec3 wp = ufbx_transform_position(&n->node_to_world, {0.0, 0.0, 0.0});
    bi.model_pos[0] = static_cast<float>(wp.x);
    bi.model_pos[1] = static_cast<float>(wp.y);
    bi.model_pos[2] = static_cast<float>(wp.z);
    res.bones.push_back(std::move(bi));
  }
  res.bone_map = AutoMapBones(res.bones);

  // 2. Materials.
  std::unordered_map<const ufbx_material*, int32_t> mat_map;
  for (size_t i = 0; i < scene->materials.count; ++i) {
    const ufbx_material* m = scene->materials.data[i];
    ImportedMaterial im{};
    im.name = ToStd(m->name);
    if (im.name.empty()) im.name = "material_" + std::to_string(i);
    if (m->pbr.base_color.has_value) {
      im.diffuse_color[0] = static_cast<float>(m->pbr.base_color.value_vec4.x);
      im.diffuse_color[1] = static_cast<float>(m->pbr.base_color.value_vec4.y);
      im.diffuse_color[2] = static_cast<float>(m->pbr.base_color.value_vec4.z);
      im.diffuse_color[3] = static_cast<float>(m->pbr.base_color.value_vec4.w);
    } else if (m->fbx.diffuse_color.has_value) {
      im.diffuse_color[0] = static_cast<float>(m->fbx.diffuse_color.value_vec3.x);
      im.diffuse_color[1] = static_cast<float>(m->fbx.diffuse_color.value_vec3.y);
      im.diffuse_color[2] = static_cast<float>(m->fbx.diffuse_color.value_vec3.z);
      im.diffuse_color[3] = 1.0f;
    }

    if (m->pbr.base_color.texture) ExtractTexRef(m->pbr.base_color, fbx_dir, im.albedo);
    else if (m->fbx.diffuse_color.texture) ExtractTexRef(m->fbx.diffuse_color, fbx_dir, im.albedo);

    if (m->pbr.normal_map.texture) ExtractTexRef(m->pbr.normal_map, fbx_dir, im.normal);
    else if (m->fbx.normal_map.texture) ExtractTexRef(m->fbx.normal_map, fbx_dir, im.normal);
    else if (m->fbx.bump.texture) ExtractTexRef(m->fbx.bump, fbx_dir, im.normal);

    if (m->pbr.emission_color.texture) ExtractTexRef(m->pbr.emission_color, fbx_dir, im.emissive);
    else if (m->fbx.emission_color.texture) ExtractTexRef(m->fbx.emission_color, fbx_dir, im.emissive);

    if (m->pbr.opacity.texture) {
      im.alpha_mask = true;
    }
    mat_map[m] = static_cast<int32_t>(res.materials.size());
    res.materials.push_back(std::move(im));
  }
  if (res.materials.empty()) {
    ImportedMaterial def{};
    def.name = "default_mat";
    res.materials.push_back(std::move(def));
  }

  // 3. Meshes (one ImportedMesh per mesh node).
  std::vector<uint32_t> tri_indices;
  for (size_t ni = 0; ni < scene->nodes.count; ++ni) {
    const ufbx_node* node = scene->nodes.data[ni];
    if (!node->mesh) continue;
    const ufbx_mesh* mesh = node->mesh;
    if (mesh->num_faces == 0 || mesh->num_indices == 0) continue;

    ImportedMesh im{};
    const std::string node_name = ToStd(node->name).empty() ? ToStd(mesh->name) : ToStd(node->name);
    im.display_name = node_name.empty() ? ("mesh_" + std::to_string(res.meshes.size())) : node_name;
    {
      const std::string base_id = SanitizeId(im.display_name, "mesh_" + std::to_string(res.meshes.size()));
      std::string cand = base_id;
      uint32_t dup_n = 2u;
      auto id_taken = [&](const std::string& id) {
        std::string low = ToLowerAscii(id);
        for (const auto& existing : res.meshes) {
          if (ToLowerAscii(existing.id) == low) return true;
        }
        return false;
      };
      while (id_taken(cand)) cand = base_id + "_" + std::to_string(dup_n++);
      im.id = std::move(cand);
    }
    ResetBbox(im.bbox_min, im.bbox_max);

    const ufbx_matrix geom_to_world = node->geometry_to_world;
    const ufbx_matrix norm_to_world = ufbx_matrix_for_normals(&geom_to_world);
    const bool flip_winding = ufbx_matrix_determinant(&geom_to_world) < 0.0;

    // Pre-collect per-control-vertex raw bone weights from first skin deformer (if any).
    std::vector<std::vector<std::pair<int32_t, float>>> cp_weights(mesh->num_vertices);
    if (mesh->skin_deformers.count > 0) {
      const ufbx_skin_deformer* skin = mesh->skin_deformers.data[0];
      std::vector<int32_t> cluster_to_bone(skin->clusters.count, -1);
      for (size_t c = 0; c < skin->clusters.count; ++c) {
        if (auto it = node_to_bone.find(skin->clusters.data[c]->bone_node);
            it != node_to_bone.end()) {
          cluster_to_bone[c] = it->second;
        }
      }
      for (size_t v = 0; v < skin->vertices.count && v < mesh->num_vertices; ++v) {
        const ufbx_skin_vertex sv = skin->vertices.data[v];
        auto& dst = cp_weights[v];
        for (uint32_t wi = 0; wi < sv.num_weights; ++wi) {
          const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + wi];
          if (sw.cluster_index < cluster_to_bone.size() && cluster_to_bone[sw.cluster_index] >= 0) {
            dst.emplace_back(cluster_to_bone[sw.cluster_index], static_cast<float>(sw.weight));
          }
        }
      }
    }

    // Pre-select the best UV set per local material (handles multi-UV joined Blender/Unity FBXs
    // where some materials have collapsed UVs on UVMap and real UVs on UVMap.001).
    std::unordered_map<int32_t, size_t> mat_uv_set;
    if (mesh->uv_sets.count > 1u) {
      struct UvBounds { float u0=1e9f, u1=-1e9f, v0=1e9f, v1=-1e9f; bool any=false; };
      std::unordered_map<int32_t, std::vector<UvBounds>> bounds_by_mat;
      for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
        int32_t lmat = 0;
        if (fi < mesh->face_material.count && mesh->face_material.data[fi] < node->materials.count) {
          const ufbx_material* m = node->materials.data[mesh->face_material.data[fi]];
          if (auto mit = mat_map.find(m); mit != mat_map.end()) lmat = mit->second;
        }
        auto& vec = bounds_by_mat[lmat];
        if (vec.empty()) vec.resize(mesh->uv_sets.count);
        const ufbx_face face = mesh->faces.data[fi];
        for (uint32_t k = 0; k < face.num_indices; ++k) {
          const uint32_t corner = face.index_begin + k;
          for (size_t ui = 0; ui < mesh->uv_sets.count; ++ui) {
            const auto& uvs = mesh->uv_sets.data[ui].vertex_uv;
            if (!uvs.exists || corner >= uvs.indices.count) continue;
            const ufbx_vec2 uv = uvs.values.data[uvs.indices.data[corner]];
            auto& b = vec[ui];
            b.u0 = std::min(b.u0, static_cast<float>(uv.x));
            b.u1 = std::max(b.u1, static_cast<float>(uv.x));
            b.v0 = std::min(b.v0, static_cast<float>(uv.y));
            b.v1 = std::max(b.v1, static_cast<float>(uv.y));
            b.any = true;
          }
        }
      }
      for (const auto& [lmat, vec] : bounds_by_mat) {
        size_t best_ui = 0u;
        float best_area = -1.0f;
        for (size_t ui = 0; ui < vec.size(); ++ui) {
          if (!vec[ui].any) continue;
          const float du = std::max(0.0f, vec[ui].u1 - vec[ui].u0);
          const float dv = std::max(0.0f, vec[ui].v1 - vec[ui].v0);
          const float area = du * dv;
          // Prefer uv_set[0] on near-ties so standard meshes stay on UV0.
          if (area > best_area + (best_ui == 0u ? 0.05f : 0.001f)) {
            best_area = area;
            best_ui = ui;
          }
        }
        mat_uv_set[lmat] = best_ui;
      }
    }

    // Group triangles by local material index so each material forms one contiguous submesh.
    std::unordered_map<int32_t, std::vector<uint32_t>> part_tris;
    tri_indices.resize(mesh->max_face_triangles * 3u);

    // Also maintain a control-vertex -> output-vertices reverse list for fast morph delta mapping.
    std::vector<std::vector<uint32_t>> cp_to_out_verts(mesh->num_vertices);

    // Deduplicate identical split vertices per material and UV handedness (preserves mirrored seams).
    struct VertexDedupKey {
      int32_t local_mat_idx = 0;
      uint32_t cp = 0u;
      int8_t uv_sign = 0;
      uint32_t pos[3]{};
      uint32_t norm[3]{};
      uint32_t uv0[2]{};
      bool operator==(const VertexDedupKey& o) const noexcept {
        return local_mat_idx == o.local_mat_idx && cp == o.cp && uv_sign == o.uv_sign &&
               std::memcmp(pos, o.pos, sizeof(pos)) == 0 &&
               std::memcmp(norm, o.norm, sizeof(norm)) == 0 &&
               std::memcmp(uv0, o.uv0, sizeof(uv0)) == 0;
      }
    };
    struct VertexDedupHash {
      size_t operator()(const VertexDedupKey& k) const noexcept {
        uint64_t h = 14695981039346656037ull;
        auto mix = [&](uint32_t v) {
          h ^= v;
          h *= 1099511628211ull;
        };
        mix(static_cast<uint32_t>(k.local_mat_idx));
        mix(k.cp);
        mix(static_cast<uint32_t>(static_cast<uint8_t>(k.uv_sign)));
        for (uint32_t v : k.pos) mix(v);
        for (uint32_t v : k.norm) mix(v);
        for (uint32_t v : k.uv0) mix(v);
        return static_cast<size_t>(h);
      }
    };
    auto float_key_bits = [](float f) -> uint32_t {
      if (f == 0.0f) return 0u;  // canonicalize -0.0f to +0.0f
      uint32_t bits = 0u;
      std::memcpy(&bits, &f, sizeof(bits));
      return bits;
    };
    std::unordered_map<VertexDedupKey, uint32_t, VertexDedupHash> dedup;
    dedup.reserve(mesh->num_vertices);

    for (size_t fi = 0; fi < mesh->faces.count; ++fi) {
      const ufbx_face face = mesh->faces.data[fi];
      const uint32_t num_tris = ufbx_triangulate_face(tri_indices.data(), tri_indices.size(), mesh, face);
      if (num_tris == 0u) continue;

      int32_t local_mat_idx = 0;
      if (fi < mesh->face_material.count && mesh->face_material.data[fi] < node->materials.count) {
        const ufbx_material* m = node->materials.data[mesh->face_material.data[fi]];
        if (auto mit = mat_map.find(m); mit != mat_map.end()) local_mat_idx = mit->second;
      } else if (node->materials.count > 0) {
        if (auto mit = mat_map.find(node->materials.data[0]); mit != mat_map.end()) {
          local_mat_idx = mit->second;
        }
      }

      const ufbx_vertex_vec2* chosen_uv = mesh->vertex_uv.exists ? &mesh->vertex_uv : nullptr;
      if (auto uit = mat_uv_set.find(local_mat_idx); uit != mat_uv_set.end()) {
        const auto& uvs = mesh->uv_sets.data[uit->second].vertex_uv;
        if (uvs.exists) chosen_uv = &uvs;
      }

      if (flip_winding) {
        for (uint32_t t = 0; t < num_tris; ++t) {
          std::swap(tri_indices[t * 3u + 1u], tri_indices[t * 3u + 2u]);
        }
      }
      auto& dst_idx = part_tris[local_mat_idx];
      for (uint32_t t = 0; t < num_tris; ++t) {
        int8_t tri_uv_sign = 0;
        if (chosen_uv) {
          const uint32_t c0 = tri_indices[t * 3u + 0u];
          const uint32_t c1 = tri_indices[t * 3u + 1u];
          const uint32_t c2 = tri_indices[t * 3u + 2u];
          if (c0 < chosen_uv->indices.count && c1 < chosen_uv->indices.count &&
              c2 < chosen_uv->indices.count) {
            const ufbx_vec2 u0 = chosen_uv->values.data[chosen_uv->indices.data[c0]];
            const ufbx_vec2 u1 = chosen_uv->values.data[chosen_uv->indices.data[c1]];
            const ufbx_vec2 u2 = chosen_uv->values.data[chosen_uv->indices.data[c2]];
            const float s1 = static_cast<float>(u1.x - u0.x);
            const float t1 = static_cast<float>(u0.y - u1.y);
            const float s2 = static_cast<float>(u2.x - u0.x);
            const float t2 = static_cast<float>(u0.y - u2.y);
            const float det = s1 * t2 - s2 * t1;
            if (std::isfinite(det) && std::fabs(det) > 1e-10f) tri_uv_sign = (det < 0.0f) ? -1 : 1;
          }
        }
        for (uint32_t k = 0; k < 3u; ++k) {
        const uint32_t ti = t * 3u + k;
        const uint32_t corner = tri_indices[ti];
        const uint32_t cp = mesh->vertex_indices.data[corner];
        RawVertex rv{};
        const ufbx_vec3 wp = TransformPoint(geom_to_world, mesh->vertex_position.values.data[mesh->vertex_position.indices.data[corner]]);
        rv.pos[0] = static_cast<float>(wp.x);
        rv.pos[1] = static_cast<float>(wp.y);
        rv.pos[2] = static_cast<float>(wp.z);

        if (mesh->vertex_normal.exists && corner < mesh->vertex_normal.indices.count) {
          const ufbx_vec3 wn = TransformDir(norm_to_world, mesh->vertex_normal.values.data[mesh->vertex_normal.indices.data[corner]]);
          rv.norm[0] = static_cast<float>(wn.x);
          rv.norm[1] = static_cast<float>(wn.y);
          rv.norm[2] = static_cast<float>(wn.z);
        }
        if (chosen_uv && corner < chosen_uv->indices.count) {
          const ufbx_vec2 uv = chosen_uv->values.data[chosen_uv->indices.data[corner]];
          rv.uv0[0] = static_cast<float>(uv.x);
          rv.uv0[1] = 1.0f - static_cast<float>(uv.y);  // DirectX top-left V
        }

        VertexDedupKey key{};
        key.local_mat_idx = local_mat_idx;
        key.cp = cp;
        key.uv_sign = tri_uv_sign;
        key.pos[0] = float_key_bits(rv.pos[0]);
        key.pos[1] = float_key_bits(rv.pos[1]);
        key.pos[2] = float_key_bits(rv.pos[2]);
        key.norm[0] = float_key_bits(rv.norm[0]);
        key.norm[1] = float_key_bits(rv.norm[1]);
        key.norm[2] = float_key_bits(rv.norm[2]);
        key.uv0[0] = float_key_bits(rv.uv0[0]);
        key.uv0[1] = float_key_bits(rv.uv0[1]);

        if (auto it = dedup.find(key); it != dedup.end()) {
          dst_idx.push_back(it->second);
        } else {
          rv.src_control_vertex = cp;
          if (cp < cp_weights.size()) rv.raw_weights = cp_weights[cp];
          const uint32_t out_vi = static_cast<uint32_t>(im.raw_vertices.size());
          dedup.emplace(key, out_vi);
          im.raw_vertices.push_back(std::move(rv));
          if (cp < cp_to_out_verts.size()) cp_to_out_verts[cp].push_back(out_vi);
          ExpandBbox(im.bbox_min, im.bbox_max, im.raw_vertices.back().pos);
          dst_idx.push_back(out_vi);
        }
        }
      }
    }
    FinalizeBbox(im.bbox_min, im.bbox_max);

    for (auto& [lmat, tris] : part_tris) {
      if (tris.empty()) continue;
      ImportedSubmesh sm{};
      sm.index_start = static_cast<uint32_t>(im.indices.size());
      sm.index_count = static_cast<uint32_t>(tris.size());
      sm.local_material_idx = lmat;
      ResetBbox(sm.bbox_min, sm.bbox_max);
      for (uint32_t idx : tris) {
        im.indices.push_back(idx);
        ExpandBbox(sm.bbox_min, sm.bbox_max, im.raw_vertices[idx].pos);
      }
      FinalizeBbox(sm.bbox_min, sm.bbox_max);
      im.submeshes.push_back(sm);
    }

    // Extract blend-shape morph targets mapped cleanly onto split output vertices.
    uint32_t next_target_id = 0u;
    for (size_t bdi = 0; bdi < mesh->blend_deformers.count; ++bdi) {
      const ufbx_blend_deformer* bd = mesh->blend_deformers.data[bdi];
      for (size_t chi = 0; chi < bd->channels.count; ++chi) {
        const ufbx_blend_channel* ch = bd->channels.data[chi];
        const ufbx_blend_shape* bs = ch->target_shape;
        if (!bs && ch->keyframes.count > 0) bs = ch->keyframes.data[ch->keyframes.count - 1].shape;
        if (!bs || bs->num_offsets == 0) continue;

        ImportedMorphTarget mt{};
        mt.target_id = next_target_id++;
        mt.name = ToStd(ch->name);
        if (mt.name.empty()) mt.name = ToStd(bs->name);
        if (mt.name.empty()) mt.name = "morph_" + std::to_string(mt.target_id);
        mt.default_weight = 0.0f;

        for (size_t oi = 0; oi < bs->num_offsets; ++oi) {
          const uint32_t cp = bs->offset_vertices.data[oi];
          if (cp >= cp_to_out_verts.size()) continue;
          const ufbx_vec3 dp_local = bs->position_offsets.data[oi];
          const ufbx_vec3 dp_world = ufbx_transform_direction(&geom_to_world, dp_local);
          float dpos[3] = {static_cast<float>(dp_world.x), static_cast<float>(dp_world.y),
                           static_cast<float>(dp_world.z)};
          float dnorm[3] = {0.0f, 0.0f, 0.0f};
          if (oi < bs->normal_offsets.count) {
            const ufbx_vec3 dn_world =
                ufbx_transform_direction(&norm_to_world, bs->normal_offsets.data[oi]);
            dnorm[0] = static_cast<float>(dn_world.x);
            dnorm[1] = static_cast<float>(dn_world.y);
            dnorm[2] = static_cast<float>(dn_world.z);
          }
          const float pos_mag = std::sqrt(dpos[0] * dpos[0] + dpos[1] * dpos[1] + dpos[2] * dpos[2]);
          const float nrm_mag =
              std::sqrt(dnorm[0] * dnorm[0] + dnorm[1] * dnorm[1] + dnorm[2] * dnorm[2]);
          if (pos_mag < 1e-5f && nrm_mag < 1e-4f) continue;

          for (uint32_t ovi : cp_to_out_verts[cp]) {
            ImportedMorphDelta dl{};
            dl.vertex_index = ovi;
            dl.dpos[0] = dpos[0]; dl.dpos[1] = dpos[1]; dl.dpos[2] = dpos[2];
            dl.dnorm[0] = dnorm[0]; dl.dnorm[1] = dnorm[1]; dl.dnorm[2] = dnorm[2];
            mt.deltas.push_back(dl);
          }
        }
        if (!mt.deltas.empty()) im.morphs.push_back(std::move(mt));
      }
    }

    if (!im.indices.empty()) res.meshes.push_back(std::move(im));
  }

  if (res.meshes.empty()) {
    err = "no renderable meshes found in '" + path + "'";
    return false;
  }

  out = std::move(res);
  return true;
}

void BakeImportedMesh(const ImportedMesh& mesh, const std::vector<SourceBoneInfo>& bones,
                      const BoneMap& map, float scale_mul, float yaw_deg,
                      const float offset_xyz[3], std::vector<BakedVertex>& out_verts,
                      float out_bbox_min[3], float out_bbox_max[3],
                      std::vector<ImportedMorphTarget>* out_transformed_morphs,
                      bool retarget_arms_to_champ1,
                      bool retarget_limb_lengths,
                      LimbRetargetReport* out_limb_report,
                      bool retarget_legs_to_champ1,
                      const ManualPoseAlign* manual_align,
                      bool retarget_spine_length,
                      float out_joint_pos[kChamp1BoneCount * 3],
                      const std::unordered_map<int32_t, uint16_t>* extra_bone_map) {
  const float rad = yaw_deg * (3.14159265358979323846f / 180.0f);
  const float cy = std::cos(rad);
  const float sy = std::sin(rad);
  const float ox = offset_xyz ? offset_xyz[0] : 0.0f;
  const float oy = offset_xyz ? offset_xyz[1] : 0.0f;
  const float oz = offset_xyz ? offset_xyz[2] : 0.0f;

  // Build optional spine-length, arm/leg rest-pose, segment-length, and manual pose alignment matrices.
  const bool has_manual =
      manual_align &&
      (std::fabs(manual_align->spine_length_scale - 1.0f) > 1e-4f ||
       std::fabs(manual_align->arm_spread_deg) > 1e-4f ||
       std::fabs(manual_align->arm_pitch_deg) > 1e-4f ||
       std::fabs(manual_align->leg_spread_deg) > 1e-4f ||
       std::fabs(manual_align->leg_pitch_deg) > 1e-4f ||
       std::fabs(manual_align->knee_bend_deg) > 1e-4f ||
       std::fabs(manual_align->foot_yaw_deg) > 1e-4f);
  const bool do_retarget =
      (retarget_arms_to_champ1 || retarget_legs_to_champ1 || retarget_limb_lengths ||
       retarget_spine_length || has_manual) &&
      !bones.empty();
  float retarget_pos[kChamp1BoneCount * 16]{};
  float retarget_nrm[kChamp1BoneCount * 16]{};
  if (do_retarget || (out_joint_pos && !bones.empty())) {
    std::vector<SourceBoneInfo> tb = bones;
    for (auto& b : tb) {
      const float bx = b.model_pos[0] * scale_mul;
      const float by = b.model_pos[1] * scale_mul;
      const float bz = b.model_pos[2] * scale_mul;
      b.model_pos[0] = bx * cy + bz * sy + ox;
      b.model_pos[1] = by + oy;
      b.model_pos[2] = -bx * sy + bz * cy + oz;
    }
    ComputeLimbRetargetMatrices(
        bones, tb, map,
        do_retarget ? retarget_arms_to_champ1 : false,
        do_retarget ? retarget_limb_lengths : false,
        retarget_pos, retarget_nrm, out_limb_report,
        do_retarget ? retarget_legs_to_champ1 : false,
        do_retarget ? manual_align : nullptr,
        do_retarget ? retarget_spine_length : false,
        out_joint_pos);
  } else if (out_limb_report) {
    *out_limb_report = LimbRetargetReport{};
  }

  out_verts.resize(mesh.raw_vertices.size());
  ResetBbox(out_bbox_min, out_bbox_max);

  for (size_t i = 0; i < mesh.raw_vertices.size(); ++i) {
    const auto& rv = mesh.raw_vertices[i];
    auto& bv = out_verts[i];

    const float px = rv.pos[0] * scale_mul;
    const float py = rv.pos[1] * scale_mul;
    const float pz = rv.pos[2] * scale_mul;
    float vx = px * cy + pz * sy + ox;
    float vy = py + oy;
    float vz = -px * sy + pz * cy + oz;

    float nx = rv.norm[0] * cy + rv.norm[2] * sy;
    float ny = rv.norm[1];
    float nz = -rv.norm[0] * sy + rv.norm[2] * cy;

    bv.uv0[0] = rv.uv0[0];
    bv.uv0[1] = rv.uv0[1];
    bv.reserved = 0u;
    RemapAndNormalizeWeights(rv.raw_weights, bones, map, bv.bone_indices, bv.bone_weights,
                             extra_bone_map);

    if (do_retarget) {
      float rx = 0.0f, ry = 0.0f, rz = 0.0f;
      float rnx = 0.0f, rny = 0.0f, rnz = 0.0f;
      for (int k = 0; k < 4; ++k) {
        const float w = static_cast<float>(bv.bone_weights[k]) / 255.0f;
        if (w <= 0.0f) continue;
        // Extra bendy bones (>= 54) transform with their nearest mapped CHAMP1 ancestor during bake.
        const uint32_t raw_bi = bv.bone_indices[k];
        uint32_t bi = raw_bi;
        if (bi >= kChamp1BoneCount) {
          bi = 1u;
          if (!rv.raw_weights.empty()) {
            for (const auto& [si, sw] : rv.raw_weights) {
              if (sw <= 1e-6f) continue;
              if (extra_bone_map) {
                auto it = extra_bone_map->find(si);
                if (it != extra_bone_map->end() && it->second == raw_bi) {
                  bi = static_cast<uint32_t>(ResolveBoneToChamp1(si, bones, map, nullptr));
                  break;
                }
              }
            }
          }
          if (bi >= kChamp1BoneCount) bi = 1u;
        }
        const float* mp = retarget_pos + bi * 16u;
        const float* mn = retarget_nrm + bi * 16u;
        rx += w * (vx * mp[0] + vy * mp[4] + vz * mp[8] + mp[12]);
        ry += w * (vx * mp[1] + vy * mp[5] + vz * mp[9] + mp[13]);
        rz += w * (vx * mp[2] + vy * mp[6] + vz * mp[10] + mp[14]);
        rnx += w * (nx * mn[0] + ny * mn[4] + nz * mn[8]);
        rny += w * (nx * mn[1] + ny * mn[5] + nz * mn[9]);
        rnz += w * (nx * mn[2] + ny * mn[6] + nz * mn[10]);
      }
      vx = rx; vy = ry; vz = rz;
      nx = rnx; ny = rny; nz = rnz;
    }

    bv.pos[0] = vx; bv.pos[1] = vy; bv.pos[2] = vz;
    bv.norm[0] = nx; bv.norm[1] = ny; bv.norm[2] = nz;
    NormalizeVec3(bv.norm);
    ExpandBbox(out_bbox_min, out_bbox_max, bv.pos);
  }
  FinalizeBbox(out_bbox_min, out_bbox_max);
  ComputeTangents(out_verts, mesh.indices);

  if (out_transformed_morphs) {
    *out_transformed_morphs = mesh.morphs;
    for (auto& mt : *out_transformed_morphs) {
      for (auto& dl : mt.deltas) {
        const float dx = dl.dpos[0] * scale_mul;
        const float dy = dl.dpos[1] * scale_mul;
        const float dz = dl.dpos[2] * scale_mul;
        float tx = dx * cy + dz * sy;
        float ty = dy;
        float tz = -dx * sy + dz * cy;

        const float nx = dl.dnorm[0];
        const float ny = dl.dnorm[1];
        const float nz = dl.dnorm[2];
        float tnx = nx * cy + nz * sy;
        float tny = ny;
        float tnz = -nx * sy + nz * cy;

        if (do_retarget && dl.vertex_index < out_verts.size()) {
          const auto& bv = out_verts[dl.vertex_index];
          float rx = 0.0f, ry = 0.0f, rz = 0.0f;
          float rnx = 0.0f, rny = 0.0f, rnz = 0.0f;
          for (int k = 0; k < 4; ++k) {
            const float w = static_cast<float>(bv.bone_weights[k]) / 255.0f;
            if (w <= 0.0f) continue;
            uint32_t bi = bv.bone_indices[k];
            if (bi >= kChamp1BoneCount) {
              bi = 1u;
              if (dl.vertex_index < mesh.raw_vertices.size()) {
                for (const auto& [si, sw] : mesh.raw_vertices[dl.vertex_index].raw_weights) {
                  if (sw <= 1e-6f) continue;
                  if (extra_bone_map) {
                    auto it = extra_bone_map->find(si);
                    if (it != extra_bone_map->end() && it->second == bv.bone_indices[k]) {
                      bi = static_cast<uint32_t>(ResolveBoneToChamp1(si, bones, map, nullptr));
                      break;
                    }
                  }
                }
              }
              if (bi >= kChamp1BoneCount) bi = 1u;
            }
            const float* mp = retarget_pos + bi * 16u;
            const float* mn = retarget_nrm + bi * 16u;
            rx += w * (tx * mp[0] + ty * mp[4] + tz * mp[8]);
            ry += w * (tx * mp[1] + ty * mp[5] + tz * mp[9]);
            rz += w * (tx * mp[2] + ty * mp[6] + tz * mp[10]);
            rnx += w * (tnx * mn[0] + tny * mn[4] + tnz * mn[8]);
            rny += w * (tnx * mn[1] + tny * mn[5] + tnz * mn[9]);
            rnz += w * (tnx * mn[2] + tny * mn[6] + tnz * mn[10]);
          }
          tx = rx; ty = ry; tz = rz;
          tnx = rnx; tny = rny; tnz = rnz;
        }
        dl.dpos[0] = tx; dl.dpos[1] = ty; dl.dpos[2] = tz;
        dl.dnorm[0] = tnx; dl.dnorm[1] = tny; dl.dnorm[2] = tnz;
      }
    }
  }
}

}  // namespace agent_builder
