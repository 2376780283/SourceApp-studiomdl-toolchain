#include "model_toolchain/binary.h"
#include <limits>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace model_toolchain {
std::size_t checked_add(std::size_t a, std::size_t b) {
    if (b > std::numeric_limits<std::size_t>::max() - a)
        throw std::runtime_error("size addition overflow");
    return a + b;
}
std::size_t checked_multiply(std::size_t a, std::size_t b) {
    if (a && b > std::numeric_limits<std::size_t>::max() / a)
        throw std::runtime_error("size multiplication overflow");
    return a * b;
}
std::size_t BinaryWriter::reserve(std::size_t count) {
    const auto at = bytes_.size();
    const auto end = checked_add(at, count);
    if (end > budget_) throw std::runtime_error("output byte budget exceeded");
    bytes_.resize(end, 0);
    return at;
}
void BinaryWriter::align(std::size_t alignment) {
    if (!alignment || (alignment & (alignment - 1)))
        throw std::runtime_error("alignment must be a power of two");
    reserve((alignment - (bytes_.size() & (alignment - 1))) & (alignment - 1));
}
void BinaryWriter::u8(std::uint8_t value) { const auto at=reserve(1); bytes_[at]=value; }
void BinaryWriter::u16(std::uint16_t value) {
    const auto at=reserve(2);
    bytes_[at]=static_cast<std::uint8_t>(value);
    bytes_[at+1]=static_cast<std::uint8_t>(value>>8);
}
void BinaryWriter::u32(std::uint32_t value) { patch_u32(reserve(4), value); }
void BinaryWriter::f32(double value) {
    static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559,"IEEE754 binary32 required");
    if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
        throw std::runtime_error("value outside finite binary32 range");
    const float converted=static_cast<float>(value);
    std::uint32_t bits=0;
    std::memcpy(&bits,&converted,sizeof(bits));
    u32(bits);
}
void BinaryWriter::patch_u8(std::size_t at, std::uint8_t value) {
    if(at>=bytes_.size()) throw std::runtime_error("patch outside output");
    bytes_[at]=value;
}
void BinaryWriter::patch_u32(std::size_t at, std::uint32_t value) {
    if (at > bytes_.size() || bytes_.size() - at < 4)
        throw std::runtime_error("patch outside output");
    for (unsigned i = 0; i < 4; ++i) bytes_[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
void BinaryWriter::patch_relative(std::size_t field, std::size_t owner, std::size_t target) {
    if (owner > bytes_.size() || target >= bytes_.size())
        throw std::runtime_error("relative reference outside output");
    const bool negative = target < owner;
    const auto distance = negative ? owner - target : target - owner;
    const auto max = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    if (distance > max + (negative ? 1u : 0u))
        throw std::runtime_error("relative reference exceeds int32");
    const auto encoded = negative ? std::uint32_t(0) - static_cast<std::uint32_t>(distance)
                                  : static_cast<std::uint32_t>(distance);
    patch_u32(field, encoded);
}
std::uint32_t source_checksum_snapshot(const std::vector<std::uint8_t>& bytes) {
    if(bytes.size()<12) throw std::runtime_error("checksum snapshot missing MDL prefix");
    std::uint32_t checksum=0;
    for(std::size_t at=0;at<bytes.size();) {
        const auto count=std::min(std::size_t(4),bytes.size()-at);
        std::uint32_t word=0;
        for(std::size_t b=0;b<count;++b)
            if(at+b<8 || at+b>=12) word|=std::uint32_t(bytes[at+b])<<(8*b);
        // The reference stores the accumulator in the header on every iteration.
        // When the loop reaches offset 8, its load observes the current accumulator.
        if(at==8) word=checksum;
        checksum=(checksum<<1)+((checksum&0x08000000u)?1u:0u)+word;
        at+=count;
    }
    return checksum;
}
std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    if (at > bytes.size() || bytes.size() - at < 4)
        throw std::runtime_error("read outside input");
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= std::uint32_t(bytes[at + i]) << (8 * i);
    return value;
}
}
