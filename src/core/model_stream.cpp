#include "model_toolchain/model_stream.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <set>
#include <map>
#include <stdexcept>
#include <iterator>
#include <algorithm>

namespace model_toolchain {
namespace {
BindVertexBounds bind_bounds(const std::vector<VvdVertex>& vertices) {
    // Called only after VVD validation has established finite binary32 positions.
    auto first=vertices.at(0).position;
    for(auto& value:first) value=static_cast<float>(value);
    BindVertexBounds bounds{first,first};
    for(const auto& vertex:vertices) for(std::size_t axis=0;axis<3;++axis) {
        const double value=static_cast<float>(vertex.position[axis]);
        bounds.minimum[axis]=std::min(bounds.minimum[axis],value);
        bounds.maximum[axis]=std::max(bounds.maximum[axis],value);
    }
    return bounds;
}
void check_bind(const SmdDocument& source,const SmdDocument& master) {
    if(source.bones.empty()||source.bones.size()!=master.bones.size()||source.skeleton.empty()||
       source.skeleton[0].time!=0||source.skeleton[0].poses.size()!=source.bones.size())
        throw std::runtime_error("model stream bind skeleton missing or incompatible");
    for(std::size_t i=0;i<source.bones.size();++i) {
        const auto& b=source.bones[i]; const auto& m=master.bones[i];
        if(b.id!=int(i)||b.name.empty()||b.name!=m.name||b.parent!=m.parent||b.parent< -1||b.parent>=int(i))
            throw std::runtime_error("model stream requires matching canonical hierarchy");
        const auto& p=source.skeleton[0].poses[i]; const auto& q=master.skeleton[0].poses[i];
        if(p.bone!=int(i)||q.bone!=int(i)) throw std::runtime_error("model stream bind pose order invalid");
        const double a[]={p.x,p.y,p.z,p.rx,p.ry,p.rz}, c[]={q.x,q.y,q.z,q.rx,q.ry,q.rz};
        for(std::size_t k=0;k<6;++k)
            if(!std::isfinite(a[k])||!std::isfinite(c[k])||std::abs(a[k]-c[k])>1e-6)
                throw std::runtime_error("model stream bind poses differ");
    }
}
}
ModelVertexStream prepare_model_stream(const ModelDocument& document,SmdUvPolicy policy,
                                      std::size_t limit,std::size_t budget) {
    if(document.models.empty()||document.models.size()>128||!budget||budget>1000000)
        throw std::runtime_error("model stream body count/budget invalid");
    ModelVertexStream result;
    const auto& master=document.models[0].geometry;
    std::set<std::string> names,boneNames;
    for(const auto& bone:master.bones)
        if(!boneNames.insert(bone.name).second) throw std::runtime_error("model stream duplicate bone name");
    std::size_t totalIndices=0;
    std::map<std::string,std::uint32_t> materialIds;
    for(const auto& model:document.models) {
        if(model.name.empty()||!names.insert(model.name).second) throw std::runtime_error("model stream body name empty or duplicated");
        check_bind(model.geometry,master);
        auto materials=prepare_smd_materials(model.geometry,policy,limit,budget-result.vertices.size());
        auto pool=assemble_vertex_pool(materials,master.bones.size(),budget-result.vertices.size());
        for(const auto& block:pool.blocks) {
            if(block.indices.size()>1000000-totalIndices) throw std::runtime_error("model stream index budget exceeded");
            totalIndices+=block.indices.size();
        }
        std::vector<std::uint32_t> blockMaterialIds;
        for(const auto& block:pool.blocks) {
            auto found=materialIds.find(block.material);
            if(found==materialIds.end()) {
                // Conservative signed-short skin reference profile, not a Source parity claim.
                if(result.materials.size()>=32768) throw std::runtime_error("model stream material count exceeds skin reference profile");
                const auto id=static_cast<std::uint32_t>(result.materials.size());
                found=materialIds.emplace(block.material,id).first;
                result.materials.push_back(block.material);
                result.defaultSkin.push_back(static_cast<std::uint16_t>(id));
            }
            blockMaterialIds.push_back(found->second);
        }
        const auto first=result.vertices.size();
        result.bodies.push_back({model.name,static_cast<std::uint32_t>(first),static_cast<std::uint32_t>(pool.vertices.size()),
            static_cast<std::uint32_t>(checked_multiply(first,48)),static_cast<std::uint32_t>(checked_multiply(first,16)),std::move(pool.blocks),std::move(blockMaterialIds),bind_bounds(pool.vertices)});
        result.vertices.insert(result.vertices.end(),std::make_move_iterator(pool.vertices.begin()),std::make_move_iterator(pool.vertices.end()));
    }
    (void)validate_vvd4(result.vertices,master.bones.size());
    result.bindBounds=bind_bounds(result.vertices);
    (void)validate_model_stream(result,master.bones.size());
    return result;
}
}
