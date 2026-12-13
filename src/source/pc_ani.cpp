#include "model_toolchain/pc_ani.h"
#include "model_toolchain/binary.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <stdexcept>
namespace model_toolchain {
namespace {
void need(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Table {
  const std::vector<std::uint8_t> &mdl;
  const std::vector<std::uint8_t> &ani;
  std::size_t count, base;
  Table(const std::vector<std::uint8_t> &m, const std::vector<std::uint8_t> &a)
      : mdl(m), ani(a), count(read_u32(m, 352)), base(read_u32(m, 356)) {
    need(m.size() <= 64 * 1024 * 1024 && a.size() <= 64 * 1024 * 1024,
         "PC ANI input budget exceeded");
    need(read_u32(m, 0) == 0x54534449 && read_u32(m, 4) == 48 &&
             read_u32(m, 76) == m.size(),
         "PC ANI MDL profile differs");
    need(count >= 2 && count <= 4096 && base <= m.size() &&
             count * 8 <= m.size() - base,
         "PC ANI block table invalid");
    need(read_u32(m, base) == 0 && read_u32(m, base + 4) == 0,
         "PC ANI reserved block invalid");
    std::size_t previous = 0;
    for (std::size_t i = 1; i < count; ++i) {
      auto first = read_u32(m, base + i * 8),
           end = read_u32(m, base + i * 8 + 4);
      need(first >= previous && first < end && end <= a.size(),
           "PC ANI block span invalid");
      previous = end;
    }
  }
  PcAniReference resolve(std::size_t owner, std::uint32_t block,
                         std::uint32_t index) const {
    need(block < count && index < 0x80000000u, "PC ANI reference invalid");
    std::size_t first, end;
    if (block) {
      auto at = base + block * 8;
      first = read_u32(mdl, at);
      end = read_u32(mdl, at + 4);
    } else {
      first = owner;
      end = mdl.size();
    }
    need(first <= end && index <= end - first && end - first - index >= 4,
         "PC ANI record outside block");
    return {block != 0, first + index, end};
  }
};
void chain(const std::vector<std::uint8_t> &data, PcAniReference ref,
           std::size_t bones, bool delta, std::size_t &work) {
  auto span = [&](std::size_t at, std::size_t n) {
    need(at >= ref.first && at <= ref.end && n <= ref.end - at,
         "PC ANI chain outside block");
  };
  auto h = [&](std::size_t at) {
    span(at, 2);
    return unsigned(data[at]) | (unsigned(data[at + 1]) << 8);
  };
  std::set<unsigned> seen;
  auto at = ref.first;
  for (;;) {
    need(++work <= 1000000, "PC ANI chain work budget exceeded");
    span(at, 4);
    auto bone = data[at], flags = data[at + 1];
    auto next = h(at + 2);
    if (bone == 255) {
      need(flags == 0 && next == 0 && seen.empty(), "PC ANI sentinel invalid");
      return;
    }
    need(bool(flags & 16) == delta, "PC ANI delta flag mismatch");
    need(bone < bones && seen.insert(bone).second && !(flags & ~63u),
         "PC ANI bone record invalid");
    need(!((flags & 2) && (flags & 32)) && !((flags & 4) && (flags & 1)) &&
             !((flags & 8) && (flags & 34)),
         "PC ANI encoding conflict");
    // Mixed raw/compressed payloads are not part of this explicit profile.
    need(!((flags & 12) && (flags & 35)),
         "PC ANI mixed encoding outside profile");
    auto fixed = at + 4 +
                 std::max(((flags & 2) ? 6u : 0u) + ((flags & 32) ? 8u : 0u) +
                              ((flags & 1) ? 6u : 0u),
                          ((flags & 8) ? 6u : 0u) + ((flags & 4) ? 6u : 0u));
    span(at, fixed - at);
    auto pointer = at + 4;
    for (auto mask : {8u, 4u}) {
      if (!(flags & mask))
        continue;
      for (unsigned axis = 0; axis < 3; ++axis) {
        auto offset = h(pointer + axis * 2);
        need(offset < 32768, "PC ANI negative channel offset");
        if (offset) {
          auto channel = pointer + offset;
          need(channel >= fixed, "PC ANI channel overlaps pointers");
          span(channel, 2);
          auto valid = data[channel], total = data[channel + 1];
          need(valid > 0 && valid <= total, "PC ANI RLE header invalid");
          span(channel + 2, valid * 2);
        }
      }
      pointer += 6;
    }
    if (!next)
      return;
    need(next < 32768 && next >= fixed - at, "PC ANI next offset invalid");
    at = checked_add(at, next);
  }
}
} // namespace
PcAniReference resolve_pc_ani_reference(const std::vector<std::uint8_t> &mdl,
                                        const std::vector<std::uint8_t> &ani,
                                        std::size_t owner, std::uint32_t block,
                                        std::uint32_t index) {
  return Table(mdl, ani).resolve(owner, block, index);
}
PcAniCheck check_pc_ani(const std::vector<std::uint8_t> &mdl,
                        const std::vector<std::uint8_t> &ani) {
  Table table(mdl, ani);
  PcAniCheck result;
  result.blocks = table.count - 1;
  auto bones = read_u32(mdl, 156), count = read_u32(mdl, 180),
       base = read_u32(mdl, 184);
  need(bones > 0 && bones <= 128 && count <= 4096 && base <= mdl.size() &&
           count * 100 <= mdl.size() - base,
       "PC ANI descriptor table invalid");
  std::size_t refs = 0, work = 0;
  auto reference = [&](std::size_t owner, std::uint32_t block,
                       std::uint32_t index) {
    need(++refs <= 100000, "PC ANI reference budget exceeded");
    auto ref = table.resolve(owner, block, index);
    chain(ref.external ? ani : mdl, ref, bones,
          (read_u32(mdl, owner + 12) & 4) != 0, work);
    if (ref.external)
      ++result.externalReferences;
    else
      ++result.localReferences;
  };
  for (std::size_t i = 0; i < count; ++i) {
    auto at = base + i * 100;
    auto fpsBits = read_u32(mdl, at + 8);
    float fps;
    std::memcpy(&fps, &fpsBits, 4);
    need(std::isfinite(fps) && fps > 0, "PC ANI fps invalid");
    auto frames = read_u32(mdl, at + 16), sf = read_u32(mdl, at + 84);
    need(frames > 0 && frames <= 1000000 && sf <= 1000000,
         "PC ANI frame budget invalid");
    if (!sf) {
      reference(at, read_u32(mdl, at + 52), read_u32(mdl, at + 56));
      continue;
    }
    auto offset = read_u32(mdl, at + 80);
    need(offset < 0x80000000u, "PC ANI section offset invalid");
    auto start = checked_add(at, offset);
    auto sections = frames / sf + 2;
    need(sections <= 100000 && start <= mdl.size() &&
             sections * 8 <= mdl.size() - start,
         "PC ANI section span invalid");
    auto last = frames > sf ? frames - 2 : frames - 1;
    for (std::size_t s = 0; s <= last / sf; ++s)
      reference(at, read_u32(mdl, start + s * 8),
                read_u32(mdl, start + s * 8 + 4));
    if (frames > sf) {
      auto s = frames / sf + 1;
      reference(at, read_u32(mdl, start + s * 8),
                read_u32(mdl, start + s * 8 + 4));
    }
  }
  return result;
}
} // namespace model_toolchain
