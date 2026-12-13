#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>
namespace model_toolchain {
struct VvdSummary {
  std::array<std::size_t, 8> counts{};
  std::size_t lods = 0;
};
template <class View> VvdSummary inspect_vvd(const View &v, unsigned checksum) {
  v.span(0, 64);
  if (v.u(0) != 0x56534449 || v.u(4) != 4 || v.u(8) != checksum)
    throw std::runtime_error("VVD header/checksum mismatch");
  VvdSummary result;
  result.lods = v.count(12, 8);
  if (!result.lods)
    throw std::runtime_error("VVD no LOD");
  for (std::size_t l = 0; l < 8; ++l) {
    result.counts[l] = v.count(16 + l * 4);
    if (l && result.counts[l] > result.counts[l - 1])
      throw std::runtime_error("VVD nonmonotonic LOD counts");
  }
  const std::size_t nv = result.counts[0], nf = v.count(48, 100000),
                    table = v.u(52), vertices = v.u(56), tangents = v.u(60);
  if (vertices < 64 || vertices + nv * 48 > tangents)
    throw std::runtime_error("VVD vertex/tangent layout invalid");
  v.span(vertices, nv * 48);
  v.span(tangents, nv * 16);
  std::array<std::size_t, 8> reconstructed{};
  if (nf) {
    v.span(table, nf * 12);
    if (table < 64 || table + nf * 12 > vertices)
      throw std::runtime_error("VVD fixup table layout invalid");
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    for (std::size_t i = 0; i < nf; ++i) {
      auto at = table + i * 12, level = v.count(at, 7), first = v.count(at + 4),
           count = v.count(at + 8);
      if (level >= result.lods || !count || first > nv || count > nv - first)
        throw std::runtime_error("VVD fixup range invalid");
      ranges.emplace_back(first, first + count);
      for (std::size_t l = 0; l <= level; ++l)
        reconstructed[l] += count;
    }
    std::sort(ranges.begin(), ranges.end());
    std::size_t end = 0;
    for (auto range : ranges) {
      if (range.first != end)
        throw std::runtime_error("VVD fixup overlap/gap");
      end = range.second;
    }
    if (end != nv)
      throw std::runtime_error("VVD fixup incomplete coverage");
    for (std::size_t l = 0; l < result.lods; ++l)
      if (reconstructed[l] != result.counts[l])
        throw std::runtime_error("VVD fixup LOD count mismatch");
  }
  for (std::size_t i = 0; i < nv; ++i) {
    const auto at = vertices + i * 48;
    auto weights = v.bytes[at + 15];
    if (weights < 1 || weights > 3)
      throw std::runtime_error("VVD weight count invalid");
    double sum = 0;
    for (std::size_t j = 0; j < 3; ++j) {
      v.finite(at + j * 4);
      auto bits = v.u(at + j * 4);
      float value;
      std::memcpy(&value, &bits, 4);
      if (value < -1e-6 || value > 1 + 1e-6)
        throw std::runtime_error("VVD weight invalid");
      if (j < weights)
        sum += value;
    }
    if (std::abs(sum - 1) > 1e-4)
      throw std::runtime_error("VVD weight sum invalid");
    for (std::size_t field = 16; field < 48; field += 4)
      v.finite(at + field);
    for (std::size_t field = 0; field < 16; field += 4)
      v.finite(tangents + i * 16 + field);
  }
  return result;
}
} // namespace model_toolchain
