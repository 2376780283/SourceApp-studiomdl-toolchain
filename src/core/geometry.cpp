#include "model_toolchain/geometry.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace model_toolchain {
namespace {
// Exact finite numeric comparison keeps UV/normal seams and weighted bindings distinct.
using Key=std::vector<double>;
Key key(const SmdDocument::Vertex& v) {
    Key out={v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v};
    if(v.weights.empty()||v.weights.size()>3) throw std::runtime_error("invalid prepared weight count");
    int previous=-1; double sum=0;
    for(const auto& [bone,weight]:v.weights) {
        if(bone<0||bone<=previous||!std::isfinite(weight)||weight<0||weight>1) throw std::runtime_error("invalid prepared weights");
        previous=bone; sum+=weight; out.push_back(bone); out.push_back(weight);
    }
    if(std::abs(sum-1)>1e-4) throw std::runtime_error("prepared weights must sum to 1");
    for(double value:out) if(!std::isfinite(value)) throw std::runtime_error("non-finite prepared vertex");
    return out;
}
}
GeometryResult prepare_geometry(const ModelDocument& document,std::size_t limit) {
    GeometryResult result;
    try {
        if(limit<3||limit>65536) throw std::runtime_error("mesh vertex limit outside [3,65536]");
        std::size_t totalVertices=0;
        for(const auto& model:document.models) {
            const auto& geometry=model.geometry;
            if(geometry.triangles!=geometry.triangleMaterials.size() || geometry.vertices.size()/3!=geometry.triangles || geometry.vertices.size()%3)
                throw std::runtime_error("triangle/material/vertex counts differ");
            if(geometry.vertices.size()>240000 || totalVertices>1000000-std::min(geometry.vertices.size(),std::size_t(1000000)))
                throw std::runtime_error("prepared geometry vertex budget exceeded");
            totalVertices+=geometry.vertices.size();
            for (const auto& vertex : geometry.vertices) {
                for (const auto& weight : vertex.weights)
                    if (weight.first<0 || std::size_t(weight.first)>=geometry.bones.size() || geometry.bones[std::size_t(weight.first)].id!=weight.first)
                        throw std::runtime_error("prepared vertex references an unknown canonical bone");
            }
            PreparedModel output{model.name,{}};
            // Material order is first occurrence, triangle order within each material is preserved.
            std::vector<std::string> materials;
            std::map<std::string,std::vector<std::size_t>> groups;
            for(std::size_t t=0;t<geometry.triangles;++t) {
                const auto& material=geometry.triangleMaterials[t];
                if(material.empty()) throw std::runtime_error("empty prepared material");
                if(!groups.count(material)) materials.push_back(material);
                groups[material].push_back(t);
            }
            for(const auto& material:materials) {
                PreparedMesh chunk{material,{},{}};
                std::map<Key,std::uint16_t> lookup;
                auto flush=[&] { if(!chunk.indices.empty()) output.meshes.push_back(std::move(chunk)); chunk={material,{},{}}; lookup.clear(); };
                for(auto t:groups.at(material)) {
                    Key keys[3]={key(geometry.vertices[t*3]),key(geometry.vertices[t*3+1]),key(geometry.vertices[t*3+2])};
                    std::size_t added=0;
                    for(int v=0;v<3;++v) {
                        bool duplicate=false;
                        for(int p=0;p<v;++p) if(keys[p]==keys[v]) duplicate=true;
                        if(!duplicate&&!lookup.count(keys[v])) ++added;
                    }
                    if(chunk.vertices.size()+added>limit) flush();
                    for(int v=0;v<3;++v) {
                        auto found=lookup.find(keys[v]);
                        if(found==lookup.end()) {
                            const auto index=static_cast<std::uint16_t>(chunk.vertices.size());
                            lookup.emplace(std::move(keys[v]),index);
                            chunk.vertices.push_back(geometry.vertices[t*3+std::size_t(v)]);
                            chunk.indices.push_back(index);
                        } else chunk.indices.push_back(found->second);
                    }
                }
                flush();
            }
            result.models.push_back(std::move(output));
        }
    } catch(const std::exception& e) {
        result.models.clear(); result.diagnostics.push_back({"error",e.what(),"",0,0});
    }
    return result;
}
}
