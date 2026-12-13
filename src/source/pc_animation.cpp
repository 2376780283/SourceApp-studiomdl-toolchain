#include "model_toolchain/pc_animation.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/pc_ani.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
namespace model_toolchain {
namespace {
void need(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Input {
  const std::vector<std::uint8_t> &data;
  std::size_t first = 0, end = data.size();
  void span(std::size_t at, std::size_t n) const {
    need(at >= first && at <= end && n <= end - at,
         "PC animation span outside input");
  }
  unsigned byte(std::size_t at) const {
    span(at, 1);
    return data[at];
  }
  unsigned halfword(std::size_t at) const {
    return byte(at) | (byte(checked_add(at, 1)) << 8);
  }
  std::uint32_t u(std::size_t at) const {
    span(at, 4);
    return read_u32(data, at);
  }
  std::size_t count(std::size_t at, std::size_t max) const {
    auto v = u(at);
    need(v <= max, "PC animation count outside budget");
    return v;
  }
  int signedHalfword(std::size_t at) const {
    auto v = halfword(at);
    return v >= 32768 ? int(v) - 65536 : int(v);
  }
  std::size_t relative(std::size_t at, std::size_t field) const {
    auto raw = u(field);
    auto offset = raw >= 0x80000000u ? std::int64_t(raw) - 0x100000000ll
                                     : std::int64_t(raw);
    auto target = std::int64_t(at) + offset;
    need(target >= std::int64_t(first) &&
             std::uint64_t(target) <= std::uint64_t(end),
         "PC animation relative outside input");
    return std::size_t(target);
  }
  double half(std::size_t at) const {
    auto bits = halfword(at);
    auto e = (bits >> 10) & 31, m = bits & 1023;
    need(e != 31, "PC animation nonfinite half");
    double value = e ? std::ldexp(double(1024 + m), int(e) - 25)
                     : std::ldexp(double(m), -24);
    return bits & 32768 ? -value : value;
  }
};
std::string animationName(const Input &md, std::size_t at) {
  auto pointer = md.relative(at, at + 4);
  std::string name;
  for (std::size_t i = 0; i <= 1024; ++i) {
    auto c = md.byte(pointer + i);
    if (!c)
      return name;
    need(c >= 32 && c <= 126, "PC animation name outside ASCII profile");
    name += char(c);
  }
  throw std::runtime_error("PC animation name budget exceeded");
}
std::string jsonString(const std::string &value) {
  std::string result = "\"";
  for (auto c : value) {
    if (c == '\\' || c == '\"')
      result += '\\';
    result += c;
  }
  return result + '\"';
}
std::array<double, 3> rotation(const Input &md, std::size_t at, bool wide) {
  double x, y, z;
  bool negative;
  if (wide) {
    auto bits = std::uint64_t(md.u(at)) | (std::uint64_t(md.u(at + 4)) << 32);
    x = (double(bits & 0x1fffff) - 1048576) / 1048576.5;
    y = (double((bits >> 21) & 0x1fffff) - 1048576) / 1048576.5;
    z = (double((bits >> 42) & 0x1fffff) - 1048576) / 1048576.5;
    negative = bits >> 63;
  } else {
    x = (double(md.halfword(at)) - 32768) / 32768;
    y = (double(md.halfword(at + 2)) - 32768) / 32768;
    auto bits = md.halfword(at + 4);
    z = (double(bits & 32767) - 16384) / 16384;
    negative = bits >> 15;
  }
  auto rest = 1 - x * x - y * y - z * z;
  need(rest >= -0.0001, "PC raw quaternion invalid");
  double w = std::sqrt(std::max(0.0, rest)) * (negative ? -1 : 1);
  auto norm = std::sqrt(x * x + y * y + z * z + w * w);
  x /= norm;
  y /= norm;
  z /= norm;
  w /= norm;
  auto sinp = 2 * (w * y - z * x);
  double rx, ry, rz;
  // Only snap at double roundoff: near-singular raw quaternions still
  // carry orientation that would be lost by the former 1e-10 cutoff.
  if (std::abs(sinp) > 1 - 1e-15) {
    rx = 0;
    ry = std::copysign(std::acos(-1.0) / 2, sinp);
    rz = std::atan2(2 * (w * z - x * y), 1 - 2 * (x * x + z * z));
  } else {
    rx = std::atan2(2 * (w * x + y * z), 1 - 2 * (x * x + y * y));
    ry = std::asin(std::clamp(sinp, -1.0, 1.0));
    rz = std::atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z));
  }
  auto sx = std::sin(rx / 2), cx = std::cos(rx / 2), sy = std::sin(ry / 2),
       cy = std::cos(ry / 2), sz = std::sin(rz / 2), cz = std::cos(rz / 2);
  auto dot =
      x * (sx * cy * cz - cx * sy * sz) + y * (cx * sy * cz + sx * cy * sz) +
      z * (cx * cy * sz - sx * sy * cz) + w * (cx * cy * cz + sx * sy * sz);
  need(std::abs(std::abs(dot) - 1) <= 1e-8,
       "PC raw quaternion Euler reconstruction differs");
  return {rx, ry, rz};
}
struct Channels {
  std::map<std::tuple<const void *, std::size_t, std::size_t, std::size_t,
                      std::size_t>,
           std::vector<int>>
      cache;
  std::size_t samples = 0;
  const std::vector<int> &get(const Input &md, std::size_t pointer,
                              std::size_t frames) {
    auto key = std::make_tuple(static_cast<const void *>(&md.data), md.first,
                               md.end, pointer, frames);
    auto found = cache.find(key);
    if (found != cache.end())
      return found->second;
    need(frames <= 1000000 - samples, "PC channel sample budget exceeded");
    samples += frames;
    std::vector<int> values;
    values.reserve(frames);
    if (!pointer)
      values.resize(frames, 0);
    while (values.size() < frames) {
      auto valid = md.byte(pointer), total = md.byte(pointer + 1);
      need(valid > 0 && valid <= total, "PC animation RLE run invalid");
      md.span(pointer + 2, valid * 2);
      for (std::size_t i = 0; i < total && values.size() < frames; ++i) {
        auto bits =
            md.halfword(pointer + 2 + std::min(i, std::size_t(valid - 1)) * 2);
        values.push_back(bits >= 32768 ? int(bits) - 65536 : int(bits));
      }
      pointer = checked_add(pointer, 2 + valid * 2);
    }
    return cache.emplace(key, std::move(values)).first->second;
  }
};
double f32value(const Input &md, std::size_t at) {
  auto bits = md.u(at);
  float value;
  std::memcpy(&value, &bits, 4);
  need(std::isfinite(value), "PC channel nonfinite base or scale");
  return value;
}
bool sample(const Input &md, const Input &metadata, std::size_t record,
            bool delta, const SmdDocument &bind,
            std::vector<SmdDocument::Pose> &poses, std::size_t frame,
            std::size_t frames, Channels &channels) {
  poses = bind.skeleton.at(0).poses;
  const auto pi = std::acos(-1.0);
  for (auto &p : poses) {
    if (delta)
      p = {p.bone, 0, 0, 0, 0, 0, 0};
    else if (bind.bones[p.bone].parent == -1) {
      auto x = p.x;
      p.x = p.y;
      p.y = -x;
      p.rz -= pi / 2;
    }
  }
  std::set<unsigned> seen;
  for (;;) {
    auto bone = md.byte(record), flags = md.byte(record + 1),
         next = md.halfword(record + 2);
    if (bone == 255) {
      need(flags == 0 && next == 0 && seen.empty(),
           "PC animation sentinel invalid");
      break;
    }
    need(bone < poses.size() && seen.insert(bone).second,
         "PC animation bone chain invalid");
    need(bool(flags & 16) == delta, "PC animation delta flag mismatch");
    need(next < 32768, "PC negative animation record offset");
    if ((flags & ~0x3fu) || ((flags & 2) && (flags & 32)) ||
        ((flags & 12) && (flags & 35)))
      return false;
    auto end = record + 4;
    auto &p = poses[bone];
    bool root = bind.bones[bone].parent == -1 && !delta;
    if (flags & 12) {
      need(frame < frames, "PC channel frame invalid");
      auto bonebase = metadata.count(160, metadata.data.size()) + bone * 216;
      const auto tablesEnd =
          end + ((flags & 8) ? 6 : 0) + ((flags & 4) ? 6 : 0);
      md.span(end, tablesEnd - end);
      for (auto mask : {8u, 4u}) {
        if (!(flags & mask))
          continue;
        std::array<double, 3> values{};
        for (unsigned axis = 0; axis < 3; ++axis) {
          auto offset = md.halfword(end + axis * 2);
          need(offset < 32768, "PC negative channel offset");
          need(!offset || offset >= tablesEnd - end,
               "PC channel overlaps pointer table");
          const auto &decoded =
              channels.get(md, offset ? checked_add(end, offset) : 0, frames);
          auto scale =
              f32value(metadata, bonebase + (mask == 8 ? 84 : 72) + axis * 4);
          auto base =
              delta ? 0
                    : f32value(metadata,
                               bonebase + (mask == 8 ? 60 : 32) + axis * 4);
          volatile float product = static_cast<float>(decoded[frame] * scale);
          float value = static_cast<float>(base + product);
          need(std::isfinite(value), "PC compressed animation overflow");
          values[axis] = value;
        }
        if (mask == 8) {
          p.rx = values[0];
          p.ry = values[1];
          p.rz = values[2] - (root ? pi / 2 : 0);
        } else {
          p.x = root ? values[1] : values[0];
          p.y = root ? -values[0] : values[1];
          p.z = values[2];
        }
        end += 6;
      }
    }
    if (flags & 34) {
      auto r = rotation(md, end, flags & 32);
      p.rx = r[0];
      p.ry = r[1];
      p.rz = r[2] - (root ? pi / 2 : 0);
      end += flags & 32 ? 8 : 6;
    }
    if (flags & 1) {
      double x = md.half(end), y = md.half(end + 2), z = md.half(end + 4);
      p.x = root ? y : x;
      p.y = root ? -x : y;
      p.z = z;
      end += 6;
    }
    need(!next || next >= end - record, "PC animation records overlap");
    if (!next)
      break;
    record = checked_add(record, next);
  }
  return true;
}
} // namespace
PcAnimationSamples
recover_pc_raw_animations(const std::vector<std::uint8_t> &mdl,
                          const SmdDocument &bind,
                          const std::vector<std::uint8_t> *ani) {
  Input md{mdl};
  need(!bind.bones.empty() && bind.bones.size() <= 128 &&
           bind.skeleton.size() == 1 &&
           bind.skeleton[0].poses.size() == bind.bones.size(),
       "PC animation bind invalid");
  for (std::size_t i = 0; i < bind.bones.size(); ++i) {
    need(bind.bones[i].id == static_cast<int>(i) &&
             bind.skeleton[0].poses[i].bone == static_cast<int>(i) &&
             bind.bones[i].parent >= -1 &&
             bind.bones[i].parent < static_cast<int>(i),
         "PC animation bind indexing invalid");
  }
  auto count = md.count(180, 4096), base = md.count(184, mdl.size());
  md.span(base, checked_multiply(count, 100));
  PcAnimationSamples result;
  std::ostringstream report;
  report.imbue(std::locale::classic());
  report << std::setprecision(9) << '[';
  std::size_t work = 0, bytes = 0, sectionWork = 0, metadataWork = 0;
  Channels channels;
  for (std::size_t i = 0; i < count; ++i) {
    auto at = base + i * 100;
    const auto name = animationName(md, at);
    auto fpsBits = md.u(at + 8);
    float fps;
    std::memcpy(&fps, &fpsBits, sizeof(fps));
    need(std::isfinite(fps) && fps > 0, "PC animation fps invalid");
    auto flags = md.u(at + 12);
    auto frames = md.count(at + 16, 1000000);
    need(frames > 0, "PC animation has no frames");
    auto block = md.u(at + 52), index = md.u(at + 56);
    auto movementCount = md.count(at + 20, 1000000);
    auto movementIndex = md.u(at + 24);
    auto hierarchyCount = md.count(at + 72, 1000000);
    auto hierarchyIndex = md.u(at + 76);
    metadataWork =
        checked_add(metadataWork, checked_add(movementCount, hierarchyCount));
    need(metadataWork <= 1000000, "PC animation metadata work budget exceeded");
    auto sf = md.count(at + 84, 1000000);
    auto zeroFrameSpan = md.signedHalfword(at + 88);
    auto zeroFrameCount = md.signedHalfword(at + 90);
    need(zeroFrameSpan >= 0 && zeroFrameCount >= 0,
         "PC animation zeroframe metadata invalid");
    auto zeroFrameIndex = md.u(at + 92);
    if (movementCount) {
      auto movement = md.relative(at, at + 24);
      md.span(movement, checked_multiply(movementCount, 44));
      for (std::size_t j = 0; j < movementCount; ++j) {
        auto row = movement + j * 44;
        for (auto field : {8u, 12u, 16u, 20u, 24u, 28u, 32u, 36u, 40u})
          need(std::isfinite(f32value(md, row + field)),
               "PC animation movement nonfinite");
      }
    }
    if (hierarchyCount) {
      auto hierarchy = md.relative(at, at + 76);
      md.span(hierarchy, checked_multiply(hierarchyCount, 48));
      for (std::size_t j = 0; j < hierarchyCount; ++j) {
        auto row = hierarchy + j * 48;
        auto bone = md.u(row), parent = md.u(row + 4);
        need(bone < bind.bones.size() &&
                 (parent == 0xffffffffu || parent < bind.bones.size()),
             "PC animation hierarchy bone invalid");
        for (auto field : {8u, 12u, 16u, 20u})
          need(std::isfinite(f32value(md, row + field)),
               "PC animation hierarchy nonfinite");
      }
    }
    if (zeroFrameCount) {
      need(zeroFrameIndex != 0 && (zeroFrameCount == 1 || zeroFrameSpan > 0),
           "PC animation zeroframe reference invalid");
      auto zeroFrame = md.relative(at, at + 92);
      std::size_t perBone = 0;
      for (std::size_t bone = 0; bone < bind.bones.size(); ++bone) {
        auto flags = md.u(md.count(160, mdl.size()) + bone * 216 + 160);
        if (flags & 0x00200000u)
          perBone = checked_add(perBone, checked_multiply(6, zeroFrameCount));
        if (flags & 0x00400000u)
          perBone = checked_add(perBone, checked_multiply(8, zeroFrameCount));
      }
      md.span(zeroFrame, perBone);
    }
    auto ik = md.count(at + 60, 128);
    bool delta = (flags & 4) != 0;
    std::string reason;
    bool supported = true;
    if (flags & ~5u)
      reason = "unsupported descriptor flags";
    else if (block && !ani)
      reason = "external ANI dependency unresolved";
    else if (!block && !index && !sf)
      reason = "missing local records";
    else if (frames > 5000)
      reason = "frame count outside sampling profile";
    for (auto offset : {20u, 24u, 72u, 76u})
      if (md.u(at + offset))
        reason = "movement or hierarchy not recovered";
    std::size_t sections = 0;
    if (sf) {
      sections = frames / sf + 2;
      sectionWork += sections;
      need(sectionWork <= 100000, "PC animation section budget exceeded");
      auto table = md.relative(at, at + 80);
      md.span(table, checked_multiply(sections, 8));
    }
    if (reason.empty()) {
      work += checked_multiply(frames, bind.bones.size());
      need(work <= 1000000, "PC animation pose budget exceeded");
      std::ostringstream text;
      text.imbue(std::locale::classic());
      text << std::setprecision(17) << "version 1\nnodes\n";
      for (auto &b : bind.bones)
        text << b.id << " \"" << b.name << "\" " << b.parent << '\n';
      text << "end\nskeleton\n";
      for (std::size_t frame = 0; frame < frames; ++frame) {
        std::size_t record = 0, channelFrame = frame, channelFrames = frames;
        auto selectedBlock = block, selectedIndex = index;
        Input records{mdl};
        if (sf) {
          auto section =
              frames > sf && frame == frames - 1 ? frames / sf + 1 : frame / sf;
          need(section < sections, "PC animation section invalid");
          auto entry = md.relative(at, at + 80) + section * 8;
          selectedBlock = md.u(entry);
          selectedIndex = md.u(entry + 4);
          if ((selectedBlock && !ani) || (!selectedBlock && !selectedIndex)) {
            supported = false;
            reason = "external or missing section";
            break;
          }
          if (!selectedBlock)
            record = md.relative(at, entry + 4);
          const bool last = frames > sf && frame == frames - 1;
          channelFrame = last ? 0 : frame % sf;
          channelFrames =
              last
                  ? 1
                  : std::min(sf, frames - section * sf - (frames > sf ? 1 : 0));
        } else if (!selectedBlock)
          record = md.relative(at, at + 56);
        std::vector<SmdDocument::Pose> poses;
        if (selectedBlock) {
          auto ref = resolve_pc_ani_reference(mdl, *ani, at, selectedBlock,
                                              selectedIndex);
          Input external{*ani, ref.first, ref.end};
          record = ref.first;
          if (!sample(external, md, record, delta, bind, poses, channelFrame,
                      channelFrames, channels)) {
            supported = false;
            reason = "conflicting or unknown bone encoding not recovered";
            break;
          }
        } else if (!sample(records, md, record, delta, bind, poses,
                           channelFrame, channelFrames, channels)) {
          supported = false;
          reason = "conflicting or unknown bone encoding not recovered";
          break;
        }
        text << "time " << frame << '\n';
        for (auto &p : poses)
          text << p.bone << ' ' << p.x << ' ' << p.y << ' ' << p.z << ' '
               << p.rx << ' ' << p.ry << ' ' << p.rz << '\n';
        need(text.tellp() >= 0 &&
                 std::uint64_t(text.tellp()) <= 32 * 1024 * 1024 - bytes,
             "PC animation text budget exceeded");
      }
      if (supported) {
        text << "end\n";
        auto output = text.str();
        bytes += output.size();
        need(bytes <= 32 * 1024 * 1024, "PC animation text budget exceeded");
        result.files.push_back(
            {"animation_" + std::to_string(i) + ".smd", std::move(output)});
      }
    }
    bool decoded = reason.empty() && supported;
    if (i)
      report << ',';
    report << "\n {\"index\":" << i << ",\"name\":" << jsonString(name)
           << ",\"fps\":" << fps << ",\"flags\":" << flags
           << ",\"frames\":" << frames
           << ",\"decoded\":" << (decoded ? "true" : "false")
           << ",\"delta\":" << (delta ? "true" : "false")
           << ",\"looping\":" << ((flags & 1) ? "true" : "false")
           << ",\"omittedIKRules\":" << ik
           << ",\"movementCount\":" << movementCount
           << ",\"movementIndex\":" << movementIndex
           << ",\"localHierarchyCount\":" << hierarchyCount
           << ",\"localHierarchyIndex\":" << hierarchyIndex
           << ",\"zeroframeSpan\":" << zeroFrameSpan
           << ",\"zeroframeCount\":" << zeroFrameCount
           << ",\"zeroframeIndex\":" << zeroFrameIndex
           << ",\"omittedZeroframeFallback\":"
           << ((zeroFrameSpan || zeroFrameCount) ? "true" : "false")
           << ",\"recoveredSequenceSemantics\":false,\"coordinateSpace\":\""
           << (delta ? "engine local delta" : "PC source local")
           << "\",\"diagnostic\":\"" << reason << '"';
    report << ",\"sampledFrames\":" << (decoded ? frames : 0);
    if (decoded)
      report << ",\"file\":\"animation_" << i << ".smd\"";
    report << '}';
  }
  report << "\n ]";
  result.reportJson = report.str();
  return result;
}
} // namespace model_toolchain
