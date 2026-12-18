#include "model_toolchain/document.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <algorithm>
#include <cmath>
using namespace model_toolchain;
#define require(value) do { if(!(value)) throw std::runtime_error("frontend expectation failed at line " + std::to_string(__LINE__)); } while(false)
void put(const std::filesystem::path& path,const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path); file<<text;
}
int main(int argc,char** argv) {
    require(argc==2);
    const auto base=std::filesystem::temp_directory_path()/std::filesystem::path("toolchain-review-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup { std::filesystem::path path; ~Cleanup(){std::filesystem::remove_all(path);} } cleanup{base};
    const auto fixture=std::filesystem::path(argv[1]);
    for(const auto& name:{"triangle","shared-quad","two-bone"}) {
        const auto doc=build_document(fixture/name/"model.qc");
        require(doc.ok() && doc.document.models.size()==1 && doc.document.sequences.size()==1);
        require(doc.document.sequences[0].frames.size()==1);
    }
    std::ifstream f(fixture/"triangle/reference.smd");
    const std::string smd((std::istreambuf_iterator<char>(f)),{});
    put(base/"reference.smd",smd);
    const std::string qc="$modelname \"test.mdl\"\n$body body reference.smd\n$sequence idle reference.smd fps 24 loop\n";
    put(base/"model.qc",qc);
    auto doc=build_document(base/"model.qc"); require(doc.ok());
    require(doc.document.sequences[0].fps==24 && doc.document.sequences[0].loop);
    put(base/"model.qc",qc+"$jointsurfaceprop root metal\n$jointsurfaceprop ROOT wood\n");
    const auto jointSurface=build_document(base/"model.qc");
    require(jointSurface.ok()&&jointSurface.document.jointSurfaceProperties.size()==1&&jointSurface.document.jointSurfaceProperties[0].second=="wood");
    put(base/"model.qc",qc+"$jointcontents root grate ladder\n$jointcontents ROOT solid monster\n");
    const auto jointContents=build_document(base/"model.qc");
    require(jointContents.ok()&&jointContents.document.jointContents.size()==1&&jointContents.document.jointContents[0].second==0x02000001u);
    put(base/"model.qc",qc+"$jointcontents root unknown\n");require(!build_document(base/"model.qc").ok());
    put(base/"model.qc",qc+"$jointcontents root\n");require(!build_document(base/"model.qc").ok());
    put(base/"model.qc",qc+"$jointsurfaceprop missing metal\n");
    require(build_document(base/"model.qc").ok());
    put(base/"model.qc",qc+"$contents grate ladder monster\n");
    const auto grateContents=build_document(base/"model.qc");
    require(grateContents.ok()&&grateContents.document.contents==0x22000008u);
    put(base/"model.qc",qc+"$contents grate solid notsolid solid\n");
    const auto orderedContents=build_document(base/"model.qc");
    require(orderedContents.ok()&&orderedContents.document.contents==8u);
    put(base/"model.qc",qc+"$contents grate\n$contents solid\n");
    const auto acrossCommands=build_document(base/"model.qc");
    require(acrossCommands.ok()&&acrossCommands.document.contents==9u);
    auto bad=[&](const std::string& input) { put(base/"model.qc",input); require(!build_document(base/"model.qc").ok()); };
    put(base/"model.qc","$modelname test.mdl\n$bodygroup skirt { studio reference.smd blank }\n$sequence idle reference.smd\n");
    auto grouped=build_document(base/"model.qc");require(grouped.ok());
    require(grouped.document.bodyGroups.size()==1&&grouped.document.bodyGroups[0].options.size()==2);
    require(grouped.document.bodyGroups[0].options[1].blank&&grouped.document.bodyGroups[0].options[0].modelIndex==0);
    bad(qc+"$contents unknown\n");
    bad(qc+"$contents\n");
    bad("$modelname test.mdl\n$bodygroup skirt {}\n$sequence idle reference.smd\n");
    bad("$modelname test.mdl\n$bodygroup skirt { studio reference.smd\n$sequence idle reference.smd\n");
    bad("$modelname test.mdl\n$bodygroup skirt { unknown }\n$sequence idle reference.smd\n");
    bad(qc+"junk\n"); bad(qc+"$model bogus reference.smd\n");
    bad("$modelname\n$body body reference.smd\n");
    bad(qc+"$sequence extra reference.smd fps 30garbage\n");
    bad(qc+"$sequence extra reference.smd unknown\n");
    put(base/"model.qc",qc+"$sequence extra reference.smd {}\n");
    auto emptyBlock=build_document(base/"model.qc");require(emptyBlock.ok());
    put(base/"model.qc",qc+"$animation motion reference.smd\n$sequence alias motion\n");
    auto referenceGraph=check_qc(base/"model.qc");require(referenceGraph.ok());
    const auto& referenceEdge=referenceGraph.project.dependencyEdges.back();
    require(referenceEdge.kind=="animation-reference"&&referenceEdge.requested=="motion"&&referenceEdge.line==5);
    require(referenceEdge.selected==std::filesystem::canonical(base/"reference.smd"));
    require(emptyBlock.document.sequences.size()==2&&emptyBlock.document.sequences[1].fps==30&&!emptyBlock.document.sequences[1].loop);
    bad(qc+"$include model.qc\n");
    bad(qc+"$include ../outside.qci\n");
    bad(qc+"$sequence extra reference.smd fps nan\n");
    put(base/"sub/part.qci","$body body reference.smd\n");
    put(base/"model.qc","$modelname test.mdl\n$include sub/part.qci\n$sequence idle reference.smd\n");
    require(build_document(base/"model.qc").ok());
    // Source-directory stack persists through includes; include itself remains root-relative.
    put(base/"assets/reference.smd",smd);
    put(base/"assets/nested/reference.smd",smd);
    put(base/"paths.qci","$pushd nested\n$body body reference.smd\n$popd\n");
    put(base/"model.qc","$modelname test.mdl\n$cd assets\n$include paths.qci\n$sequence idle reference.smd\n$popd\n$cdmaterials first second \"\"\n");
    std::filesystem::remove(base/"reference.smd");
    auto paths=build_document(base/"model.qc");require(paths.ok());
    require(paths.document.materials.size()==3&&paths.document.materials[2].path.empty());
    require(paths.document.models[0].path.find("nested")!=std::string::npos);
    put(base/"reference.smd","invalid root decoy\n");
    require(build_document(base/"model.qc").ok());
    put(base/"reference.smd",smd);
    // Identical relative names in distinct directories must not be deduplicated.
    auto shifted=smd.substr(0,smd.find("triangles"));
    shifted.replace(shifted.find("0 0 0 0 0 0 0"),13,"0 1 2 3 0 0 0");
    put(base/"assets/reference.smd",shifted);
    auto distinct=build_document(base/"model.qc");require(distinct.ok());
    require(distinct.document.sequences[0].frames[0].poses[0].y==2);
    const auto checkedPaths=check_qc(base/"model.qc");require(checkedPaths.ok());
    require(checkedPaths.project.sources[0].resolvedPath!=checkedPaths.project.sources[1].resolvedPath);
    for(const auto& source:checkedPaths.project.sources)
        require(std::find(checkedPaths.project.dependencies.begin(),checkedPaths.project.dependencies.end(),source.resolvedPath)!=checkedPaths.project.dependencies.end());
    require(std::find(checkedPaths.project.dependencies.begin(),checkedPaths.project.dependencies.end(),base/"reference.smd")==checkedPaths.project.dependencies.end());
    put(base/"assets/reference.smd","invalid selected source\n");
    require(!build_document(base/"model.qc").ok());
    put(base/"assets/reference.smd",smd);
    std::filesystem::resize_file(base/"assets/reference.smd",129*1024*1024);
    const auto oversized=check_qc(base/"model.qc");require(!oversized.ok());
    require(std::any_of(oversized.diagnostics.begin(),oversized.diagnostics.end(),[](const auto& d) {
        return d.message=="project source byte budget exceeded";
    }));
    put(base/"assets/reference.smd",smd);
    bad(qc+"$cd assets\n$cd assets\n");
    bad(qc+"$pushd ../outside\n");
    bad(qc+"$cd ../outside\n");
    std::filesystem::create_directory_symlink(base.parent_path(),base/"escape");
    bad(qc+"$pushd escape\n");
    std::string deep=qc;for(int i=0;i<32;++i)deep+="$pushd .\n";bad(deep);
    put(base/"sub/flags.qci","$AMBIENTBOOST\n$OBSOLETE\n");
    put(base/"model.qc",qc+"$include sub/flags.qci\n");
    auto includedFlags=build_document(base/"model.qc");
    require(includedFlags.ok()&&includedFlags.document.headerFlags==0x10200);
    for(const auto* commands:{"$mostlyopaque $opaque $mostlyopaque","$opaque $mostlyopaque"}) {
        put(base/"model.qc",qc+commands+"\n");auto flags=build_document(base/"model.qc");
        require(flags.ok()&&flags.document.headerFlags==4);
    }
    put(base/"variables.qci","$definevariable Mesh reference\n$definevariable Output test\n");
    put(base/"model.qc","$include variables.qci\n$modelname $OUTPUT$.mdl\n$body body $mesh$.smd\n$sequence idle $Mesh$.smd\n");
    auto variables=build_document(base/"model.qc");require(variables.ok());
    require(variables.document.modelName=="test.mdl");
    put(base/"macros.qci",R"QC($definemacro makebody name file \\
$body $name$ $file$
$definemacro makesequence name file \\
$sequence $name$ $file$ fps 25
)QC");
    put(base/"model.qc","$include variables.qci\n$include macros.qci\n$modelname $Output$.mdl\n$MAKEBODY body $mesh$.smd\n$makesequence idle reference.smd\n");
    auto macro=build_document(base/"model.qc");require(macro.ok());
    require(macro.document.sequences[0].fps==25);
    put(base/"model.qc",R"QC($definemacro project file \\
$modelname macro.mdl \\
$body body $file$ \\
$sequence idle $file$
$project reference.smd
)QC");
    require(build_document(base/"model.qc").ok());
    bad(qc+"$definevariable name\n");
    bad(qc+"$cdmaterials $missing$\n");
    bad(qc+"$definemacro recurse \\\\\n$recurse\n$recurse\n");
    put(base/"model.qc","$scale 2\n"+qc+"$scale 3\n$sequence cached reference.smd\n");
    const auto scaled=build_document(base/"model.qc");require(scaled.ok());
    require(scaled.document.models[0].geometry.vertices[1].x==2);
    require(scaled.document.sequences.size()==2);
    bad("$scale 0\n"+qc);
    bad("$scale -1\n"+qc);
    put(base/"model.qc","$origin 1 2 3 0\n"+qc);
    const auto origin=build_document(base/"model.qc");require(origin.ok());
    require(origin.document.models[0].geometry.vertices[0].x==-1);
    require(origin.document.models[0].geometry.skeleton[0].poses[0].y==-2);
    put(base/"model.qc","$upaxis y\n"+qc);
    const auto yUp=build_document(base/"model.qc");require(yUp.ok());
    require(std::abs(yUp.document.models[0].geometry.vertices[2].z-1)<1e-12);
    bad("$upaxis bogus\n"+qc);
    put(base/"model.qc",qc+"$origin 1 2 3\n$body cached reference.smd\n$sequence adjusted reference.smd\n");
    const auto cachedTransform=build_document(base/"model.qc");require(cachedTransform.ok());
    require(cachedTransform.document.models[1].geometry.vertices[0].x==0);
    require(cachedTransform.document.sequences[1].frames[0].poses[0].x==-1);
    put(base/"model.qc",qc+"$renamebone ROOT renamed\n$renamebone renamed chained\n");
    const auto renamed=build_document(base/"model.qc");require(renamed.ok());
    require(renamed.document.models[0].geometry.bones[0].name=="renamed");
    require(renamed.document.sequences[0].bones[0].name=="renamed");
    const auto content=base/"search";
    std::filesystem::create_directories(content/"first");
    std::filesystem::create_directories(content/"second");
    put(content/"second/mesh.smd",smd);
    put(content/"second/shared.qci","$body body mesh.smd\n$sequence idle mesh.smd\n");
    put(content/"first/model.qc","$modelname search.mdl\n$include shared.qci\n");
    ProjectSearchOptions search{{content/"first",content/"second"}};
    require(build_document(content/"first/model.qc",32,search).ok());
    const auto graph=check_qc(content/"first/model.qc",32,search);require(graph.ok());
    require(graph.project.dependencyEdges.size()==3);
    require(graph.project.dependencyEdges[0].selected==content/"second/shared.qci");
    require(graph.project.dependencyEdges[1].selected==content/"second/mesh.smd");
    require(graph.project.dependencyEdges[1].from==content/"second/shared.qci");
    require(!build_document(content/"first/model.qc").ok());
    put(content/"first/mesh.smd","invalid first match\n");
    require(!build_document(content/"first/model.qc",32,search).ok());
    std::filesystem::remove(content/"first/mesh.smd");
    std::filesystem::create_symlink(base/"reference.smd",content/"first/mesh.smd");
    require(!build_document(content/"first/model.qc",32,search).ok());
    auto invalidSmd=[&](const std::string& text) { put(base/"bad.smd",text); std::vector<Diagnostic> d; parse_smd(base/"bad.smd",d); require(!d.empty()); };
    invalidSmd(""); invalidSmd("version 1 nodes"); invalidSmd(smd+"junk");
    // Every byte truncation must reject without reading beyond the token vector.
    for(std::size_t i=smd.find("triangles")+1;i<smd.rfind("end");++i) invalidSmd(smd.substr(0,i));
    auto replace=[&](const std::string& from,const std::string& to) { auto text=smd; auto i=text.find(from); require(i!=std::string::npos); text.replace(i,from.size(),to); return text; };
    invalidSmd(replace("0 \"root\" -1","0 \"root\" 0"));
    invalidSmd(replace("0 0 0 0 0 0 0","0 nan 0 0 0 0 0"));
    invalidSmd(replace("1 0 1\n","1 0 0.5\n"));
    invalidSmd(replace("1 0 1\n","3 0 1\n"));
    invalidSmd(replace("time 0","time 1"));
    invalidSmd(replace("0 0 0 0 0 0 0","2 0 0 0 0 0 0"));
    // Animation-only SMD, multiple retained poses, and mismatched hierarchy.
    const auto animation=smd.substr(0,smd.find("triangles"));
    put(base/"anim.smd",animation);
    put(base/"model.qc","$modelname test.mdl\n$body body reference.smd\n$sequence idle anim.smd fps 12\n");
    require(build_document(base/"model.qc").ok());
    auto twoFrames=animation;
    const auto end=twoFrames.rfind("end");
    twoFrames.insert(end,"time 1\n0 1 2 3 0 0 0\n");
    put(base/"anim.smd",twoFrames);
    auto animated=build_document(base/"model.qc"); require(animated.ok());
    require(animated.document.sequences[0].frames.size()==2);
    require(animated.document.sequences[0].frames[1].poses[0].y==2);
    auto changed=animation; changed.replace(changed.find("root"),4,"different");
    put(base/"anim.smd",changed); require(!build_document(base/"model.qc").ok());
    // IDs need not be dense or match between independent SMD sources.
    put(base/"reference.smd",smd);
    auto remapped=animation;
    remapped.replace(remapped.find("0 \"root\""),1,"42");
    remapped.replace(remapped.find("0 0 0 0 0 0 0"),1,"42");
    put(base/"anim.smd",remapped);
    auto mapped=build_document(base/"model.qc"); require(mapped.ok());
    require(mapped.document.sequences[0].bones[0].id==0);
    require(mapped.document.sequences[0].frames[0].poses[0].bone==0);
    require(mapped.document.models[0].geometry.vertices[0].weights[0].first==0);
    auto differentBind=smd;
    differentBind.replace(differentBind.find("0 0 0 0 0 0 0"),13,"0 1 0 0 0 0 0");
    put(base/"other.smd",differentBind);
    put(base/"model.qc",qc+"$body other other.smd\n");
    require(!build_document(base/"model.qc").ok());
    // A truncated record must not consume the next line as missing numeric fields.
    invalidSmd(replace("0 0 0 0 0 0 0","0 0 0\n0 0 0 0"));
    invalidSmd(replace("1 0 1\n","1 0\n1\n"));
    invalidSmd(std::string(65537,' ')+smd);
    invalidSmd("/* multiline\ncomment */\n"+smd);
    put(base/"line-probe.smd","\n\n// comment\nversion nope\n");
    std::vector<Diagnostic> lineDiagnostics;
    parse_smd(base/"line-probe.smd",lineDiagnostics);
    require(lineDiagnostics.size()==1&&lineDiagnostics[0].line==4);
    put(base/"line-probe.smd","\r\n// comment\r\n"+smd+"\n// final comment");
    lineDiagnostics.clear();
    auto lineProbe=parse_smd(base/"line-probe.smd",lineDiagnostics);
    require(lineDiagnostics.empty()&&lineProbe.triangles==1);
    require(!build_document(base/"nonexistent.qc").ok());
    std::cout<<"Frontend contracts, source documents and malformed/truncated input checks passed\n";
}
