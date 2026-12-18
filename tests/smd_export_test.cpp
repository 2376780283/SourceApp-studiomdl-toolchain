#include "model_toolchain/smd_export.h"
#include "model_toolchain/document.h"
#include "model_toolchain/animation_decode.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=3)throw std::runtime_error("arguments");
    auto built=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!built.ok())throw std::runtime_error("fixture");
    auto source=built.document.models[0].geometry;
    source.bones[0].name="root with spaces";
    source.triangleMaterials[0]="material with spaces";
    const auto bytes=write_smd(source);
    {std::ofstream file(argv[2],std::ios::binary);file<<bytes;if(!file)throw std::runtime_error("write");}
    std::vector<Diagnostic> diagnostics;const auto parsed=parse_smd(argv[2],diagnostics);
    if(!diagnostics.empty()||write_smd(parsed)!=bytes||write_smd(source,bytes.size())!=bytes)
        throw std::runtime_error("SMD roundtrip differs");
    auto clip=built.document.sequences[0];clip.frames.clear();
    for(int f=0;f<300;++f){auto frame=source.skeleton[0];frame.time=f;frame.poses[0].x+=f*0.01;clip.frames.push_back(frame);}
    clip.bones=source.bones;
    const auto decoded=decode_animation(source,encode_animation(source,clip),clip.name,30,false);
    SmdDocument animation;animation.bones=decoded.bones;animation.skeleton=decoded.frames;
    const auto animationText=write_smd(animation);
    {std::ofstream file(argv[2],std::ios::binary);file<<animationText;if(!file)throw std::runtime_error("write");}
    diagnostics.clear();const auto roundtrip=parse_smd(argv[2],diagnostics);
    if(!diagnostics.empty()||roundtrip.skeleton.size()!=300||write_smd(roundtrip)!=animationText)
        throw std::runtime_error("animation SMD roundtrip differs");
    auto reject=[](auto f){try{f();}catch(const std::runtime_error&){return;}throw std::runtime_error("invalid accepted");};
    reject([&]{write_smd(source,bytes.size()-1);});
    const auto pcQuoted=write_smd(source,8*1024*1024,SmdMaterialSyntax::PcRawLine);
    if(pcQuoted.find("triangles\n\"material with spaces\"\n")==std::string::npos)
        throw std::runtime_error("PC quoted material differs");
    {std::ofstream file(argv[2],std::ios::binary);file<<pcQuoted;if(!file)throw std::runtime_error("write");}
    std::vector<Diagnostic> pcDiagnostics;
    const auto pcRoundtrip=parse_smd(argv[2],pcDiagnostics);
    if(!pcDiagnostics.empty()||pcRoundtrip.triangleMaterials!=source.triangleMaterials)
        throw std::runtime_error("PC quoted material roundtrip differs");
    auto pc=source;pc.triangleMaterials[0]="models/test/material";
    const auto pcText=write_smd(pc,8*1024*1024,SmdMaterialSyntax::PcRawLine);
    if(pcText.find("triangles\nmodels/test/material\n")==std::string::npos)throw std::runtime_error("PC raw material differs");
    for(const auto& name:{std::string("end"),std::string("foo//bar"),std::string("NULL.TGA"),std::string("debug/debugempty"),std::string(260,'a'),std::string("foo\nbar")}) {
        pc.triangleMaterials[0]=name;
        reject([&]{write_smd(pc,8*1024*1024,SmdMaterialSyntax::PcRawLine);});
    }
    auto bad=source;bad.bones[0].name="broken\"name";reject([&]{write_smd(bad);});
    bad=source;bad.vertices[0].weights[0].second=0;reject([&]{write_smd(bad);});
    bad=source;bad.triangleMaterials.clear();reject([&]{write_smd(bad);});
    bad=source;bad.bones[1].name="ROOT WITH SPACES";reject([&]{write_smd(bad);});
}
