#include "model_toolchain/model_stream.h"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace model_toolchain {
namespace {
void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
BindVertexBounds bounds(const std::vector<VvdVertex>& vertices,std::size_t start,std::size_t count) {
    auto first=vertices.at(start).position;
    for(auto& v:first) v=static_cast<float>(v);
    BindVertexBounds result{first,first};
    for(std::size_t i=start;i<start+count;++i) for(std::size_t axis=0;axis<3;++axis) {
        const double v=static_cast<float>(vertices[i].position[axis]);
        result.minimum[axis]=std::min(result.minimum[axis],v);
        result.maximum[axis]=std::max(result.maximum[axis],v);
    }
    return result;
}
bool equal(const BindVertexBounds& a,const BindVertexBounds& b) {
    return a.minimum==b.minimum&&a.maximum==b.maximum;
}
}
VvdLayout validate_model_stream(const ModelVertexStream& stream,std::size_t boneCount) {
    const auto layout=validate_vvd4(stream.vertices,boneCount);
    require(!stream.bodies.empty()&&stream.bodies.size()<=128,"model stream body count invalid");
    require(!stream.materials.empty()&&stream.materials.size()<=32768&&stream.defaultSkin.size()==stream.materials.size(),
            "model stream material/skin count invalid");
    std::set<std::string> materials,names;
    for(std::size_t i=0;i<stream.materials.size();++i) {
        require(!stream.materials[i].empty()&&materials.insert(stream.materials[i]).second,"model stream material name invalid");
        require(stream.defaultSkin[i]==i,"model stream requires identity default skin");
    }
    std::vector<bool> encountered(stream.materials.size(),false);
    std::size_t nextMaterial=0,nextBody=0,totalIndices=0;
    for(const auto& body:stream.bodies) {
        require(!body.name.empty()&&names.insert(body.name).second,"model stream body name invalid");
        require(body.firstVertex==nextBody&&body.vertexCount>0&&body.vertexCount<=stream.vertices.size()-nextBody,
                "model stream body coverage invalid");
        require(body.vertexByteOffset==nextBody*48&&body.tangentByteOffset==nextBody*16,"model stream body byte offsets invalid");
        require(!body.blocks.empty()&&body.blocks.size()<=body.vertexCount&&body.materialIds.size()==body.blocks.size(),
                "model stream block/material count invalid");
        std::size_t nextBlock=0;
        for(std::size_t b=0;b<body.blocks.size();++b) {
            const auto& block=body.blocks[b]; const auto id=body.materialIds[b];
            require(id<stream.materials.size()&&block.material==stream.materials[id],"model stream block material invalid");
            if(!encountered[id]) {
                require(id==nextMaterial,"model stream material encounter order invalid");
                encountered[id]=true; ++nextMaterial;
            }
            require(block.firstVertex==nextBlock&&block.vertexCount>0&&block.vertexCount<=65536&&
                    block.vertexCount<=body.vertexCount-nextBlock,"model stream block coverage invalid");
            require(block.sourceVertices.size()==block.vertexCount&&block.tangentVertices.size()==block.vertexCount,
                    "model stream provenance shape invalid");
            require(!block.indices.empty()&&block.indices.size()%3==0&&block.indices.size()<=1000000-totalIndices,
                    "model stream index count/budget invalid");
            totalIndices+=block.indices.size();
            std::vector<bool> used(block.vertexCount,false);
            for(auto index:block.indices) {
                require(index<block.vertexCount,"model stream local index outside block"); used[index]=true;
            }
            require(std::all_of(used.begin(),used.end(),[](bool v){return v;}),"model stream unused block vertex");
            nextBlock+=block.vertexCount;
        }
        require(nextBlock==body.vertexCount,"model stream incomplete block coverage");
        require(equal(body.bindBounds,bounds(stream.vertices,nextBody,body.vertexCount)),"model stream body bounds differ");
        nextBody+=body.vertexCount;
    }
    require(nextBody==stream.vertices.size(),"model stream incomplete body coverage");
    require(nextMaterial==stream.materials.size(),"model stream unused material");
    require(equal(stream.bindBounds,bounds(stream.vertices,0,stream.vertices.size())),"model stream overall bounds differ");
    return layout;
}
}
