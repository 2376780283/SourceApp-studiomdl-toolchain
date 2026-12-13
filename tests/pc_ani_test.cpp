#include "model_toolchain/binary.h"
#include "model_toolchain/pc_ani.h"
#include "model_toolchain/pc_animation.h"
#include <iostream>
#include <stdexcept>
using namespace model_toolchain;
void expect(bool ok) {
  if (!ok)
    throw std::runtime_error("ANI span contract differs");
}
int main() {
  try {
    BinaryWriter m(1024);
    m.reserve(512);
    m.patch_u32(0, 0x54534449);
    m.patch_u32(4, 48);
    m.patch_u32(76, 512);
    m.patch_u32(156, 1);
    m.patch_u32(180, 1);
    m.patch_u32(184, 400);
    m.patch_u32(352, 3);
    m.patch_u32(356, 368);
    m.patch_u32(376, 4);
    m.patch_u32(380, 8);
    m.patch_u32(384, 8);
    m.patch_u32(388, 16);
    m.patch_u32(408, 0x41f00000);
    m.patch_u32(416, 1);
    m.patch_u32(452, 1);
    std::vector<std::uint8_t> ani(16, 0);
    ani[4] = 255;
    auto ref = resolve_pc_ani_reference(m.bytes(), ani, 400, 1, 0);
    expect(ref.external && ref.first == 4 && ref.end == 8);
    expect(check_pc_ani(m.bytes(), ani).externalReferences == 1);
    auto rejects = [&](auto operation) {
      bool failed = false;
      try {
        operation();
      } catch (const std::exception &) {
        failed = true;
      }
      expect(failed);
    };
    rejects([&] { resolve_pc_ani_reference(m.bytes(), ani, 400, 1, 1); });
    rejects(
        [&] { resolve_pc_ani_reference(m.bytes(), ani, 400, 1, 0xffffffffu); });
    m.patch_u32(384, 7); // overlapping declared blocks
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    m.patch_u32(384, 8);
    m.patch_u32(368, 1); // reserved block zero must remain empty
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    m.patch_u32(368, 0);
    // A linked record cannot escape block one even if bytes exist in block two.
    ani[4] = 0;
    ani[6] = 4;
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    ani[6] = 0;
    ani[5] = 4;
    rejects([&] {
      check_pc_ani(m.bytes(), ani);
    }); // pointer table crosses block end
    ani[5] = 0;
    expect(check_pc_ani(m.bytes(), ani).externalReferences == 1);
    m.patch_u32(452, 0);
    m.patch_u32(456, 100);
    m.patch_u8(500, 255);
    expect(check_pc_ani(m.bytes(), ani).localReferences == 1);
    // frames=3, sf=1: used entries 0,1,4; entries 2,3 are reserved.
    m.patch_u32(416, 3);
    m.patch_u32(480, 32);
    m.patch_u32(484, 1);
    for (auto s : {0u, 1u, 4u}) {
      m.patch_u32(432 + s * 8, 1);
      m.patch_u32(436 + s * 8, 0);
    }
    m.patch_u32(448, 0xffffffff); // reserved entry 2 must be ignored
    expect(check_pc_ani(m.bytes(), ani).externalReferences == 3);
    m.patch_u32(464, 3); // final section references nonexistent block
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    m.patch_u32(464, 1);
    m.patch_u32(408, 0x7fc00000);
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    m.patch_u32(408, 0x41f00000);
    m.patch_u32(412, 4);
    rejects([&] { check_pc_ani(m.bytes(), ani); });
    ani[5] = 16;
    expect(check_pc_ani(m.bytes(), ani).externalReferences == 3);
    // First RLE run is valid but the second crosses the declared block.
    m.patch_u32(412, 4);
    m.patch_u32(416, 2);
    m.patch_u32(480, 0);
    m.patch_u32(484, 0);
    m.patch_u32(452, 1);
    m.patch_u32(456, 0);
    m.patch_u32(380, 18);
    m.patch_u32(384, 18);
    m.patch_u32(388, 24);
    m.patch_u32(160, 64);
    m.patch_u32(136, 0x3f000000); // pos X scale 0.5
    ani.assign(24, 0);
    ani[5] = 20;
    ani[8] = 6;
    ani[14] = 1;
    ani[15] = 1;
    ani[16] = 2;
    // Next run's valid/total and value exist only in block two.
    ani[18] = 1;
    ani[19] = 1;
    ani[20] = 3;
    expect(check_pc_ani(m.bytes(), ani).externalReferences == 1);
    SmdDocument bind;
    bind.bones = {{0, "root", -1}};
    bind.skeleton = {{0, {{0, 0, 0, 0, 0, 0, 0}}}};
    rejects([&] { recover_pc_raw_animations(m.bytes(), bind, &ani); });
    // Widening block one legitimately exposes the second run.
    m.patch_u32(380, 22);
    m.patch_u32(384, 22);
    auto samples = recover_pc_raw_animations(m.bytes(), bind, &ani);
    expect(samples.files.size() == 1);
    expect(samples.files[0].text.find("time 1\n0 1.5 0 0 0 0 0\n") !=
           std::string::npos);
    // A declared ANI block may start at file offset zero.
    std::vector<std::uint8_t> shifted(ani.begin() + 4, ani.end());
    m.patch_u32(376, 0);
    m.patch_u32(380, 18);
    m.patch_u32(384, 18);
    m.patch_u32(388, 20);
    auto zero = recover_pc_raw_animations(m.bytes(), bind, &shifted);
    expect(zero.files.size() == 1 &&
           zero.files[0].text == samples.files[0].text);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
