#pragma once
#include "texture_groups.h"
#include "model_toolchain/document.h"
#include <map>
#include <stdexcept>
namespace model_toolchain {
inline void apply_material_renames(ModelDocument& document,const std::vector<std::pair<std::string,std::string>>& renames) {
    auto fold=[](std::string value){for(auto& c:value){if(c=='\\')c='/';if(c>='A'&&c<='Z')c+=32;}return value;};
    std::map<std::string,std::string> names;
    for(const auto& model:document.models)for(const auto& name:model.geometry.triangleMaterials)names.emplace(skin_material_identity(name),name);
    for(const auto& group:document.textureGroups)for(const auto& family:group.families)for(const auto& name:family)names.emplace(skin_material_identity(name),name);
    for(const auto& rename:renames){
        const auto from=fold(rename.first),to=fold(rename.second);
        if(skin_material_identity(from)!=from||skin_material_identity(to)!=to)throw std::runtime_error("material rename requires extensionless explicit names");
        const auto source=names.find(from);if(source==names.end())throw std::runtime_error("unknown material in rename");
        if(names.count(to)&&to!=from)throw std::runtime_error("material rename creates identity collision");
        names.erase(source);names[to]=rename.second;
        auto apply=[&](std::string& name){if(skin_material_identity(name)==from)name=rename.second;};
        for(auto& model:document.models)for(auto& name:model.geometry.triangleMaterials)apply(name);
        for(auto& group:document.textureGroups)for(auto& family:group.families)for(auto& name:family)apply(name);
    }
}
}
