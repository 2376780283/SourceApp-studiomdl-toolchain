#include "model_toolchain/vvd.h"
#include <fstream>
#include <limits>
#include <stdexcept>
#include <cmath>
using namespace model_toolchain;
#define require(value) do { if(!(value)) throw std::runtime_error("VVD expectation at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    VvdVertex a{{0,0,0},{0,0,1},{0,0},{{0,1}},{1,0,0,1}};
    VvdVertex b{{1,2,3},{0,0,1},{0.25,0.75},{{0,0.5},{1,0.5}},{1,0,0,-1}};
    const auto bytes=write_vvd4({a,b},0x12345678,2);
    require(bytes.size()==192);
    const auto layout=validate_vvd4({a,b},2,192);
    require(layout.vertexDataStart==64&&layout.tangentDataStart==160&&layout.byteLength==192);
    rejects([&]{validate_vvd4({a,b},2,191);});
    rejects([&]{validate_vvd4({},1);});
    auto word=[&](std::size_t i) { return std::uint32_t(bytes.at(i)) | std::uint32_t(bytes.at(i+1))*256u | std::uint32_t(bytes.at(i+2))*65536u | std::uint32_t(bytes.at(i+3))*16777216u; };
    require(word(0)==0x56534449u&&word(4)==4&&word(8)==0x12345678u&&word(12)==1);
    for(std::size_t i=16;i<48;i+=4) require(word(i)==2);
    require(word(48)==0&&word(52)==0&&word(56)==64&&word(60)==160);
    require(word(64)==0x3f800000u&&word(68)==0&&word(72)==0);
    require(bytes[79]==1&&bytes[76]==0);
    require(word(112)==0x3f000000u&&word(116)==0x3f000000u&&word(120)==0);
    require(bytes[124]==0&&bytes[125]==1&&bytes[127]==2);
    require(word(128)==0x3f800000u&&word(132)==0x40000000u&&word(136)==0x40400000u);
    require(word(160)==0x3f800000u&&word(172)==0x3f800000u&&word(188)==0xbf800000u);
    require(write_vvd4({a,b},0x12345678,2)==bytes);
    rejects([&]{write_vvd4({},0,1);}); rejects([&]{write_vvd4({a},0,129);});
    rejects([&]{write_vvd4({a},0,0);}); rejects([&]{write_vvd4({a},0,1,127);});
    auto bad=b; bad.weights={{2,1}}; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.weights={{0,0.5},{0,0.5}}; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.weights={{0,0.5}}; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.weights={{0,1},{1,1e-300}}; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.normal[2]=std::numeric_limits<double>::quiet_NaN(); rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.uv[0]=std::numeric_limits<double>::infinity(); rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.tangent[3]=0; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.tangent={0,0,1,1}; rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.position[0]=std::numeric_limits<double>::max(); rejects([&]{write_vvd4({bad},0,2);});
    rejects([&]{validate_vvd4({bad},2);});
    bad=b; bad.uv[0]=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{validate_vvd4({bad},2);});
    bad=b; bad.tangent[3]=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{validate_vvd4({bad},2);});
    // Input is within tolerance, but actual stored weights cross the tolerance boundary.
    bad=b; bad.weights={{0,0.5},{1,0.50000999}};
    require(std::abs(bad.weights[0].value+bad.weights[1].value-1)<1e-5);
    rejects([&]{write_vvd4({bad},0,2);});
    // Input squared normal length is legal; binary32 rounding pushes it over 1e-4.
    bad=b; bad.normal={0.002,1.0000479983480792,0}; bad.tangent={0,0,1,1};
    require(std::abs(bad.normal[0]*bad.normal[0]+bad.normal[1]*bad.normal[1]-1)<1e-4);
    rejects([&]{write_vvd4({bad},0,2);});
    bad=b; bad.tangent={0.002,1.0000479983480792,0,1};
    rejects([&]{write_vvd4({bad},0,2);});
    // No hidden renormalization: the bytes contain the direct float32 rounding of 1/3.
    auto thirds=a; thirds.weights={{0,1.0/3},{1,1.0/3},{2,1.0/3}};
    const auto thirdsBytes=write_vvd4({thirds},0,3);
    require(thirdsBytes[64]==0xab&&thirdsBytes[65]==0xaa&&thirdsBytes[66]==0xaa&&thirdsBytes[67]==0x3e);
    if(argc==2) { std::ofstream out(argv[1],std::ios::binary); out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size()); require(bool(out)); }
}
