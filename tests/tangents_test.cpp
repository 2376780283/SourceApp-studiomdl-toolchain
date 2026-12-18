#include "model_toolchain/tangents.h"
#include <stdexcept>
#include <limits>
#include <cmath>
using namespace model_toolchain;
void require(bool value) { if(!value) throw std::runtime_error("tangent test failed"); }
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main() {
    std::vector<VvdVertex> vertices={
        {{0,0,0},{0,0,1},{0,0},{{0,1}},{0,0,0,0}},
        {{1,0,0},{0,0,1},{1,0},{{0,1}},{0,0,0,0}},
        {{1,1,0},{0,0,1},{1,1},{{0,1}},{0,0,0,0}},
        {{0,1,0},{0,0,1},{0,1},{{0,1}},{0,0,0,0}}};
    const std::vector<std::array<std::uint32_t,3>> triangles={{0,1,2},{0,2,3}};
    auto generated=generate_tangents(vertices,triangles);
    for(const auto& v:generated) require(v.tangent==std::array<double,4>({1,0,0,1}));
    require(write_vvd4(generated,123,1).size()==320);
    require(vertices[0].tangent[0]==0); // no mutation
    auto tilted=vertices;
    for(auto& v:tilted) v.normal={0.60002,0,0.80002};
    const auto tiltedTangents=generate_tangents(tilted,triangles);
    for(const auto& v:tiltedTangents)
        require(std::abs(v.normal[0]*v.tangent[0]+v.normal[2]*v.tangent[2])<1e-12);
    require(write_vvd4(tiltedTangents,123,1).size()==320);
    auto flipped=vertices;
    for(auto& v:flipped) v.uv[1]=1-v.uv[1];
    generated=generate_tangents(flipped,triangles);
    for(const auto& v:generated) require(v.tangent==std::array<double,4>({1,0,0,-1}));
    require(write_vvd4(generated,123,1).size()==320);
    auto bad=vertices; bad[3].uv={2,1};
    rejects([&]{generate_tangents(bad,triangles);}); // opposite UV orientation on shared corner
    const auto mirrored=bad;
    const auto split=generate_tangent_mesh(mirrored,triangles);
    require(split.vertices.size()==6);
    require(split.sourceVertices==std::vector<std::uint32_t>({0,1,2,3,0,2}));
    require(split.triangles==std::vector<std::array<std::uint32_t,3>>({{0,1,2},{4,5,3}}));
    require(split.vertices[0].tangent[3]==1 && split.vertices[4].tangent[3]==-1);
    require(write_vvd4(split.vertices,123,1).size()==448);
    for(std::size_t i=0;i<split.vertices.size();++i) {
        const auto& original=mirrored[split.sourceVertices[i]];
        require(split.vertices[i].position==original.position);
        require(split.vertices[i].uv==original.uv);
        require(split.vertices[i].weights[0].bone==original.weights[0].bone);
        require(split.vertices[i].weights[0].value==original.weights[0].value);
    }
    const auto repeated=generate_tangent_mesh(mirrored,triangles);
    require(repeated.triangles==split.triangles && repeated.sourceVertices==split.sourceVertices);
    require(generate_tangent_mesh(vertices,triangles).vertices.size()==4);
    rejects([&]{generate_tangent_mesh(mirrored,triangles,5);});
    rejects([&]{generate_tangent_mesh(vertices,triangles,3);});
    rejects([&]{generate_tangent_mesh(vertices,{{0,1,4}});});
    require(mirrored[0].tangent[0]==0);
    bad=vertices; bad[1].uv=bad[0].uv;
    const auto adjacent=generate_tangents(bad,triangles);
    require(adjacent[0].tangent==std::array<double,4>({1,0,0,1}));
    for(auto& v:bad) v.uv={0.5,0.5};
    const auto fallback=generate_tangent_mesh(bad,triangles);
    require(fallback.vertices.size()==bad.size() && fallback.triangles==triangles);
    require(write_vvd4(fallback.vertices,123,1).size()==320);
    for(std::size_t i=0;i<bad.size();++i) {
        const auto& v=fallback.vertices[i];
        require(v.tangent==std::array<double,4>({0,0,0,1}));
        require(v.position==bad[i].position && v.uv==bad[i].uv);
    }
    require(generate_tangent_mesh(bad,triangles).vertices[0].tangent==fallback.vertices[0].tangent);
    for(const auto normal : {std::array<double,3>{1,0,0}, std::array<double,3>{0,1,0}, std::array<double,3>{0.6,0,0.8}}) {
        for(auto& v:bad) v.normal=normal;
        const auto axisFallback=generate_tangent_mesh(bad,triangles);
        require(write_vvd4(axisFallback.vertices,123,1).size()==320);
    }
    bad=vertices; bad[0].position=bad[1].position; bad[2].position={2,0,0}; bad[3].position={3,0,0};
    for(auto& v:bad) v.uv={0.5,0.5};
    const auto sourceZero=generate_tangents(bad,triangles); // Source accepts zero-area geometry and tangent vectors
    for(const auto& v:sourceZero) require(v.tangent==std::array<double,4>({0,0,0,1}));
    require(write_vvd4(sourceZero,123,1).size()==320);
    bad=vertices; bad[0].normal={0,0,0};
    rejects([&]{generate_tangents(bad,triangles);});
    bad=vertices; bad[0].uv[0]=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{generate_tangents(bad,triangles);});
    rejects([&]{generate_tangents(vertices,{{0,1,4}});});
    rejects([&]{generate_tangents(vertices,{{0,1,2}});}); // unused vertex
    rejects([&]{generate_tangents({},{});});
}
