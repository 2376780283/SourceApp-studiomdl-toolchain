#include "model_toolchain/binary.h"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace model_toolchain;
void require(bool value) { if (!value) throw std::runtime_error("test expectation failed"); }
template<class F> void rejects(F operation) {
    try { operation(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("operation should reject input");
}
int main() {
    BinaryWriter writer(32);
    writer.u32(0x12345678);
    require(writer.bytes() == std::vector<std::uint8_t>({0x78, 0x56, 0x34, 0x12}));
    writer.reserve(1);
    writer.align(8);
    require(writer.bytes().size() == 8 && writer.bytes()[7] == 0);
    writer.reserve(8);
    writer.patch_relative(0, 8, 4);
    require(read_u32(writer.bytes(), 0) == 0xfffffffc);
    writer.patch_relative(4, 0, 12);
    require(read_u32(writer.bytes(), 4) == 12);
    const auto before = writer.bytes();
    rejects([&] { writer.reserve(33); });
    rejects([&] { writer.align(3); });
    rejects([&] { writer.patch_u32(14, 0); });
    rejects([&] { writer.patch_relative(0, 0, 16); });
    rejects([&] { read_u32(writer.bytes(), std::numeric_limits<std::size_t>::max()); });
    rejects([] { checked_add(std::numeric_limits<std::size_t>::max(), 1); });
    rejects([] { checked_multiply(std::numeric_limits<std::size_t>::max(), 2); });
    require(writer.bytes() == before);
    require(checked_multiply(0, std::numeric_limits<std::size_t>::max()) == 0);
    BinaryWriter numeric(32);
    numeric.u16(0xabcd); numeric.align(4);
    numeric.f32(1.0); numeric.f32(-2.5);
    require(numeric.bytes()[0]==0xcd && numeric.bytes()[1]==0xab);
    require(read_u32(numeric.bytes(),4)==0x3f800000u);
    require(read_u32(numeric.bytes(),8)==0xc0200000u);
    const auto saved=numeric.bytes();
    rejects([&] { numeric.f32(std::numeric_limits<double>::infinity()); });
    rejects([&] { numeric.f32(std::numeric_limits<double>::quiet_NaN()); });
    rejects([&] { numeric.f32(std::numeric_limits<double>::max()); });
    require(numeric.bytes()==saved);
    // Manually derived words: feedback bit 27, uint32 wrap, ignored checksum slot.
    BinaryWriter snapshot(32);
    snapshot.u32(0x08000000u); snapshot.u32(0); snapshot.u32(0xffffffffu);
    require(source_checksum_snapshot(snapshot.bytes())==0x30000003u);
    snapshot.u32(0xffffffffu);
    require(source_checksum_snapshot(snapshot.bytes())==0x60000005u);
    snapshot.reserve(1); snapshot.patch_u32(8,123);
    require(source_checksum_snapshot(snapshot.bytes())==0xc000000au);
    // Independent byte-mutating emulation of the original in-header accumulator.
    for (std::size_t length=12; length<128; ++length) {
        std::vector<std::uint8_t> input(length);
        for(std::size_t j=0;j<length;++j) input[j]=static_cast<std::uint8_t>(j*73+length);
        auto memory=input; memory.resize((length+3)/4*4,0);
        for(std::size_t j=8;j<12;++j) memory[j]=0;
        std::uint64_t sum=0;
        for(std::size_t at=0;at<length;at+=4) {
            std::uint64_t word=memory[at]+256ull*memory[at+1]+65536ull*memory[at+2]+16777216ull*memory[at+3];
            sum=(sum*2+((sum/134217728)%2)+word)%4294967296ull;
            for(unsigned b=0;b<4;++b) memory[8+b]=static_cast<std::uint8_t>(sum>>(8*b));
        }
        require(source_checksum_snapshot(input)==sum);
    }
    rejects([] { source_checksum_snapshot({}); });
    BinaryWriter finalWord(16);
    finalWord.reserve(12); finalWord.reserve(1);
    auto partial=finalWord.bytes(); partial[12]=0xa5;
    require(source_checksum_snapshot(partial)==0xa5);
    std::cout << "Endian, numeric encoding, snapshot checksum, relocation and bounds checks passed\n";
}
