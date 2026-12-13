#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <set>
#include <stdexcept>
#include <vector>
namespace model_toolchain {
struct PhySurfaceSummary {
  std::size_t hulls = 0, triangles = 0, pointReferences = 0;
};
// Serialized little-endian IVP poly profile, no native bitfield casts.
// Coordinates remain in physics-local units; no collision SMD is inferred.
template <class View>
PhySurfaceSummary inspect_phy_surface(
    const View &v, std::size_t start, std::size_t size,
    const std::function<void(
        std::size_t, const std::array<std::array<float, 3>, 3> &)> &emit = {}) {
  if (size < 48)
    throw std::runtime_error("IVP surface header truncated");
  const auto end = start + size;
  auto span = [&](std::size_t at, std::size_t n) {
    if (at < start || at > end || n > end - at)
      throw std::runtime_error("IVP span outside solid surface");
    v.span(at, n);
  };
  auto relative = [&](std::size_t owner, std::size_t field, std::size_t n) {
    auto target = v.rel(owner, field, n);
    span(target, n);
    return target;
  };
  for (std::size_t at = start; at < start + 28; at += 4)
    v.finite(at);
  if ((v.u(start + 28) >> 8) != size)
    throw std::runtime_error("IVP surface byte size mismatch");
  auto root = relative(start, start + 32, 28);
  std::vector<std::size_t> stack{root};
  std::set<std::size_t> visited, ledges;
  PhySurfaceSummary result;
  while (!stack.empty()) {
    auto node = stack.back();
    stack.pop_back();
    span(node, 28);
    if (!visited.insert(node).second)
      throw std::runtime_error("IVP tree cycle/shared node");
    if (visited.size() > 100000)
      throw std::runtime_error("IVP node budget exceeded");
    for (std::size_t field = 8; field < 24; field += 4)
      v.finite(node + field);
    if (v.u(node) != 0) {
      auto left = node + 28;
      span(left, 28);
      stack.push_back(left);
      stack.push_back(relative(node, node, 28));
      continue;
    }
    auto ledge = relative(node, node + 4, 16);
    if (!ledges.insert(ledge).second)
      continue;
    const auto bits = v.u(ledge + 8);
    const auto ledgeSize = std::size_t(bits >> 8) * 16;
    if (bits & 3)
      throw std::runtime_error("IVP leaf has nonterminal ledge");
    // n_triangles is a serialized signed short.
    auto nt =
        unsigned(v.bytes[ledge + 12]) | (unsigned(v.bytes[ledge + 13]) << 8);
    if (!nt || nt > 8192)
      throw std::runtime_error("IVP triangle count invalid");
    if (ledgeSize < 16 + nt * 16)
      throw std::runtime_error("IVP ledge size invalid");
    span(ledge, ledgeSize);
    span(ledge + 16, nt * 16);
    const auto points = relative(ledge, ledge, 16);
    ++result.hulls;
    result.triangles += nt;
    if (result.triangles > 1000000)
      throw std::runtime_error("IVP triangle budget exceeded");
    for (std::size_t t = 0; t < nt; ++t) {
      const auto tri = ledge + 16 + t * 16;
      const auto word = v.u(tri);
      if ((word & 4095) != t)
        throw std::runtime_error("IVP triangle ordinal invalid");
      std::array<std::array<float, 3>, 3> triangle{};
      for (std::size_t e = 0; e < 3; ++e) {
        const auto edge = tri + 4 + e * 4;
        const auto value = v.u(edge);
        const auto index = std::size_t(value & 65535);
        auto point = points + index * 16;
        span(point, 16);
        for (std::size_t f = 0; f < 12; f += 4) {
          v.finite(point + f);
          auto coordinate = v.u(point + f);
          std::memcpy(&triangle[e][f / 4], &coordinate, 4);
        }
        // Opposite edge offset is signed 15-bit in 4-byte units.
        auto raw = (value >> 16) & 32767;
        auto displacement =
            raw < 16384 ? std::int64_t(raw) : std::int64_t(raw) - 32768;
        auto target = std::int64_t(edge) + displacement * 4;
        if (target < std::int64_t(ledge + 16) ||
            target >= std::int64_t(ledge + 16 + nt * 16) ||
            ((target - std::int64_t(ledge + 16)) % 16) == 0)
          throw std::runtime_error("IVP opposite edge target invalid");
        auto opposite = v.u(std::size_t(target));
        auto backRaw = (opposite >> 16) & 32767;
        auto back = backRaw < 16384 ? std::int64_t(backRaw)
                                    : std::int64_t(backRaw) - 32768;
        if (target + back * 4 != std::int64_t(edge))
          throw std::runtime_error("IVP opposite edge not reciprocal");
        const auto oppositeEdge = std::size_t(target);
        const auto oppositeTri =
            ledge + 16 + ((oppositeEdge - ledge - 16) / 16) * 16;
        const auto oppositeSlot = (oppositeEdge - oppositeTri - 4) / 4;
        const auto nextOpposite =
            v.u(oppositeTri + 4 + ((oppositeSlot + 1) % 3) * 4) & 65535;
        const auto nextIndex = v.u(tri + 4 + ((e + 1) % 3) * 4) & 65535;
        if ((opposite & 65535) != nextIndex || nextOpposite != index)
          throw std::runtime_error("IVP opposite edge endpoints mismatch");
        ++result.pointReferences;
      }
      if (emit)
        emit(result.hulls - 1, triangle);
    }
  }
  return result;
}
} // namespace model_toolchain
