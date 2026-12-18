#include "model_toolchain/vvd.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace model_toolchain {
namespace {
double rounded(double value) {
    if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
        throw std::runtime_error("VVD value outside finite binary32 range");
    return static_cast<float>(value);
}
}
VvdLayout validate_vvd4(const std::vector<VvdVertex>& vertices,
                       std::size_t boneCount,std::size_t budget) {
    if(vertices.empty()||vertices.size()>1000000) throw std::runtime_error("VVD vertex count outside [1,1000000]");
    if(!boneCount||boneCount>128) throw std::runtime_error("VVD bone count outside [1,128]");
    const auto tangentStart=checked_add(64,checked_multiply(vertices.size(),48));
    const auto length=checked_add(tangentStart,checked_multiply(vertices.size(),16));
    if(length>budget) throw std::runtime_error("VVD output byte budget exceeded");
    for(const auto& vertex:vertices) {
        if(vertex.weights.empty()||vertex.weights.size()>3) throw std::runtime_error("VVD requires 1 to 3 weights");
        double sum=0,roundedSum=0;
        for(std::size_t i=0;i<vertex.weights.size();++i) {
            const auto& weight=vertex.weights[i];
            for(std::size_t j=0;j<i;++j)
                if(vertex.weights[j].bone==weight.bone) throw std::runtime_error("invalid VVD duplicate bone");
            if(weight.bone<0||std::size_t(weight.bone)>=boneCount||
               !std::isfinite(weight.value)||weight.value<=0||weight.value>1||static_cast<float>(weight.value)==0)
                throw std::runtime_error("invalid VVD weight");
            sum+=weight.value;
            roundedSum+=rounded(weight.value);
        }
        if(std::abs(sum-1)>1e-5||std::abs(roundedSum-1)>1e-5)
            throw std::runtime_error("VVD weights must sum to 1 before and after binary32 rounding");
        for(double v:vertex.position) (void)rounded(v);
        double normalLength=0,tangentLength=0,dot=0;
        for(std::size_t i=0;i<3;++i) {
            const double n=rounded(vertex.normal[i]),t=rounded(vertex.tangent[i]);
            normalLength+=n*n;
            tangentLength+=t*t;
            dot+=n*t;
        }
        const bool zeroTangent=tangentLength<=1e-12&&vertex.tangent[3]==1;
        if(!std::isfinite(normalLength)||!std::isfinite(tangentLength)||!std::isfinite(dot)||
           std::abs(normalLength-1)>1e-4||(!zeroTangent&&(std::abs(tangentLength-1)>1e-4||std::abs(dot)>1e-4))||
           (vertex.tangent[3]!=-1 && vertex.tangent[3]!=1))
            throw std::runtime_error("VVD requires a finite tangent frame and handedness +/-1");
        for(double v:vertex.uv) (void)rounded(v);
    }
    return {64,static_cast<std::uint32_t>(tangentStart),static_cast<std::uint32_t>(length)};
}
std::vector<std::uint8_t> write_vvd4(const std::vector<VvdVertex>& vertices,
                                  std::uint32_t checksum,std::size_t boneCount,std::size_t budget) {
    const auto layout=validate_vvd4(vertices,boneCount,budget);
    BinaryWriter out(budget);
    out.u32(0x56534449u); // IDSV, little endian
    out.u32(4); out.u32(checksum); out.u32(1);
    // Finalized single-LOD files repeat the final LOD count in unused slots.
    for(int i=0;i<8;++i) out.u32(static_cast<std::uint32_t>(vertices.size()));
    out.u32(0); out.u32(0); out.u32(layout.vertexDataStart); out.u32(layout.tangentDataStart);
    for(const auto& vertex:vertices) {
        for(std::size_t i=0;i<3;++i) out.f32(i<vertex.weights.size()?vertex.weights[i].value:0);
        std::uint32_t encoded=static_cast<std::uint32_t>(vertex.weights.size())<<24;
        for(std::size_t i=0;i<vertex.weights.size();++i) encoded|=std::uint32_t(vertex.weights[i].bone)<<(8*i);
        out.u32(encoded);
        for(double v:vertex.position) out.f32(v);
        for(double v:vertex.normal) out.f32(v);
        for(double v:vertex.uv) out.f32(v);
    }
    for(const auto& vertex:vertices) for(double v:vertex.tangent) out.f32(v);
    return out.bytes();
}
}
