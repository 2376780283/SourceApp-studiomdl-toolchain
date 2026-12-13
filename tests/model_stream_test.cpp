#include "model_toolchain/model_stream.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("stream assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    require(argc==2);
    auto parsed=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(parsed.ok());
    auto doc=parsed.document;
    doc.models.push_back(doc.models[0]); doc.models[1].name="second";
    for(auto& v:doc.models[1].geometry.vertices) v.x+=10;
    const auto stream=prepare_model_stream(doc,SmdUvPolicy::FlipV,3);
    require(stream.vertices.size()==12&&stream.bodies.size()==2);
    const auto& second=stream.bodies[1];
    require(second.firstVertex==6&&second.vertexCount==6);
    require(second.vertexByteOffset==288&&second.tangentByteOffset==96);
    require(second.blocks[1].firstVertex==3); // body-relative, not global
    require(second.blocks[1].sourceVertices==std::vector<std::uint32_t>({0,2,5}));
    require((stream.bodies[0].bindBounds.minimum==std::array<double,3>{0,0,0}));
    require((stream.bodies[0].bindBounds.maximum==std::array<double,3>{1,1,0}));
    require((second.bindBounds.minimum==std::array<double,3>{10,0,0}));
    require((stream.bindBounds.maximum==std::array<double,3>{11,1,0}));
    require(stream.bindBounds.minimum==stream.bodies[0].bindBounds.minimum);
    require(validate_model_stream(stream,1).byteLength==832);
    auto corrupt=stream;
    corrupt.bodies[1].firstVertex=5;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[1].vertexByteOffset=6;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[1].tangentByteOffset=288;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].blocks[1].firstVertex=2;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].blocks[0].indices[0]=65535;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].blocks[0].indices={0,0,0};
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].blocks[0].sourceVertices.pop_back();
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].materialIds[0]=1;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.defaultSkin[0]=1;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bodies[0].bindBounds.maximum[0]+=1;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.bindBounds.minimum[0]-=1;
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.vertices.push_back(corrupt.vertices[0]);
    rejects([&]{validate_model_stream(corrupt,1);});
    corrupt=stream; corrupt.materials.push_back("unused"); corrupt.defaultSkin.push_back(1);
    rejects([&]{validate_model_stream(corrupt,1);});
    const auto bytes=write_vvd4(stream.vertices,123,1);
    const auto layout=validate_vvd4(stream.vertices,1);
    require(read_u32(bytes,layout.vertexDataStart+second.vertexByteOffset+16)==0x41200000u); // x=10
    require(read_u32(bytes,layout.tangentDataStart+second.tangentByteOffset+12)==0xbf800000u);
    require(prepare_model_stream(doc,SmdUvPolicy::FlipV,3,12).vertices.size()==12);
    rejects([&]{prepare_model_stream(doc,SmdUvPolicy::FlipV,3,11);});
    auto bad=doc; bad.models[1].geometry.bones[0].name="different";
    rejects([&]{prepare_model_stream(bad,SmdUvPolicy::FlipV);});
    bad=doc; bad.models[1].geometry.skeleton[0].poses[0].x+=1;
    rejects([&]{prepare_model_stream(bad,SmdUvPolicy::FlipV);});
    bad=doc; bad.models[1].geometry.skeleton.clear();
    rejects([&]{prepare_model_stream(bad,SmdUvPolicy::FlipV);});
    bad=doc; bad.models[1].name=bad.models[0].name;
    rejects([&]{prepare_model_stream(bad,SmdUvPolicy::FlipV);});
    rejects([&]{prepare_model_stream({},SmdUvPolicy::FlipV);});
    require(doc.models[0].geometry.vertices.size()==6);
    // Material IDs are shared across bodies, independent of local encounter order.
    doc.models[0].geometry.triangleMaterials={"z","a"};
    doc.models[1].geometry.triangleMaterials={"a","new"};
    const auto materialStream=prepare_model_stream(doc,SmdUvPolicy::Preserve,3);
    require(materialStream.materials==std::vector<std::string>({"z","a","new"}));
    require(materialStream.defaultSkin==std::vector<std::uint16_t>({0,1,2}));
    require(materialStream.bodies[0].materialIds==std::vector<std::uint32_t>({0,1}));
    require(materialStream.bodies[1].materialIds==std::vector<std::uint32_t>({1,2}));
    for(const auto& body:materialStream.bodies) {
        require(body.blocks.size()==body.materialIds.size());
        for(std::size_t i=0;i<body.blocks.size();++i)
            require(materialStream.materials[body.materialIds[i]]==body.blocks[i].material);
    }
    corrupt=materialStream;
    std::swap(corrupt.materials[0],corrupt.materials[1]);
    for(auto& body:corrupt.bodies) for(auto& id:body.materialIds) { if(id==0) id=1; else if(id==1) id=0; }
    rejects([&]{validate_model_stream(corrupt,1);}); // internally matched but noncanonical order
    const auto repeated=prepare_model_stream(doc,SmdUvPolicy::Preserve,3);
    require(repeated.materials==materialStream.materials&&repeated.defaultSkin==materialStream.defaultSkin);
    doc.models[1].geometry.triangleMaterials={"Z","z"};
    const auto exact=prepare_model_stream(doc,SmdUvPolicy::Preserve);
    require(exact.materials==std::vector<std::string>({"z","a","Z"}));
    require(exact.bodies[1].materialIds==std::vector<std::uint32_t>({2,0}));
    // Bounds exclude origin for an entirely negative model, and use binary32 positions.
    auto negative=parsed.document;
    for(auto& v:negative.models[0].geometry.vertices) { v.x-=10.0000001; v.y-=4; v.z=-2; }
    const auto bounded=prepare_model_stream(negative,SmdUvPolicy::Preserve);
    require((bounded.bindBounds.minimum==std::array<double,3>{-10,-4,-2}));
    require((bounded.bindBounds.maximum==std::array<double,3>{-9,-3,-2}));
    for(const auto& v:bounded.vertices) for(std::size_t axis=0;axis<3;++axis) {
        const auto value=double(float(v.position[axis]));
        require(value>=bounded.bindBounds.minimum[axis]&&value<=bounded.bindBounds.maximum[axis]);
    }
    require(stream.materials.size()==1&&stream.bodies[0].materialIds==std::vector<std::uint32_t>({0,0}));
}
