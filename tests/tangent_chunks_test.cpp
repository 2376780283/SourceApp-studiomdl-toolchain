#include "model_toolchain/tangents.h"
#include <stdexcept>
#include <cmath>
#include <limits>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("chunk assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
VvdVertex vertex(double x,double y,double u,double v) { return {{x,y,0},{0,0,1},{u,v},{{0,1}},{0,0,0,0}}; }
int main() {
    // Adjacent triangles have different S derivatives, so per-chunk recomputation would differ.
    std::vector<VvdVertex> vertices={vertex(0,0,0,0),vertex(1,0,1,0),vertex(1,1,1,1),vertex(0,1,0.25,0.8)};
    const std::vector<std::array<std::uint32_t,3>> triangles={{0,1,2},{0,2,3}};
    const auto complete=generate_tangent_mesh(quantize_tangent_inputs(vertices),triangles);
    const auto chunks=prepare_tangent_chunks(vertices,triangles,3);
    require(chunks.size()==2);
    require(chunks[0].sourceVertices==std::vector<std::uint32_t>({0,1,2}));
    require(chunks[1].sourceVertices==std::vector<std::uint32_t>({0,2,3}));
    require(std::abs(complete.vertices[0].tangent[1])>0.01);
    for(const auto& chunk:chunks) {
        require(chunk.indices==std::vector<std::uint16_t>({0,1,2}));
        for(std::size_t i=0;i<chunk.vertices.size();++i)
            require(chunk.vertices[i].tangent==complete.vertices[chunk.tangentVertices[i]].tangent);
        require(write_vvd4(chunk.vertices,12,1).size()==256);
    }
    auto mirrored=vertices; mirrored[3].uv={2,1};
    const auto split=prepare_tangent_chunks(mirrored,triangles,3);
    require(split[0].vertices[0].tangent[3]==1&&split[1].vertices[0].tangent[3]==-1);
    require(split[1].tangentVertices==std::vector<std::uint32_t>({4,5,3}));
    rejects([&]{prepare_tangent_chunks(vertices,triangles,3,5);}); // 4 complete, 6 retained
    require(prepare_tangent_chunks(vertices,triangles,3,6).size()==2);
    rejects([&]{prepare_tangent_chunks(vertices,triangles,2);});
    rejects([&]{prepare_tangent_chunks(vertices,triangles,65537);});
    rejects([&]{prepare_tangent_chunks(vertices,triangles,3,0);});
    const auto rounded=quantize_tangent_inputs(vertices);
    require(rounded[3].uv[1]==double(float(0.8)));
    require(rounded[3].uv[1]!=vertices[3].uv[1]);
    require(quantize_tangent_inputs(rounded)[3].uv==rounded[3].uv);
    auto overflow=vertices; overflow[0].position[0]=std::numeric_limits<double>::max();
    rejects([&]{quantize_tangent_inputs(overflow);});
    overflow=vertices; overflow[0].normal[0]=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{quantize_tangent_inputs(overflow);});
    // Valid in double, but the first edge disappears in the actual binary32 vertex pool.
    auto collapsed=vertices;
    collapsed[0].position={16777216,0,0}; collapsed[1].position={16777217,0,0};
    collapsed[2].position={16777216,1,0}; collapsed.resize(3);
    require(generate_tangent_mesh(collapsed,{{0,1,2}}).vertices.size()==3);
    require(!prepare_tangent_chunks(collapsed,{{0,1,2}}).empty());
    collapsed={vertex(0,0,16777216,0),vertex(1,0,16777217,0),vertex(0,1,16777216,1)};
    require(generate_tangent_mesh(collapsed,{{0,1,2}}).vertices.size()==3);
    // UV collapse after binary32 quantization uses the orthogonal fallback.
    require(!prepare_tangent_chunks(collapsed,{{0,1,2}}).empty());
    // Real uint16 upper boundary, with one shared origin and 65535 unique fan vertices.
    vertices.clear(); vertices.push_back(vertex(0,0,0,0));
    std::vector<std::array<std::uint32_t,3>> fan;
    for(std::uint32_t i=1;i<=65535;++i) {
        const double angle=double(i)*0.00005;
        vertices.push_back(vertex(std::cos(angle),std::sin(angle),std::cos(angle),std::sin(angle)));
        if(i>1) fan.push_back({0,i-1,i});
    }
    auto boundary=prepare_tangent_chunks(vertices,fan);
    require(boundary.size()==1&&boundary[0].vertices.size()==65536);
    require(boundary[0].indices.back()==65535);
    vertices.push_back(vertex(-1,-0.2,-1,-0.2)); fan.push_back({0,65535,65536});
    boundary=prepare_tangent_chunks(vertices,fan);
    require(boundary.size()==2&&boundary[1].vertices.size()==3);
    require(boundary[1].sourceVertices==std::vector<std::uint32_t>({0,65535,65536}));
}
