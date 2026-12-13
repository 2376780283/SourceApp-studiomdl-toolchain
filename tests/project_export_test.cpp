#include "model_toolchain/project_export.h"
#include "model_toolchain/animated_group.h"
#include "model_toolchain/group_read.h"
#include "model_toolchain/binary.h"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=3)throw std::runtime_error("arguments");
    const std::filesystem::path destination(argv[2]);
    if(!std::filesystem::create_directory(destination))throw std::runtime_error("test destination exists");
    try {
        const auto source=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
        if(!source.ok())throw std::runtime_error("source fixture");
        auto doc=source.document;doc.surfaceProperty="metal";doc.contents=0x22000008u;doc.jointSurfaceProperties={{"root","metal"},{"child","rubber"}};doc.jointContents={{"root",0x20000008u}};doc.materials={{"models/test/"},{""}};doc.sequences[0].loop=true;doc.sequences[0].fps=24;
        auto second=doc.sequences[0];second.name="second clip";second.fps=59.94;second.loop=false;doc.sequences.push_back(second);
        auto body=doc.models[0];body.name="second body";doc.models.push_back(body);
        doc.bodyGroups.push_back({"second body",{{false,1}}});
        const BindContainerMetadata meta{"test/roundtrip.mdl","default",{"models/test/",""},123,MdlModelProfile::Legacy148};
        const std::vector<BindBoneProperties> props(2,{0,1,"default"});
        const auto original=write_experimental_animated_group(doc,props,meta,true,2);
        if(read_u32(original.mdl,296)!=doc.contents)throw std::runtime_error("MDL contents field differs");
        const auto boneBase=read_u32(original.mdl,160);
        if(read_u32(original.mdl,boneBase+180)!=0x20000008u||read_u32(original.mdl,boneBase+216+180)!=0x20000008u)throw std::runtime_error("MDL joint contents inheritance differs");
        auto readText=[&](std::size_t owner){std::string text;auto at=owner+read_u32(original.mdl,owner+176);while(original.mdl.at(at))text+=char(original.mdl[at++]);return text;};
        if(readText(boneBase)!="metal"||readText(boneBase+216)!="rubber")throw std::runtime_error("MDL joint surface properties differ");
        const auto files=export_experimental_project(original);
        const auto customQc=std::find_if(files.begin(),files.end(),[](const auto& file){return file.name=="model.qc";});
        if(customQc==files.end())throw std::runtime_error("custom QC absent");
        if(customQc->text.find(std::string("$surfaceprop ")+char(34)+"metal"+char(34)+"\n")==std::string::npos||
           customQc->text.find("$contents grate notsolid ladder monster\n")==std::string::npos||
           customQc->text.find("$jointsurfaceprop \"root\" \"metal\"\n")!=std::string::npos||
           customQc->text.find("$jointsurfaceprop \"child\" \"rubber\"\n")==std::string::npos||
           customQc->text.find("$jointcontents \"root\" grate notsolid ladder\n")==std::string::npos)
            throw std::runtime_error(std::string("custom model properties not recovered: ")+customQc->text.substr(0,300));
        bool rejected=false;
        std::size_t total=0;for(const auto& file:files)total+=file.text.size();
        export_experimental_project(original,total);
        rejected=false;
        try{export_experimental_project(original,total-1);}catch(const std::runtime_error&){rejected=true;}
        if(!rejected)throw std::runtime_error("QC and SMD did not share output budget");
        // A small binary skin table can expand to megabytes of quoted names.
        // A tiny output budget must reject during QC construction.
        auto expanded=doc;TextureGroup skins;skins.name="expanded";
        for(unsigned i=0;i<128;++i)skins.families.push_back({"variant/"+std::to_string(i)+std::string(2100,'x')});
        expanded.textureGroups={skins};
        rejected=false;
        try{export_experimental_project(write_experimental_animated_group(expanded,props,meta,true,2),1024);}
        catch(const std::runtime_error& e){rejected=std::string(e.what())=="project export byte budget exceeded";}
        if(!rejected)throw std::runtime_error("expanded skin QC exceeded budget");
        for(const auto& file:files)if(file.name=="body_0.smd") {
            const auto marker=file.text.find("triangles\n");
            if(marker==std::string::npos||file.text[marker+10]=='"')throw std::runtime_error("PC material unexpectedly quoted");
        }
        for(const auto& file:files){std::ofstream out(destination/file.name,std::ios::binary);out<<file.text;out.close();if(!out)throw std::runtime_error("write failed");}
        const auto built=build_document(destination/"model.qc");
        if(!built.ok()||built.document.modelName!=meta.name||built.document.materials.size()!=2||built.document.materials[1].path!=""||built.document.models.size()!=2||
           built.document.sequences.size()!=2||built.document.sequences[1].name!="second clip"||built.document.sequences[1].fps!=static_cast<double>(59.94f)||
           built.document.materials[0].path!="models/test/"||built.document.surfaceProperty!="metal"||built.document.contents!=doc.contents||built.document.jointSurfaceProperties.size()!=1||built.document.jointSurfaceProperties[0]!=std::make_pair(std::string("child"),std::string("rubber"))||!built.document.sequences[0].loop||built.document.sequences[0].fps!=24)
            throw std::runtime_error("exported QC differs");
        const auto rebuilt=write_experimental_animated_group(built.document,props,meta,true,2);
        if(read_u32(rebuilt.mdl,296)!=doc.contents)throw std::runtime_error("contents rebuild differs");
        auto solidAndGrate=doc;solidAndGrate.contents|=1u;
        rejected=false;
        try{export_experimental_project(write_experimental_animated_group(solidAndGrate,props,meta,true,2));}
        catch(const std::runtime_error& e){rejected=std::string(e.what())=="project export contents combination is not representable in QC";}
        if(!rejected)throw std::runtime_error("unrepresentable contents combination was exported");
        const auto a=read_experimental_group_geometry(original),z=read_experimental_group_geometry(rebuilt);
        if(a.size()!=z.size())throw std::runtime_error("body count differs");
        for(std::size_t b=0;b<a.size();++b) {
            const auto& x=a[b].geometry;const auto& y=z[b].geometry;
            if(x.vertices.size()!=y.vertices.size()||x.triangleMaterials!=y.triangleMaterials)throw std::runtime_error("geometry differs");
            for(std::size_t i=0;i<x.vertices.size();++i) {
                const auto& v=x.vertices[i];const auto& w=y.vertices[i];
                for(auto delta:{v.x-w.x,v.y-w.y,v.z-w.z,v.nx-w.nx,v.ny-w.ny,v.nz-w.nz,v.u-w.u,v.v-w.v})
                    if(std::abs(delta)>1e-6)throw std::runtime_error("vertex roundtrip differs");
                if(v.weights!=w.weights)throw std::runtime_error("weights roundtrip differs");
            }
        }
        const auto originalClips=read_experimental_group_animations(original),rebuiltClips=read_experimental_group_animations(rebuilt);
        for(std::size_t i=0;i<originalClips.size();++i) {
            if(originalClips[i].frames.size()!=rebuiltClips[i].frames.size())throw std::runtime_error("frames differ");
            for(std::size_t f=0;f<originalClips[i].frames.size();++f)for(std::size_t b=0;b<props.size();++b) {
                const auto& x=originalClips[i].frames[f].poses[b];const auto& y=rebuiltClips[i].frames[f].poses[b];
                for(auto delta:{x.x-y.x,x.y-y.y,x.z-y.z,x.rx-y.rx,x.ry-y.ry,x.rz-y.rz})
                    if(std::abs(delta)>1e-5)throw std::runtime_error("animation roundtrip differs");
            }
        }
        for(const auto& file:files)std::filesystem::remove(destination/file.name);
        std::filesystem::remove(destination);
    }catch(...){std::filesystem::remove_all(destination);throw;}
}
