#include "model_toolchain/tangents.h"
#include <map>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace model_toolchain {
std::vector<VvdVertex> quantize_tangent_inputs(const std::vector<VvdVertex>& vertices) {
    if(vertices.empty()||vertices.size()>1000000) throw std::runtime_error("quantized vertex count outside [1,1000000]");
    auto result=vertices;
    auto quantize=[](double value) -> double {
        if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
            throw std::runtime_error("tangent input outside finite binary32 range");
        return static_cast<float>(value);
    };
    for(auto& vertex:result) {
        for(auto& value:vertex.position) value=quantize(value);
        for(auto& value:vertex.normal) value=quantize(value);
        for(auto& value:vertex.uv) value=quantize(value);
        vertex.tangent={0,0,0,0};
    }
    return result;
}
std::vector<TangentChunk> prepare_tangent_chunks(
    const std::vector<VvdVertex>& vertices,
    const std::vector<std::array<std::uint32_t,3>>& triangles,
    std::size_t limit, std::size_t maxRetainedVertices) {
    if(limit<3||limit>65536) throw std::runtime_error("tangent chunk vertex limit outside [3,65536]");
    if(!maxRetainedVertices||maxRetainedVertices>1000000)
        throw std::runtime_error("tangent retained vertex budget outside [1,1000000]");
    // Check counts before allocating the rounded copy; actual seam/copy budgets follow.
    if(vertices.size()>maxRetainedVertices||triangles.empty()||triangles.size()>333333)
        throw std::runtime_error("tangent chunk input count budget exceeded");
    const auto quantized=quantize_tangent_inputs(vertices);
    const auto complete=generate_tangent_mesh(quantized,triangles,maxRetainedVertices);
    std::vector<TangentChunk> result;
    TangentChunk chunk;
    std::map<std::uint32_t,std::uint16_t> lookup;
    std::size_t retained=0;
    auto flush=[&] {
        if(!chunk.indices.empty()) result.push_back(std::move(chunk));
        chunk={}; lookup.clear();
    };
    for(const auto& triangle:complete.triangles) {
        std::size_t added=0;
        for(std::size_t i=0;i<3;++i) {
            bool repeated=false;
            for(std::size_t j=0;j<i;++j) if(triangle[i]==triangle[j]) repeated=true;
            if(!repeated&&!lookup.count(triangle[i])) ++added;
        }
        if(chunk.vertices.size()+added>limit) flush();
        for(auto id:triangle) {
            auto found=lookup.find(id);
            if(found==lookup.end()) {
                if(retained>=maxRetainedVertices) throw std::runtime_error("tangent chunk retained copy budget exceeded");
                const auto local=static_cast<std::uint16_t>(chunk.vertices.size());
                lookup.emplace(id,local);
                chunk.vertices.push_back(complete.vertices[id]);
                chunk.sourceVertices.push_back(complete.sourceVertices[id]);
                chunk.tangentVertices.push_back(id);
                chunk.indices.push_back(local);
                ++retained;
            } else chunk.indices.push_back(found->second);
        }
    }
    flush();
    return result;
}
}
