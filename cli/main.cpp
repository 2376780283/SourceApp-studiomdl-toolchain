#include "model_toolchain/document.h"
#include "model_toolchain/physics.h"
#include "model_toolchain/sdk2013.h"
#include "model_toolchain/animated_group.h"
#include "model_toolchain/project_export.h"
#include "model_toolchain/pc_project.h"
#include "model_toolchain/pc_ani.h"
#include "model_toolchain/pc_pose_project.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/resource_group.h"
#include "model_toolchain/delta_pose.h"
#include "model_toolchain/smd_export.h"
#include <fstream>
#include <iostream>
#include <string_view>
#include <filesystem>
#include <map>
#include <optional>
#include <cstdlib>
namespace {
struct CommandSpec {
    std::string_view name;
    int arguments;
    std::string_view usage;
    std::string_view description;
};
constexpr CommandSpec commands[] = {
    {"experimental-rebuild-physics-sdk2013",6,"experimental-rebuild-physics-sdk2013 <original.mdl> <original.phy> <generated.mdl> <generated.vvd> <generated.vtx> <new-directory>","Preserve audited bind-compatible physics and emit SDK2013 four-file group; engine test required"},
    {"experimental-export-sdk2013",4,"experimental-export-sdk2013 <generated.mdl> <generated.vvd> <generated.vtx> <new-directory>","Convert validated generated group to MDL48/VTX25/27; no physics"},
    {"experimental-decompile-csgo",4,"experimental-decompile-csgo <model.mdl> <model.vvd> <model.dx90.vtx> <new-directory>","Explicit CSGO MDL49/model148 VTX33/35 geometry extraction; partial only"},
    {"experimental-rebuild-physics", 6, "experimental-rebuild-physics <original.mdl> <original.phy> <rebuilt.mdl> <rebuilt.vvd> <rebuilt.vtx> <new-directory>", "Preserve validated existing IVP physics only for unchanged named bind spaces; remap bones and finalize checksums"},
    {"experimental-check-ragdoll", 2, "experimental-check-ragdoll <model.mdl> <model.phy>", "Audit PC ragdoll solids, constraints and MDL physicsbone linkage; not engine qualification"},
    {"experimental-export-phy-local", 2, "experimental-export-phy-local <model.mdl> <model.phy>", "Export validated IVP hull triangles as physics-local OBJ to stdout; no coordinate or bone placement conversion"},
    {"experimental-compose-delta", 3, "experimental-compose-delta <pre|post> <base-pose.smd> <delta.smd>", "Compose full-weight engine-local pose-only SMD to stdout; explicit single-frame base"},
    {"experimental-inspect-group", 1, "experimental-inspect-group <model.mdl>", "Inventory same-stem companions; bounded VTX/PHY structure, not engine qualification"},
    {"profile", 0, "profile", "Show the experimental format profile"},
    {"check", 1, "check <file.qc>", "Check a controlled QC/SMD project; no model output"},
    {"experimental-check-ani", 2, "experimental-check-ani <model.mdl> <model.ani>", "Check external animation structure only"},
    {"experimental-export-ani", 3, "experimental-export-ani <model.mdl> <model.ani> <new-directory>", "Export partial local poses; sequence semantics are not recovered"},
    {"experimental-build", 2, "experimental-build <file.qc> <new-directory>", "Write an experimental model group; not engine-qualified"},
    {"experimental-decompile", 4, "experimental-decompile <model.mdl> <model.vvd> <model.dx90.vtx> <new-directory>", "Export a partial project from explicitly selected companions"},
};
struct CompatibleBuildOptions {
    std::filesystem::path qc;
    std::filesystem::path output;
    model_toolchain::ProjectSearchOptions search;
};

std::optional<CompatibleBuildOptions> parseCompatibleBuild(int argc, char** argv, std::string& error) {
    CompatibleBuildOptions result;
    std::vector<std::string> positional;
    bool options=true;
    const std::map<std::string,std::string> unsupported={{
        {"-a","normal blending angle is not implemented by the generated-profile writer"},
        {"-f","triangle flipping is not implemented"}, {"-h","hitbox dump mode is not implemented"},
        {"-n","normal tagging is not implemented"}, {"-r","reversed-face tagging is not implemented"},
        {"-t","texture replacement is not implemented"}, {"-game","use --content-root for explicit dependency roots"},
        {"-basedir","filesystem environment emulation is not implemented"}, {"-vproject","filesystem environment emulation is not implemented"},
        {"-insert_search_path","filesystem environment emulation is not implemented"}, {"-x360","Xbox 360 output profile is not implemented"},
        {"-nox360","platform selection is not implemented"}, {"-minlod","LOD truncation is not implemented"},
        {"-striplods","LOD stripping is not implemented"}, {"-fullcollide","collision build option is not implemented"},
        {"-checklengths","bone length diagnostics are not implemented"}, {"-definebones","definebones output mode is not implemented"},
        {"-overridedefinebones","definebone override behavior is not implemented"}, {"-preview","preview build profile is not implemented"},
        {"-makefile","makefile mode is not implemented"}, {"-verify","verify-only mode is not implemented"},
        {"-stripmodel","binary strip mode is not implemented"}, {"-stripvhv","VHV strip mode is not implemented"},
        {"-vsi","VSI generation mode is not implemented"}, {"-mdlreport","MDL report mode is not implemented"},
        {"-mdlreportspreadsheet","MDL report mode is not implemented"}, {"-PrintSurfaceProps","surface-property report mode is not implemented"},
        {"-dumpmaterials","material dump mode is not implemented"}, {"-perf","perf report mode is not implemented"},
        {"-printbones","bone report mode is not implemented"}, {"-printgraph","transition graph report mode is not implemented"},
        {"-d","GLView dump mode is not implemented"}, {"-nop4","Perforce mode does not apply to this CLI"},
        {"-ihvtest","IHV test mode is not implemented"}, {"-allowdebug","unsupported compatibility flag"},
        {"-quiet","quiet-mode behavior is not implemented"}, {"-verbose","verbose-mode behavior is not implemented"},
        {"-i","warning suppression behavior is not implemented"}, {"-nowarnings","warning suppression behavior is not implemented"},
        {"-maxwarnings","warning limit behavior is not implemented"}
    }};
    for(int i=1;i<argc;++i){
        std::string value=argv[i];
        if(options&&value.size()>2&&value[0]=='-')for(auto& c:value)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
        if(options&&value=="--help"){error.clear();return std::nullopt;}
        if(options&&value=="--"){options=false;continue;}
        if(options&&value=="--content-root"){
            if(i+1>=argc||argv[i+1][0]=='-'||result.search.contentRoots.size()>=10){error="--content-root requires a directory; at most 10 roots are allowed";return std::nullopt;}
            result.search.contentRoots.emplace_back(argv[++i]);continue;
        }
        if(options&&value.size()>1&&value[0]=='-'){
            if(value=="-mdlreport"||value=="-printsurfaceprops"||value=="-game"||value=="-basedir"||value=="-vproject"||value=="-insert_search_path"||value=="-a"||value=="-t"||value=="-minlod"||value=="-maxwarnings"){
                if(i+1>=argc){error=value+" requires a value";return std::nullopt;}
                const auto reason=unsupported.find(value);
                error=value+": "+(reason==unsupported.end()?"option is not implemented":reason->second);return std::nullopt;
            } else if(auto it=unsupported.find(value);it!=unsupported.end()){
                error=value+": "+it->second;return std::nullopt;
            } else {error="unknown option: "+value;return std::nullopt;}
            continue;
        }
        positional.push_back(std::move(value));
    }
    if(positional.empty()||positional.size()>2){error="usage: model-toolchain [options] <file.qc> [output-directory]";return std::nullopt;}
    if(std::filesystem::path(positional[0]).extension()!=".qc"){error="compatible build currently accepts QC files only";return std::nullopt;}
    result.qc=positional[0];
    result.output=positional.size()==2?std::filesystem::path(positional[1]):std::filesystem::path(positional[0]).parent_path()/(std::filesystem::path(positional[0]).stem().string()+".modeltoolchain-output");
    if(positional.size()==1){
        const auto checked=model_toolchain::build_document(result.qc,32,result.search);
        if(!checked.ok()){error="QC project validation failed";return std::nullopt;}
        if(checked.document.modelName.empty()){error="$modelname is required to derive the output location";return std::nullopt;}
        result.output=std::filesystem::path(checked.document.modelName).replace_extension();
        if(result.output.is_absolute()||std::any_of(result.output.begin(),result.output.end(),[](const auto& part){return part=="..";})){error="$modelname must resolve to a relative output path without parent traversal";return std::nullopt;}
        result.output=result.qc.parent_path()/result.output;
    }
    return result;
}

void usage(std::ostream& out, const CommandSpec* command = nullptr) {
    const auto exitStatus=[&] {
        out << "Exit status:\n"
            << "  0  success / help\n"
            << "  1  execution or input failure\n"
            << "  2  usage or unsupported capability\n";
    };
    const auto searchOptions=[&] {
        out << "  --content-root <directory>\n"
            << "      Add an ordered content search root; repeat up to 10 times.\n";
    };
    if (command) {
        out << "Usage: model-toolchain " << command->usage << "\n\n"
            << "  " << command->description << "\n\n";
        out << "Options:\n  --help  Show this help without reading inputs or writing output.\n";
        if(command->name=="check" || command->name=="experimental-build")searchOptions();
        out << "  --      Treat all following arguments as literal paths or values.\n\n";
        if(command->usage.find("<new-directory>")!=std::string_view::npos)
            out << "Output: <new-directory> must not exist; its parent must exist.\n\n";
        if(command->name=="experimental-export-phy-local" || command->name=="experimental-compose-delta")
            out << "Output: SMD/OBJ text goes to stdout; redirect it to a file if needed.\n\n";
        if(command->name.find("sdk2013")!=std::string_view::npos)
            out << "SDK2013: generated-profile input only; MDL48 / VVD4 / VTX7 (25/27-byte records).\n"
                << "Physics requires experimental-rebuild-physics-sdk2013 and compatible original MDL/PHY.\n\n";
        if(command->name.rfind("experimental-",0)==0)
            out << "Status: experimental subset; original-tool and engine qualification incomplete.\n\n";
        exitStatus();
        return;
    }

    const auto isExperimental = [](std::string_view name) {
        return name.rfind("experimental-", 0) == 0;
    };
    const auto render = [&](const CommandSpec& cmd) {
        out << "  " << cmd.usage << "\n"
            << "      " << cmd.description << "\n";
    };

    out << "model-toolchain — experimental Source model toolchain\n"
        << "Build: source49-baseline-v1 (MDL49 / VVD4 / VTX7); explicit SDK2013 export: MDL48.\n"
        << "Generated-profile limits: 128 bones, 3 weights per vertex, 1 LOD; little-endian.\n\n"
        << "Usage:\n"
        << "  model-toolchain <command> [arguments]\n"
        << "  model-toolchain help [command]\n"
        << "  model-toolchain <command> --help\n\n"
        << "Core commands:\n";
    for (const auto& item : commands)
        if (!isExperimental(item.name)) render(item);
    out << "\nExperimental commands (not engine-qualified):\n";
    for (const auto& item : commands)
        if (isExperimental(item.name)) render(item);
    out << "\nOptions:\n  --help  Show help without reading inputs or writing output.\n"
        << "  --      End option parsing; following arguments are literal.\n";
    searchOptions();
    out << "      Accepted by check, experimental-build, and the StudioMDL-style entry.\n\n"
        << "Examples:\n"
        << "  model-toolchain check model.qc\n"
        << "  model-toolchain model.qc [build-output]  (StudioMDL-style compatible entry)\n"
        << "  model-toolchain experimental-build model.qc build-output\n"
        << "  model-toolchain [options] model.qc [build-output]\n"
        << "\nStudioMDL-compatible entry accepts only the explicitly implemented subset; unsupported Source options fail.\n\n"
        << "Notes:\n"
        << "  - Qualified compilation and general decompilation are not implemented.\n"
        << "  - Output directories must not exist.\n"
        << "  - VTX inputs are explicit; layouts are not guessed from the MDL version.\n"
        << "  - Existing PHY can be preserved for compatible named bind spaces.\n"
        << "    Generating new collision hulls and full model semantics is not implemented.\n\n";
    exitStatus();
}

bool sourceOption(std::string_view value) {
    // Long Source options are case-insensitive; single-letter options are not.
    std::string folded(value);
    if (folded.size() > 2)
        for (auto& c : folded) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    constexpr std::string_view options[] = {
        "-a", "-d", "-f", "-h", "-i", "-n", "-r", "-t", "-game",
        "-checklengths", "-definebones", "-fullcollide", "-minlod", "-perf",
        "-printbones", "-printgraph", "-quiet", "-verbose", "-x360", "-nox360",
        "-nowarnings", "-maxwarnings", "-dumpmaterials", "-mdlreport",
        "-mdlreportspreadsheet", "-striplods", "-overridedefinebones",
        "-stripmodel", "-stripvhv", "-vsi", "-makefile", "-verify", "-preview",
        "-PrintSurfaceProps", "-printsurfaceprops", "-nop4", "-allowdebug", "-ihvtest"};
    for (const auto option : options) if (folded == option) return true;
    return false;
}
} // namespace
int main(int argc, char** argv) {
    if (argc == 1) {
        std::cerr << "Error: missing command. No output written.\n";
        usage(std::cerr);
        return 2;
    }
    // StudioMDL-compatible positional entry. Convert it to the existing
    // controlled writer after validating every option; unsupported options
    // never disappear into the experimental path.
    if (std::filesystem::path(argv[1]).extension() == ".qc" || std::filesystem::path(argv[1]).extension() == ".dmx" || argv[1][0]=='-') {
        std::string error;
        const auto parsed=parseCompatibleBuild(argc,argv,error);
        if(!parsed){if(error.empty()){usage(std::cout);return 0;}std::cerr<<"Error: "<<error<<". No output written.\n";return 2;}
        try {
            const auto build=model_toolchain::build_document(parsed->qc,32,parsed->search);
            for(const auto& diagnostic:build.diagnostics)
                std::cerr<<diagnostic.file<<':'<<diagnostic.line<<':'<<diagnostic.column<<": "<<diagnostic.severity<<": "<<diagnostic.message<<'\n';
            if(!build.ok())return 1;
            const auto& doc=build.document;
            if(doc.models.empty())throw std::runtime_error("no body");
            std::vector<model_toolchain::BindBoneProperties> properties(doc.models[0].geometry.bones.size(),{0,doc.contents,doc.surfaceProperty});
            auto depth=[&](std::size_t bone){std::size_t value=0;for(auto p=doc.models[0].geometry.bones[bone].parent;p>=0;p=doc.models[0].geometry.bones[static_cast<std::size_t>(p)].parent)++value;return value;};
            std::vector<std::size_t> boneOrder(properties.size());for(std::size_t b=0;b<boneOrder.size();++b)boneOrder[b]=b;
            std::stable_sort(boneOrder.begin(),boneOrder.end(),[&](auto a,auto b){return depth(a)<depth(b);});
            std::vector<std::optional<std::uint32_t>> explicitContents(properties.size());
            for(const auto& item:doc.jointContents){const auto found=std::find_if(doc.models[0].geometry.bones.begin(),doc.models[0].geometry.bones.end(),[&](const auto& bone){auto a=bone.name,b=item.first;for(auto& c:a)if(c>='A'&&c<='Z')c+=32;for(auto& c:b)if(c>='A'&&c<='Z')c+=32;return a==b;});if(found==doc.models[0].geometry.bones.end())throw std::runtime_error("joint contents bone not found");explicitContents[static_cast<std::size_t>(found-doc.models[0].geometry.bones.begin())]=item.second;}
            for(const auto b:boneOrder){if(explicitContents[b])properties[b].contents=*explicitContents[b];else if(doc.models[0].geometry.bones[b].parent>=0)properties[b].contents=properties[static_cast<std::size_t>(doc.models[0].geometry.bones[b].parent)].contents;}
            for(const auto& property:doc.jointSurfaceProperties){const auto found=std::find_if(doc.models[0].geometry.bones.begin(),doc.models[0].geometry.bones.end(),[&](const auto& bone){auto a=bone.name,b=property.first;for(auto& c:a)if(c>='A'&&c<='Z')c+=32;for(auto& c:b)if(c>='A'&&c<='Z')c+=32;return a==b;});if(found==doc.models[0].geometry.bones.end())throw std::runtime_error("joint surface property bone not found");properties[static_cast<std::size_t>(found-doc.models[0].geometry.bones.begin())].surfaceProperty=property.second;}
            std::vector<std::string> directories;for(const auto& path:doc.materials)directories.push_back(path.path);
            model_toolchain::BindContainerMetadata meta{doc.modelName,"default",directories,0,model_toolchain::MdlModelProfile::Legacy148};
            auto group=model_toolchain::write_experimental_animated_group(doc,properties,meta,true);model_toolchain::finalize_experimental_group_checksum(group);
            if(!std::filesystem::create_directory(parsed->output))throw std::runtime_error("destination already exists or parent does not exist");
            try{const std::vector<std::pair<std::string,const std::vector<std::uint8_t>*>> files={{"model.mdl",&group.mdl},{"model.vvd",&group.vvd},{"model.dx90.vtx",&group.vtx}};for(const auto& file:files){std::ofstream out(parsed->output/file.first,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(file.second->data()),static_cast<std::streamsize>(file.second->size()));out.close();if(!out)throw std::runtime_error("output write failed");}}catch(...){std::error_code ignored;for(const auto* name:{"model.mdl","model.vvd","model.dx90.vtx"})std::filesystem::remove(parsed->output/name,ignored);std::filesystem::remove(parsed->output,ignored);throw;}
            std::cout<<"Experimental model148 group written; not engine-qualified: "<<parsed->output<<'\n';
            return 0;
        }catch(const std::exception& e){std::cerr<<"Compatible build failed: "<<e.what()<<'\n';return 1;}
    }
    const std::string_view commandName(argv[1]);
    if (commandName == "--help" || commandName == "help") {
        if (argc == 2) { usage(std::cout); return 0; }
        if (commandName == "help" && argc == 3) {
            for (const auto& item : commands) if (item.name == argv[2]) {
                usage(std::cout, &item); return 0;
            }
        }
        std::cerr << "Error: invalid help request. No output written.\n";
        usage(std::cerr); return 2;
    }
    const CommandSpec* selected = nullptr;
    for (const auto& item : commands) if (item.name == commandName) selected = &item;
    if (!selected) {
        if (sourceOption(commandName))
            std::cerr << "Error: recognized StudioMDL option '" << commandName << "' is not implemented by this CLI.\n";
        else if (std::filesystem::path(argv[1]).extension() == ".qc" || std::filesystem::path(argv[1]).extension() == ".dmx")
            std::cerr << "Error: qualified StudioMDL-style compilation is not enabled.\n";
        else
            std::cerr << "Error: unknown command or option '" << commandName << "'.\n";
        std::cerr << "No output written.\n"; usage(std::cerr); return 2;
    }
    // Parse before dispatch: options must never become input/output paths.
    // Compact argv only after validation; existing handlers consume positionals.
    std::vector<char*> positional;
    model_toolchain::ProjectSearchOptions search;
    bool literal = false;
    bool help = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view value(argv[i]);
        if (!literal && value == "--") { literal = true; continue; }
        if (!literal && value == "--help") { help = true; continue; }
        if (!literal && value == "--content-root" && (commandName=="check"||commandName=="experimental-build")) {
            if(i+1>=argc||std::string_view(argv[i+1]).empty()||argv[i+1][0]=='-'||search.contentRoots.size()>=10) {
                std::cerr<<"Error: --content-root requires a path; at most 10 roots. No output written.\n";return 2;
            }
            search.contentRoots.emplace_back(argv[++i]);continue;
        }
        if (!literal && !value.empty() && value.front() == '-') {
            std::cerr << "Error: " << (sourceOption(value) ? "recognized StudioMDL option '" : "unknown option '")
                      << value << (sourceOption(value) ? "' is not implemented by this CLI.\n" : "'.\n");
            std::cerr << "No output written.\n";
            usage(std::cerr, selected); return 2;
        }
        positional.push_back(argv[i]);
    }
    if (help) { usage(std::cout, selected); return 0; }
    argc = static_cast<int>(positional.size()) + 2;
    for (std::size_t i = 0; i < positional.size(); ++i) argv[i + 2] = positional[i];
    argv[argc] = nullptr;
    if (argc != selected->arguments + 2) {
        std::cerr << "Error: '" << commandName << "' expects " << selected->arguments
                  << " positional argument(s), got " << argc - 2 << ". No output written.\n";
        usage(std::cerr, selected); return 2;
    }
    if (selected->name == "experimental-compose-delta") {
        try {
            const std::string_view order(argv[2]);
            if(order!="pre" && order!="post") throw std::runtime_error("Delta order must be pre or post");
            std::vector<model_toolchain::Diagnostic> diagnostics;
            auto base=model_toolchain::parse_smd(argv[3],diagnostics);
            auto delta=model_toolchain::parse_smd(argv[4],diagnostics);
            if(!diagnostics.empty()) throw std::runtime_error("Delta SMD parse failed");
            auto result=model_toolchain::compose_delta_animation(base,delta,order=="post");
            auto text=model_toolchain::write_smd(result,32*1024*1024);
            std::cout<<text;return 0;
        } catch(const std::exception& e) {std::cerr<<"Delta composition failed: "<<e.what()<<'\n';return 1;}
    }
    if(selected->name=="experimental-export-sdk2013"){
        try {
            std::size_t retained=0;
            auto read=[&](const char* path){std::ifstream in(path,std::ios::binary|std::ios::ate);if(!in)throw std::runtime_error("cannot open generated input");auto size=in.tellg();if(size<0||static_cast<std::uint64_t>(size)>64*1024*1024-retained)throw std::runtime_error("SDK input budget");retained+=static_cast<std::size_t>(size);std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));in.seekg(0);in.read(reinterpret_cast<char*>(bytes.data()),size);if(!in)throw std::runtime_error("SDK input read failed");return bytes;};
            model_toolchain::ExperimentalBindGroup group;group.mdl=read(argv[2]);group.vvd=read(argv[3]);group.vtx=read(argv[4]);model_toolchain::convert_generated_sdk2013(group);
            const std::filesystem::path target(argv[5]);if(!std::filesystem::create_directory(target))throw std::runtime_error("destination exists");
            try{auto save=[&](const char* name,const auto& bytes){std::ofstream out(target/name,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());out.close();if(!out)throw std::runtime_error("SDK write failed");};save("model.mdl",group.mdl);save("model.vvd",group.vvd);save("model.dx90.vtx",group.vtx);}catch(...){std::error_code ec;for(auto name:{"model.mdl","model.vvd","model.dx90.vtx"})std::filesystem::remove(target/name,ec);std::filesystem::remove(target,ec);throw;}
            std::cout<<"Experimental SDK2013 geometry group written: "<<target<<'\n';return 0;
        }catch(const std::exception& e){std::cerr<<"SDK2013 export failed: "<<e.what()<<'\n';return 1;}
    }
    if (selected->name == "experimental-rebuild-physics" || selected->name == "experimental-rebuild-physics-sdk2013") {
        try {
            std::size_t retained=0;
            auto read=[&](const char* path){std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("cannot open physics rebuild input");std::vector<std::uint8_t> out;char buf[4096];while(in.read(buf,sizeof(buf))||in.gcount()){auto n=std::size_t(in.gcount());if(n>64*1024*1024-retained)throw std::runtime_error("physics input budget exceeded");retained+=n;out.insert(out.end(),buf,buf+n);}if(!in.eof())throw std::runtime_error("physics input read failed");return out;};
            auto mdl=read(argv[2]),phy=read(argv[3]);model_toolchain::ExperimentalBindGroup group;
            group.mdl=read(argv[4]);group.vvd=read(argv[5]);group.vtx=read(argv[6]);
            auto result=model_toolchain::rebuild_preserved_physics(mdl,phy,std::move(group));
            if(selected->name=="experimental-rebuild-physics-sdk2013"){
                model_toolchain::convert_generated_sdk2013(result.group,true);
                const auto checksum=model_toolchain::read_u32(result.group.mdl,8);
                for(unsigned k=0;k<4;++k)result.phy.at(12+k)=std::uint8_t(checksum>>(k*8));
            }
            const std::filesystem::path target(argv[7]);
            if(!std::filesystem::create_directory(target))throw std::runtime_error("destination already exists");
            try {
                auto save=[&](const char* name,const auto& bytes){std::ofstream out(target/name,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));out.close();if(!out)throw std::runtime_error("physics output write failed");};
                save("model.mdl",result.group.mdl);save("model.vvd",result.group.vvd);save("model.dx90.vtx",result.group.vtx);save("model.phy",result.phy);
                if(selected->name=="experimental-rebuild-physics-sdk2013") {
                    const auto finalAudit=model_toolchain::check_ragdoll_resources(target/"model.mdl",target/"model.phy");
                    // Conversion changes layout/checksum, not ragdoll linkage.
                    // Preserve provenance and bind-error fields in the report,
                    // and require the final on-disk audit to match its audit.
                    if(finalAudit!=result.audit)
                        throw std::runtime_error("SDK2013 final ragdoll audit differs from preservation report");
                }
                save("physics-report.json",result.report);
            }catch(...){std::error_code ec;for(auto name:{"model.mdl","model.vvd","model.dx90.vtx","model.phy","physics-report.json"})std::filesystem::remove(target/name,ec);std::filesystem::remove(target,ec);throw;}
            std::cout<<"Experimental preserved-physics group written; engine test required: "<<target<<'\n';return 0;
        }catch(const std::exception& e){std::cerr<<"Physics rebuild failed: "<<e.what()<<'\n';return 1;}
    }
    if (selected->name == "experimental-check-ragdoll") {
        try { std::cout<<model_toolchain::check_ragdoll_resources(argv[2],argv[3]); return 0; }
        catch(const std::exception& e) { std::cerr<<"Ragdoll check failed: "<<e.what()<<'\n'; return 1; }
    }
    if (selected->name == "experimental-export-phy-local") {
        try { const auto obj=model_toolchain::export_phy_local_obj(argv[2],argv[3]); std::cout<<obj; return 0; }
        catch(const std::exception& e) { std::cerr<<"PHY export failed: "<<e.what()<<'\n';return 1; }
    }
    if (selected->name == "experimental-inspect-group") {
        try { std::cout << model_toolchain::inspect_resource_group(argv[2]); return 0; }
        catch(const std::exception& e) { std::cerr << "Resource inspection failed: " << e.what() << '\n'; return 1; }
    }
    if (argc == 2 && std::string_view(argv[1]) == "profile") {
        std::cout << "source49-baseline-v1\nMDL 49 / VVD 4 / VTX 7, little-endian\n"
                     "Conservative limits: 128 bones, 3 weights, 1 LOD\n"
                     "Status: experimental host generation and bounded readback; qualified compilation unavailable\n";
        return 0;
    }
    if((argc==4 && std::string_view(argv[1])=="experimental-check-ani") || (argc==5 && std::string_view(argv[1])=="experimental-export-ani")) {
        try {
            std::size_t retained=0;
            auto read=[&](const char* path){
                std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("cannot open ANI check input");
                std::vector<std::uint8_t> bytes;char chunk[4096];
                while(input.read(chunk,sizeof(chunk))||input.gcount()){
                    auto n=static_cast<std::size_t>(input.gcount());
                    if(n>64*1024*1024-retained)throw std::runtime_error("ANI check input budget exceeded");
                    retained+=n;bytes.insert(bytes.end(),chunk,chunk+n);
                }
                if(!input.eof())throw std::runtime_error("ANI check read failed");return bytes;
            };
            auto mdl=read(argv[2]);auto ani=read(argv[3]);
            if(argc==5){
                auto samples=model_toolchain::export_pc_ani_samples(mdl,ani);
                samples.files.push_back({"animation-report.json", "{\"partial\":true,\"recoveredSequenceSemantics\":false,\"animations\":"+samples.reportJson+"}\n"});
                const std::filesystem::path destination(argv[4]);
                if(!std::filesystem::create_directory(destination))throw std::runtime_error("destination already exists");
                try {
                    for(const auto& file:samples.files){std::ofstream output(destination/file.name,std::ios::binary);output.write(file.text.data(),static_cast<std::streamsize>(file.text.size()));output.close();if(!output)throw std::runtime_error("ANI sample write failed");}
                    for(const auto& file:samples.files)if(std::filesystem::path(file.name).extension()==".smd"){
                        std::vector<model_toolchain::Diagnostic> diagnostics;model_toolchain::parse_smd(destination/file.name,diagnostics);if(!diagnostics.empty())throw std::runtime_error("ANI SMD validation failed");
                    }
                }catch(...){std::error_code ignored;for(const auto& file:samples.files)std::filesystem::remove(destination/file.name,ignored);std::filesystem::remove(destination,ignored);throw;}
                std::cout<<"Partial external ANI samples written: "<<destination<<'\n';return 0;
            }
            auto result=model_toolchain::check_pc_ani(mdl,ani);
            std::cout<<"{\"structuralOnly\":true,\"blocks\":"<<result.blocks<<",\"externalReferences\":"<<result.externalReferences<<",\"localReferences\":"<<result.localReferences<<"}\n";
            return 0;
        }catch(const std::exception& e){std::cerr<<"ANI structure check failed: "<<e.what()<<'\n';return 1;}
    }
    if (argc == 6 && (std::string_view(argv[1]) == "experimental-decompile" || std::string_view(argv[1]) == "experimental-decompile-csgo")) {
        try {
            std::size_t retained=0;
            auto read=[&](const char* path) {
                std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("cannot open model input");
                std::vector<std::uint8_t> bytes;char chunk[4096];
                while(in.read(chunk,sizeof(chunk))||in.gcount()) {
                    const auto n=static_cast<std::size_t>(in.gcount());
                    if(n>64*1024*1024-retained)throw std::runtime_error("model input budget exceeded");
                    retained+=n;bytes.insert(bytes.end(),chunk,chunk+n);
                }
                if(!in.eof())throw std::runtime_error("model input read failed");return bytes;
            };
            model_toolchain::ExperimentalBindGroup group;
            group.mdl=read(argv[2]);group.vvd=read(argv[3]);group.vtx=read(argv[4]);
            const bool csgo=std::string_view(argv[1])=="experimental-decompile-csgo";
            const bool pc48=csgo||model_toolchain::read_u32(group.mdl,4)==48;
            const auto files=pc48?model_toolchain::export_pc_geometry_project(group,csgo):model_toolchain::export_experimental_project(group);
            const std::filesystem::path destination(argv[5]);
            if(!std::filesystem::create_directory(destination))throw std::runtime_error("destination already exists");
            try {
                for(const auto& file:files) {
                    std::ofstream out(destination/file.name,std::ios::binary|std::ios::trunc);
                    out.write(file.text.data(),static_cast<std::streamsize>(file.text.size()));out.close();
                    if(!out)throw std::runtime_error("project output write failed");
                }
                if(pc48) {
                    for(const auto& file:files)if(std::filesystem::path(file.name).extension()==".smd") {
                        std::vector<model_toolchain::Diagnostic> diagnostics;
                        model_toolchain::parse_smd(destination/file.name,diagnostics);
                        if(!diagnostics.empty())throw std::runtime_error("exported PC SMD validation failed: "+diagnostics.front().message+" at "+std::to_string(diagnostics.front().line));
                    }
                } else {
                    const auto checked=model_toolchain::build_document(destination/"model.qc");
                    if(!checked.ok())throw std::runtime_error("exported project validation failed");
                }
            }catch(...) {
                std::error_code ignored;
                for(const auto& file:files)std::filesystem::remove(destination/file.name,ignored);
                std::filesystem::remove(destination,ignored);throw;
            }
            std::cout<<(pc48?"Partial PC project written with local pose samples; unrecovered semantics listed in extraction-report.json: ":"Experimental generated-profile QC/SMD project written; not general decompilation: ")<<destination<<'\n';
            return 0;
        }catch(const std::exception& e){std::cerr<<"Experimental decompile failed: "<<e.what()<<'\n';return 1;}
    }
    if (argc == 4 && std::string_view(argv[1]) == "experimental-build") {
        try {
            const auto result=model_toolchain::build_document(argv[2],32,search);
            for(const auto& d:result.diagnostics) std::cerr<<d.file<<':'<<d.line<<": "<<d.message<<'\n';
            if(!result.ok()) return 1;
            const auto& doc=result.document;
            if(doc.models.empty()) throw std::runtime_error("no body");
            std::vector<model_toolchain::BindBoneProperties> properties(doc.models[0].geometry.bones.size(),{0,doc.contents,doc.surfaceProperty});
            auto depth=[&](std::size_t bone){std::size_t value=0;for(auto p=doc.models[0].geometry.bones[bone].parent;p>=0;p=doc.models[0].geometry.bones[static_cast<std::size_t>(p)].parent)++value;return value;};
            std::vector<std::size_t> boneOrder(properties.size());for(std::size_t b=0;b<boneOrder.size();++b)boneOrder[b]=b;
            std::stable_sort(boneOrder.begin(),boneOrder.end(),[&](auto a,auto b){return depth(a)<depth(b);});
            std::vector<std::optional<std::uint32_t>> explicitContents(properties.size());
            for(const auto& item:doc.jointContents){const auto found=std::find_if(doc.models[0].geometry.bones.begin(),doc.models[0].geometry.bones.end(),[&](const auto& bone){auto a=bone.name,b=item.first;for(auto& c:a)if(c>='A'&&c<='Z')c+=32;for(auto& c:b)if(c>='A'&&c<='Z')c+=32;return a==b;});if(found==doc.models[0].geometry.bones.end())throw std::runtime_error("joint contents bone not found");explicitContents[static_cast<std::size_t>(found-doc.models[0].geometry.bones.begin())]=item.second;}
            for(const auto b:boneOrder){if(explicitContents[b])properties[b].contents=*explicitContents[b];else if(doc.models[0].geometry.bones[b].parent>=0)properties[b].contents=properties[static_cast<std::size_t>(doc.models[0].geometry.bones[b].parent)].contents;}
            for(const auto& property:doc.jointSurfaceProperties) {
                const auto found=std::find_if(doc.models[0].geometry.bones.begin(),doc.models[0].geometry.bones.end(),[&](const auto& bone){auto a=bone.name,b=property.first;for(auto& c:a)if(c>='A'&&c<='Z')c+=32;for(auto& c:b)if(c>='A'&&c<='Z')c+=32;return a==b;});
                if(found==doc.models[0].geometry.bones.end())throw std::runtime_error("joint surface property bone not found");
                properties[static_cast<std::size_t>(found-doc.models[0].geometry.bones.begin())].surfaceProperty=property.second;
            }
            std::vector<std::string> directories;
            for(const auto& path:doc.materials) directories.push_back(path.path);
            model_toolchain::BindContainerMetadata meta{doc.modelName,"default",directories,0,model_toolchain::MdlModelProfile::Legacy148};
            auto group=model_toolchain::write_experimental_animated_group(doc,properties,meta,true);
            model_toolchain::finalize_experimental_group_checksum(group);
            // Exclusive destination creation; never overwrite an existing directory.
            // No atomic publication/process-death recovery promised by this host tool.
            const std::filesystem::path destination(argv[3]);
            if(!std::filesystem::create_directory(destination)) throw std::runtime_error("destination already exists");
            try {
                const std::vector<std::pair<std::string,const std::vector<std::uint8_t>*>> files={
                    {"model.mdl",&group.mdl},{"model.vvd",&group.vvd},{"model.dx90.vtx",&group.vtx}};
                for(const auto& file:files) {
                    std::ofstream out(destination/file.first,std::ios::binary|std::ios::trunc);
                    out.write(reinterpret_cast<const char*>(file.second->data()),static_cast<std::streamsize>(file.second->size()));
                    out.close(); if(!out) throw std::runtime_error("output write failed");
                }
            } catch(...) {
                std::error_code ignored;
                for(const auto* name:{"model.mdl","model.vvd","model.dx90.vtx"}) std::filesystem::remove(destination/name,ignored);
                std::filesystem::remove(destination,ignored); throw;
            }
            std::cout<<"Experimental model148 group written; not engine-qualified: "<<destination<<'\n';
            return 0;
        } catch(const std::exception& e) { std::cerr<<"Experimental build failed: "<<e.what()<<'\n'; return 1; }
    }
    if (argc == 3 && std::string_view(argv[1]) == "check") {
        const auto result = model_toolchain::build_document(argv[2],32,search);
        for (const auto& d : result.diagnostics) {
            std::cerr << d.file << ':' << d.line << ':' << d.column << ": " << d.severity << ": " << d.message << '\n';
        }
        std::cout << (result.ok() ? "工程检查通过（未生成模型文件）\n" : "工程检查失败\n");
        return result.ok() ? 0 : 1;
    }
    std::cerr << "Error: command dispatch invariant failed.\n";
    return 1;
}
