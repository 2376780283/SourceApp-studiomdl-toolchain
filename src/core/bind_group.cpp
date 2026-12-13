#include "model_toolchain/bind_group.h"
#include "model_toolchain/vtx.h"
#include "model_toolchain/vvd.h"
#include <stdexcept>
namespace model_toolchain {
ExperimentalBindGroup write_experimental_bind_group(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    const BindContainerMetadata& metadata,std::size_t paletteLimit,std::size_t budget) {
    if(!paletteLimit||paletteLimit>128) throw std::runtime_error("palette limits invalid");
    ExperimentalBindGroup result;
    result.mdl=write_mdl49_bind_container(source,prepared,properties,metadata,budget);
    auto remaining=budget-result.mdl.size();
    result.vvd=write_vvd4(prepared.stream.vertices,metadata.checksum,source.bones.size(),remaining);
    remaining-=result.vvd.size();
    const auto palettes=plan_palettes(prepared.stream,source.bones.size(),paletteLimit);
    result.vtx=write_vtx7(prepared.stream,palettes,source.bones.size(),paletteLimit,metadata.checksum,remaining);
    return result;
}
}
