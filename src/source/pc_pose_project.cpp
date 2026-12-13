#include "model_toolchain/pc_pose_project.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/pc_ani.h"
#include <cmath>
#include <cstring>
#include <set>
#include <stdexcept>
namespace model_toolchain {
PcAnimationSamples export_pc_ani_samples(const std::vector<std::uint8_t> &mdl,
                                         const std::vector<std::uint8_t> &ani) {
  check_pc_ani(mdl, ani);
  auto count = read_u32(mdl, 156), base = read_u32(mdl, 160);
  if (base > mdl.size() || count * 216 > mdl.size() - base)
    throw std::runtime_error("ANI bind span invalid");
  SmdDocument bind;
  SmdDocument::Frame frame;
  frame.time = 0;
  std::set<std::string> boneNames;
  auto f = [&](std::size_t at) {
    auto bits = read_u32(mdl, at);
    float v;
    std::memcpy(&v, &bits, 4);
    if (!std::isfinite(v))
      throw std::runtime_error("ANI bind nonfinite");
    return double(v);
  };
  for (std::size_t i = 0; i < count; ++i) {
    auto at = base + i * 216;
    auto raw = read_u32(mdl, at + 4);
    int parent = raw == 0xffffffffu ? -1 : int(raw);
    if (parent < -1 || parent >= int(i))
      throw std::runtime_error("ANI bind parent invalid");
    auto nameOffset = read_u32(mdl, at);
    if (nameOffset >= 0x80000000u)
      throw std::runtime_error("ANI bone name offset invalid");
    auto p = checked_add(at, nameOffset);
    std::string name;
    for (unsigned n = 0;; ++n) {
      if (n >= 1024 || p >= mdl.size())
        throw std::runtime_error("ANI bone name budget exceeded");
      auto c = mdl[p++];
      if (!c)
        break;
      if (c < 32 || c > 126 || c == '\"' || c == '\\')
        throw std::runtime_error("ANI bone name outside profile");
      name += char(c);
    }
    auto folded = name;
    for (auto &c : folded)
      if (c >= 'A' && c <= 'Z')
        c += 32;
    if (name.empty() || !boneNames.insert(folded).second)
      throw std::runtime_error("ANI bone name empty or duplicate");
    bind.bones.push_back({int(i), name, parent});
    frame.poses.push_back({int(i), f(at + 32), f(at + 36), f(at + 40),
                           f(at + 60), f(at + 64), f(at + 68)});
  }
  bind.skeleton.push_back(frame);
  bind.frames = 1;
  const auto prepared = prepare_bind_pose(bind);
  for (std::size_t i = 0; i < count; ++i) {
    double norm = 0, dot = 0;
    for (unsigned axis = 0; axis < 4; ++axis) {
      auto q = f(base + i * 216 + 44 + axis * 4);
      norm += q * q;
      dot += q * prepared[i].quaternion[axis];
    }
    if (std::abs(norm - 1) > 1e-5 || std::abs(std::abs(dot) - 1) > 1e-5)
      throw std::runtime_error("ANI bind quaternion differs");
    for (unsigned axis = 0; axis < 12; ++axis) {
      auto expected = prepared[i].poseToBone[axis];
      if (std::abs(f(base + i * 216 + 96 + axis * 4) - expected) >
          1e-4 * (1 + std::abs(expected)))
        throw std::runtime_error("ANI poseToBone differs");
    }
  }
  return recover_pc_raw_animations(mdl, bind, &ani);
}
} // namespace model_toolchain
