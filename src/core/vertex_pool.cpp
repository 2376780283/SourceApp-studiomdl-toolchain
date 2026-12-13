#include "model_toolchain/vertex_pool.h"
#include <stdexcept>
#include <set>

namespace model_toolchain {
VertexPool assemble_vertex_pool(const std::vector<PreparedMaterial>& materials,
                               std::size_t boneCount,std::size_t budget) {
    if(materials.empty()||materials.size()>80000||!budget||budget>1000000)
        throw std::runtime_error("vertex pool input/budget invalid");
    VertexPool result;
    std::set<std::string> names;
    std::size_t totalIndices=0;
    for(const auto& material:materials) {
        if(material.material.empty()||material.chunks.empty()||!names.insert(material.material).second)
            throw std::runtime_error("vertex pool material empty or duplicated");
        for(const auto& chunk:material.chunks) {
            const auto count=chunk.vertices.size();
            if(!count||count>65536||chunk.indices.empty()||chunk.indices.size()%3||
               chunk.sourceVertices.size()!=count||chunk.tangentVertices.size()!=count)
                throw std::runtime_error("vertex pool block shape invalid");
            if(count>budget-result.vertices.size()) throw std::runtime_error("vertex pool vertex budget exceeded");
            if(chunk.indices.size()>1000000-totalIndices) throw std::runtime_error("vertex pool index budget exceeded");
            totalIndices+=chunk.indices.size();
            std::vector<bool> used(count,false);
            for(auto index:chunk.indices) {
                if(index>=count) throw std::runtime_error("vertex pool local index outside block");
                used[index]=true;
            }
            for(bool present:used) if(!present) throw std::runtime_error("vertex pool unused block vertex");
            result.blocks.push_back({material.material,static_cast<std::uint32_t>(result.vertices.size()),
                static_cast<std::uint32_t>(count),chunk.indices,chunk.sourceVertices,chunk.tangentVertices});
            result.vertices.insert(result.vertices.end(),chunk.vertices.begin(),chunk.vertices.end());
        }
    }
    (void)validate_vvd4(result.vertices,boneCount);
    return result;
}
}
