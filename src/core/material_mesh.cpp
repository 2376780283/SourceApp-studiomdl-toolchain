#include "model_toolchain/material_mesh.h"
#include <cmath>
#include <map>
#include <stdexcept>
#include <algorithm>

namespace model_toolchain {
std::vector<PreparedMaterial> prepare_smd_materials(const SmdDocument& source,SmdUvPolicy policy,
                                                   std::size_t limit,std::size_t budget) {
    if(policy!=SmdUvPolicy::Preserve&&policy!=SmdUvPolicy::FlipV) throw std::runtime_error("invalid SMD UV policy");
    if(limit<3||limit>65536||!budget||budget>1000000) throw std::runtime_error("material preparation limits invalid");
    if(source.vertices.empty()||source.vertices.size()>240000||source.vertices.size()%3||
       source.triangles!=source.vertices.size()/3||source.triangleMaterials.size()!=source.triangles)
        throw std::runtime_error("material triangle/corner counts invalid");
    if(source.bones.empty()||source.bones.size()>128) throw std::runtime_error("material bone count outside [1,128]");
    for(std::size_t i=0;i<source.bones.size();++i)
        if(source.bones[i].id!=int(i)) throw std::runtime_error("material requires canonical bone IDs");
    std::vector<VvdVertex> converted;
    converted.reserve(source.vertices.size());
    for(const auto& v:source.vertices) {
        const double length=std::hypot(v.nx,v.ny,v.nz);
        if(!std::isfinite(length)||length<1e-12) throw std::runtime_error("invalid material normal");
        VvdVertex output{{v.x,v.y,v.z},{v.nx/length,v.ny/length,v.nz/length},
                         {v.u,policy==SmdUvPolicy::FlipV?1-v.v:v.v},{},{0,0,0,0}};
        double sum=0,roundedSum=0; int previous=-1;
        if(v.weights.empty()||v.weights.size()>3) throw std::runtime_error("invalid material weight count");
        for(const auto& [bone,weight]:v.weights) {
            if(bone<=previous||bone<0||std::size_t(bone)>=source.bones.size()||
               !std::isfinite(weight)||weight<=0||weight>1||static_cast<float>(weight)==0)
                throw std::runtime_error("invalid material canonical weight");
            previous=bone; sum+=weight; roundedSum+=static_cast<float>(weight); output.weights.push_back({bone,weight});
        }
        if(std::abs(sum-1)>1e-5||std::abs(roundedSum-1)>1e-5) throw std::runtime_error("material weights must sum to 1");
        converted.push_back(std::move(output));
    }
    converted=quantize_tangent_inputs(converted);
    std::vector<std::string> order;
    std::map<std::string,std::vector<std::size_t>> groups;
    for(std::size_t t=0;t<source.triangles;++t) {
        const auto& name=source.triangleMaterials[t];
        if(name.empty()) throw std::runtime_error("empty material name");
        if(!groups.count(name)) order.push_back(name);
        groups[name].push_back(t);
    }
    std::vector<PreparedMaterial> result;
    std::size_t retained=0;
    for(const auto& name:order) {
        std::map<std::vector<double>,std::uint32_t> lookup;
        std::vector<VvdVertex> vertices;
        std::vector<std::uint32_t> origins;
        std::vector<std::array<std::uint32_t,3>> triangles;
        for(auto t:groups.at(name)) {
            std::array<std::uint32_t,3> triangle{};
            for(std::size_t corner=0;corner<3;++corner) {
                const auto origin=t*3+corner; const auto& v=converted[origin];
                std::vector<double> key(v.position.begin(),v.position.end());
                key.insert(key.end(),v.normal.begin(),v.normal.end()); key.insert(key.end(),v.uv.begin(),v.uv.end());
                for(const auto& weight:v.weights) { key.push_back(weight.bone); key.push_back(weight.value); }
                auto found=lookup.find(key);
                if(found==lookup.end()) {
                    const auto id=static_cast<std::uint32_t>(vertices.size());
                    lookup.emplace(std::move(key),id); triangle[corner]=id;
                    vertices.push_back(v); origins.push_back(static_cast<std::uint32_t>(origin));
                } else triangle[corner]=found->second;
            }
            triangles.push_back(triangle);
        }
        auto chunks=prepare_tangent_chunks(vertices,triangles,limit,budget-retained);
        for(auto& chunk:chunks) {
            retained+=chunk.vertices.size();
            for(auto& origin:chunk.sourceVertices) origin=origins.at(origin);
        }
        result.push_back({name,std::move(chunks)});
    }
    return result;
}
}
