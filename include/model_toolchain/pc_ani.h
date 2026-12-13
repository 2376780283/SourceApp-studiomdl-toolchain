#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace model_toolchain {
struct PcAniReference {
  bool external;
  std::size_t first;
  std::size_t end;
};
// Caller supplies ANI explicitly; paths embedded in MDL are never opened.
// Block zero references MDL relative to the owning animdesc.
PcAniReference resolve_pc_ani_reference(const std::vector<std::uint8_t> &mdl,
                                        const std::vector<std::uint8_t> &ani,
                                        std::size_t owner, std::uint32_t block,
                                        std::uint32_t index);
struct PcAniCheck {
  std::size_t blocks = 0;
  std::size_t externalReferences = 0;
  std::size_t localReferences = 0;
};
// Structural validation only, not pose decoding or sequence reconstruction.
PcAniCheck check_pc_ani(const std::vector<std::uint8_t> &mdl,
                        const std::vector<std::uint8_t> &ani);
} // namespace model_toolchain
