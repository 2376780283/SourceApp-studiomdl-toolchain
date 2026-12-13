#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace model_toolchain {
// All errors throw std::runtime_error; no native struct serialization or host endian assumptions.
std::size_t checked_add(std::size_t a, std::size_t b);
std::size_t checked_multiply(std::size_t a, std::size_t b);
class BinaryWriter {
public:
    explicit BinaryWriter(std::size_t budget) : budget_(budget) {}
    std::size_t reserve(std::size_t count);
    void align(std::size_t alignment);
    void u8(std::uint8_t value);
    void u16(std::uint16_t value);
    void u32(std::uint32_t value);
    // Reject values that cannot be represented as finite IEEE754 binary32.
    void f32(double value);
    void patch_u8(std::size_t at, std::uint8_t value);
    void patch_u32(std::size_t at, std::uint32_t value);
    // Source offsets are signed 32-bit displacements from the owning structure.
    void patch_relative(std::size_t field, std::size_t owner, std::size_t target);
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }
private:
    std::size_t budget_;
    std::vector<std::uint8_t> bytes_;
};
std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t at);
// Input must be the pre-fixup WriteModelFiles snapshot, not a final MDL.
// Input checksum slot is ignored; offset 8 observes the live accumulator,
// reproducing the reference's in-header update. Last word is zero padded.
std::uint32_t source_checksum_snapshot(const std::vector<std::uint8_t>& bytes);
}
