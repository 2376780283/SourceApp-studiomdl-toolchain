#include "model_toolchain/delta_pose.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
namespace model_toolchain {
namespace {
using Q = std::array<double, 4>;
Q quat(const SmdDocument::Pose &p) {
  for (auto v : {p.x, p.y, p.z, p.rx, p.ry, p.rz})
    if (!std::isfinite(v))
      throw std::runtime_error("nonfinite Delta pose");
  const auto sx = std::sin(p.rx / 2), cx = std::cos(p.rx / 2),
             sy = std::sin(p.ry / 2), cy = std::cos(p.ry / 2),
             sz = std::sin(p.rz / 2), cz = std::cos(p.rz / 2);
  return {sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz,
          cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz};
}
} // namespace
SmdDocument::Pose compose_delta_pose(const SmdDocument::Pose &base,
                                     const SmdDocument::Pose &delta,
                                     bool post) {
  if (base.bone != delta.bone)
    throw std::runtime_error("Delta bone mismatch");
  auto a = quat(post ? base : delta), b = quat(post ? delta : base);
  Q q = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
         a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
         a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
         a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
  auto length =
      std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  for (auto &v : q)
    v /= length;
  const auto x = q[0], y = q[1], z = q[2], w = q[3], s = 2 * (w * y - z * x);
  auto out = base;
  out.x += delta.x;
  out.y += delta.y;
  out.z += delta.z;
  if (std::abs(s) > 1 - 1e-15) {
    out.rx = 0;
    out.ry = std::copysign(std::acos(-1.0) / 2, s);
    out.rz = std::atan2(2 * (w * z - x * y), 1 - 2 * (x * x + z * z));
  } else {
    out.rx = std::atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y));
    out.ry = std::asin(std::clamp(s, -1.0, 1.0));
    out.rz = std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z));
  }
  for (auto v : {out.x, out.y, out.z, out.rx, out.ry, out.rz})
    if (!std::isfinite(v))
      throw std::runtime_error("Delta composition overflow");
  return out;
}
SmdDocument compose_delta_animation(const SmdDocument &base,
                                    const SmdDocument &delta, bool post) {
  if (base.bones.empty() || base.bones.size() > 128 ||
      base.bones.size() != delta.bones.size() || base.skeleton.size() != 1 ||
      delta.skeleton.empty() || delta.skeleton.size() > 5000 ||
      !base.vertices.empty() || !delta.vertices.empty())
    throw std::runtime_error("Delta animation outside pose-only profile");
  if (base.skeleton[0].poses.size() != base.bones.size())
    throw std::runtime_error("Delta base pose count differs");
  for (std::size_t b = 0; b < base.bones.size(); ++b) {
    const auto &a = base.bones[b];
    const auto &d = delta.bones[b];
    if (a.id != int(b) || d.id != a.id || a.name != d.name ||
        a.parent != d.parent || a.parent >= int(b) || a.parent < -1 ||
        base.skeleton[0].poses[b].bone != int(b))
      throw std::runtime_error("Delta skeleton mismatch");
  }
  auto out = delta;
  int previous = -1;
  for (auto &frame : out.skeleton) {
    if (frame.time <= previous || frame.poses.size() != base.bones.size())
      throw std::runtime_error("Delta frame invalid");
    previous = frame.time;
    for (std::size_t b = 0; b < base.bones.size(); ++b)
      frame.poses[b] =
          compose_delta_pose(base.skeleton[0].poses[b], frame.poses[b], post);
  }
  return out;
}
} // namespace model_toolchain
