#include "model_toolchain/binary.h"
#include "model_toolchain/pc_animation.h"
#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace model_toolchain;
void expect(bool ok) {
  if (!ok)
    throw std::runtime_error("PC raw sample contract failed");
}
int main() {
  try {
    BinaryWriter w(2048);
    w.reserve(1024);
    w.patch_u32(180, 1);
    w.patch_u32(184, 400);
    w.patch_u32(404, 500); // descriptor-relative name at 900
    w.patch_u8(900, 'a');
    w.patch_u8(901, '"');
    w.patch_u8(902, '\\');
    w.patch_u32(408, 0x41f00000); // 30 fps
    w.patch_u32(416, 3);
    w.patch_u32(456, 200);
    w.patch_u32(480, 100);
    w.patch_u32(484, 1);
    // Three frames: sections 0, 1 and special final section 4. Section 2
    // absent.
    for (auto section : {0u, 1u, 4u}) {
      w.patch_u32(500 + section * 8 + 4, 200 + section * 16);
      auto at = 600 + section * 16;
      w.patch_u8(at, 0);
      w.patch_u8(at + 1, 1);
      w.patch_u8(at + 4, 0);
      w.patch_u8(at + 5, 0x3c + section);
    }
    SmdDocument bind;
    bind.bones = {{0, "root", -1}, {1, "child", 0}};
    bind.skeleton = {{0, {{0, 0, 0, 0, 0, 0, 0}, {1, 2, 3, 4, 0, 0, 0}}}};
    auto r = recover_pc_raw_animations(w.bytes(), bind);
    expect(r.files.size() == 1);
    expect(r.reportJson.find("\"fps\":30") != std::string::npos);
    expect(r.reportJson.find("a\\\"\\\\") != std::string::npos);
    expect(r.files[0].text.find("time 2\n") != std::string::npos);
    // Delta default child is identity, absolute root coordinate correction
    // absent.
    w.patch_u32(412, 4);
    for (auto section : {0u, 1u, 4u})
      w.patch_u8(601 + section * 16, 17);
    r = recover_pc_raw_animations(w.bytes(), bind);
    expect(r.files.size() == 1);
    expect(r.files[0].text.find("1 0 0 0 0 0 0\n") != std::string::npos);
    w.patch_u8(601, 1);
    bool rejected = false;
    try {
      recover_pc_raw_animations(w.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    w.patch_u8(601, 17);
    // Conflicting raw/compressed flags publish no partial SMD.
    w.patch_u8(601, 21);
    r = recover_pc_raw_animations(w.bytes(), bind);
    expect(r.files.empty());
    expect(r.reportJson.find("conflicting or unknown") != std::string::npos);
    // Overlap and nonfinite half are malformed, not merely unsupported.
    w.patch_u8(601, 17);
    w.patch_u8(602, 4);
    rejected = false;
    try {
      recover_pc_raw_animations(w.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    w.patch_u8(602, 0);
    w.patch_u8(605, 0x7c);
    rejected = false;
    try {
      recover_pc_raw_animations(w.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    // Bounded descriptor strings and malformed fps fail before sample export.
    auto invalid = w.bytes();
    invalid[903] = 1;
    rejected = false;
    try {
      recover_pc_raw_animations(invalid, bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    // Integer-frame RLE: consecutive 1/1 runs advance instead of repeating.
    BinaryWriter c(2048);
    c.reserve(1024);
    c.patch_u32(160, 64);
    c.patch_u32(180, 1);
    c.patch_u32(184, 400);
    c.patch_u32(408, 0x41f00000);
    c.patch_u32(412, 4);
    c.patch_u32(416, 3);
    c.patch_u32(456, 200);
    c.patch_u32(136, 0x3f000000); // position X scale = 0.5
    c.patch_u32(148, 0x3e800000); // rotation X scale = 0.25
    c.patch_u32(96, 0x41200000);  // absolute position X = 10
    c.patch_u32(184, 400); // preserve anim table (bone scales Y/Z unused)
    c.patch_u8(601, 20);
    c.patch_u8(604, 6);
    for (unsigned i = 0; i < 3; ++i) {
      c.patch_u8(610 + i * 4, 1);
      c.patch_u8(611 + i * 4, 1);
      c.patch_u8(612 + i * 4, i + 1);
    }
    r = recover_pc_raw_animations(c.bytes(), bind);
    expect(r.files.size() == 1);
    expect(r.files[0].text.find("time 2\n0 1.5 0 0 0 0 0\n") !=
           std::string::npos);
    // Rotation and position tables coexist, with independent channel origins.
    for (unsigned at = 604; at < 616; ++at)
      c.patch_u8(at, 0);
    c.patch_u8(601, 28);
    c.patch_u32(184, 400);
    c.patch_u8(604, 26); // rotation X channel at 630
    c.patch_u8(610, 40); // position X channel at 650
    for (auto at : {630u, 650u}) {
      c.patch_u8(at, 1);
      c.patch_u8(at + 1, 3);
      c.patch_u8(at + 2, 2);
    }
    r = recover_pc_raw_animations(c.bytes(), bind);
    expect(r.files.size() == 1);
    expect(r.files[0].text.find("time 2\n0 1 0 0 0.5 0 0\n") !=
           std::string::npos);
    // A rotation channel may not point into the position pointer table.
    c.patch_u8(604, 6);
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    c.patch_u8(604, 26);
    auto badBind = bind;
    badBind.skeleton[0].poses[0].bone = 999;
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), badBind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    c.patch_u32(412, 0);
    c.patch_u8(601, 12);
    r = recover_pc_raw_animations(c.bytes(), bind);
    expect(r.files[0].text.find("time 2\n0 0 -11 0 0.5 0 ") !=
           std::string::npos);
    c.patch_u32(412, 4);
    c.patch_u8(601, 28);
    // Dedicated final section has its own single-frame channel.
    c.patch_u32(480, 100);
    c.patch_u32(484, 1);
    for (auto section : {0u, 1u, 4u}) {
      c.patch_u32(504 + section * 8, 200 + section * 40);
      auto at = 600 + section * 40;
      c.patch_u8(at + 1, 20);
      c.patch_u8(at + 4, 6);
      c.patch_u8(at + 10, 1);
      c.patch_u8(at + 11, 1);
      c.patch_u8(at + 12, section + 2);
    }
    // Clear former rotation/position pointers in section 0.
    for (unsigned at = 605; at < 610; ++at)
      c.patch_u8(at, 0);
    r = recover_pc_raw_animations(c.bytes(), bind);
    expect(r.files.size() == 1);
    expect(r.files[0].text.find("time 2\n0 3 0 0 0 0 0\n") !=
           std::string::npos);
    c.patch_u32(412, 5); // looping is metadata, not a new sample encoding
    auto looping = recover_pc_raw_animations(c.bytes(), bind);
    expect(looping.files.size() == 1 &&
           looping.files[0].text == r.files[0].text);
    expect(looping.reportJson.find("\"looping\":true") != std::string::npos);
    c.patch_u32(412, 0x84); // unsupported format must not publish a file
    auto unsupported = recover_pc_raw_animations(c.bytes(), bind);
    expect(unsupported.files.empty());
    expect(unsupported.reportJson.find("\"sampledFrames\":0") !=
           std::string::npos);
    expect(unsupported.reportJson.find("unsupported descriptor flags") !=
           std::string::npos);
    c.patch_u32(412, 4);
    c.patch_u8(610, 0); // zero-valid run must fail, not loop
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    c.patch_u8(610, 1);
    c.patch_u8(611, 0); // total shorter than valid
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    c.patch_u8(611, 1);
    c.patch_u32(136, 0x7f800000); // nonfinite scale
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    c.patch_u32(136, 0x3f000000);
    c.patch_u8(604, 255);
    c.patch_u8(605, 255);
    rejected = false;
    try {
      recover_pc_raw_animations(c.bytes(), bind);
    } catch (const std::exception &) {
      rejected = true;
    }
    expect(rejected);
    // Independent matrix oracle for both raw rotation widths. Includes the
    // real Phoenix near-singular Quaternion64 and both signs of stored W.
    const std::array<std::array<unsigned, 3>, 5> narrow = {
        {{32768, 32768, 16384},
         {32768, 55938, 16384},
         {16384, 16384, 8192},
         {40000, 30000, 22000},
         {32768, 9598, 16384}}};
    for (bool wide : {false, true})
      for (bool negative : {false, true}) {
        for (std::size_t sample = 0; sample < narrow.size(); ++sample) {
          BinaryWriter raw(2048);
          raw.reserve(1024);
          raw.patch_u32(180, 1);
          raw.patch_u32(184, 400);
          raw.patch_u32(408, 0x41f00000);
          raw.patch_u32(412, 4);
          raw.patch_u32(416, 1);
          raw.patch_u32(456, 200);
          raw.patch_u8(600, 1); // child: isolate rotation from root transforms
          raw.patch_u8(601, 16 | (wide ? 32 : 2));
          std::array<double, 4> q{};
          std::uint64_t bits = 0;
          for (unsigned axis = 0; axis < 3; ++axis) {
            unsigned value = narrow[sample][axis];
            if (wide) {
              value = sample == 2 ? 524290 + axis
                                  : (axis == 2 ? value * 64 : value * 32);
              q[axis] = (double(value) - 1048576) / 1048576.5;
              bits |= std::uint64_t(value) << (axis * 21);
            } else {
              const double center = axis == 2 ? 16384 : 32768;
              q[axis] = (double(value) - center) / center;
              bits |= std::uint64_t(value) << (axis * 16);
            }
          }
          bits |= std::uint64_t(negative) << (wide ? 63 : 47);
          for (unsigned byte = 0; byte < (wide ? 8u : 6u); ++byte)
            raw.patch_u8(604 + byte,
                         static_cast<std::uint8_t>(bits >> (byte * 8)));
          q[3] = std::sqrt(1 - q[0] * q[0] - q[1] * q[1] - q[2] * q[2]) *
                 (negative ? -1 : 1);
          auto decoded = recover_pc_raw_animations(raw.bytes(), bind);
          expect(decoded.files.size() == 1);
          std::istringstream text(decoded.files[0].text);
          std::string line;
          bool poses = false;
          std::array<double, 3> e{};
          bool found = false;
          while (std::getline(text, line)) {
            if (line == "time 0") {
              poses = true;
              continue;
            }
            if (!poses || line == "end")
              continue;
            std::istringstream row(line);
            int bone;
            double x, y, z;
            if (row >> bone >> x >> y >> z >> e[0] >> e[1] >> e[2] &&
                bone == 1) {
              found = true;
              break;
            }
          }
          expect(found);
          const auto x = q[0], y = q[1], z = q[2], wq = q[3];
          const std::array<double, 9> expected = {
              1 - 2 * (y * y + z * z), 2 * (x * y - z * wq),
              2 * (x * z + y * wq),    2 * (x * y + z * wq),
              1 - 2 * (x * x + z * z), 2 * (y * z - x * wq),
              2 * (x * z - y * wq),    2 * (y * z + x * wq),
              1 - 2 * (x * x + y * y)};
          const auto cx = std::cos(e[0]), sx = std::sin(e[0]),
                     cy = std::cos(e[1]), sy = std::sin(e[1]),
                     cz = std::cos(e[2]), sz = std::sin(e[2]);
          const std::array<double, 9> actual = {cz * cy,
                                                cz * sy * sx - sz * cx,
                                                cz * sy * cx + sz * sx,
                                                sz * cy,
                                                sz * sy * sx + cz * cx,
                                                sz * sy * cx - cz * sx,
                                                -sy,
                                                cy * sx,
                                                cy * cx};
          for (unsigned k = 0; k < 9; ++k)
            expect(std::abs(actual[k] - expected[k]) < 1e-7);
          // All stored XYZ components near +1 are not a unit quaternion.
          for (unsigned byte = 0; byte < (wide ? 8u : 6u); ++byte)
            raw.patch_u8(604 + byte, 255);
          bool invalidRotation = false;
          try {
            recover_pc_raw_animations(raw.bytes(), bind);
          } catch (const std::runtime_error &) {
            invalidRotation = true;
          }
          expect(invalidRotation);
        }
      }
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
