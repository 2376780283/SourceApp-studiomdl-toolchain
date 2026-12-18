#include "model_toolchain/smd_export.h"
#include "model_toolchain/bind_pose.h"
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <algorithm>
namespace model_toolchain {
std::string write_smd(const SmdDocument& source,std::size_t budget,SmdMaterialSyntax syntax) {
    if(syntax!=SmdMaterialSyntax::QuotedInternal&&syntax!=SmdMaterialSyntax::PcRawLine)
        throw std::runtime_error("SMD material syntax invalid");
    prepare_bind_pose(source);
    if(source.skeleton.size()>5000||source.vertices.size()>240000||source.vertices.size()%3||
       source.triangleMaterials.size()!=source.vertices.size()/3)
        throw std::runtime_error("SMD export outside profile");
    auto quote=[](const std::string& name) {
        if(name.empty()||name.size()>4096||name.find_first_of("\"\r\n")!=std::string::npos||name.find('\0')!=std::string::npos)
            throw std::runtime_error("SMD export name invalid");
        return '"'+name+'"';
    };
    std::string result;
    auto append=[&](const std::string& value){
        if(result.size()>budget||value.size()>budget-result.size()) throw std::runtime_error("SMD export byte budget exceeded");
        result+=value;
    };
    auto line=[](){std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17);return out;};
    auto number=[](double value){if(!std::isfinite(value))throw std::runtime_error("SMD export nonfinite");return value;};
    append("version 1\nnodes\n");
    std::unordered_set<std::string> names;
    for(const auto& bone:source.bones) {
        auto folded=bone.name;
        std::transform(folded.begin(),folded.end(),folded.begin(),[](unsigned char c){return c>='A'&&c<='Z'?char(c+32):char(c);});
        if(!names.insert(folded).second)throw std::runtime_error("SMD export bone names collide");
        append(std::to_string(bone.id)+" "+quote(bone.name)+" "+std::to_string(bone.parent)+"\n");
    }
    append("end\nskeleton\n");
    int previous=-1;
    for(const auto& frame:source.skeleton) {
        if(frame.time<=previous||frame.poses.size()!=source.bones.size()) throw std::runtime_error("SMD export frames invalid");
        previous=frame.time;append("time "+std::to_string(frame.time)+"\n");
        for(std::size_t b=0;b<source.bones.size();++b) {
            const auto& p=frame.poses[b];if(p.bone!=int(b))throw std::runtime_error("SMD export pose order invalid");
            auto out=line();out<<p.bone;
            for(double v:{p.x,p.y,p.z,p.rx,p.ry,p.rz}) out<<' '<<number(v);
            out<<'\n';append(out.str());
        }
    }
    append("end\n");
    if(!source.vertices.empty()) {
        append("triangles\n");
        for(std::size_t i=0;i<source.vertices.size();++i) {
            if(i%3==0) {
                const auto& material=source.triangleMaterials[i/3];
                if(syntax==SmdMaterialSyntax::PcRawLine) {
                    quote(material); // shared bounded/name validation
                    auto key=material;
                    for(auto& c:key)if(c>='A'&&c<='Z')c=char(c+32);
                    for(unsigned char c:material)if(c<32||c==127)
                        throw std::runtime_error("PC SMD material outside supported profile");
                    if(material.size()>=260||key=="end"||key=="null.bmp"||key=="null.tga"||key=="debug/debugempty"||material.find_first_of("{}")!=std::string::npos||
                       material.find("//")!=std::string::npos||material.find("/*")!=std::string::npos)
                        throw std::runtime_error("PC SMD material outside supported profile");
                    // SMD permits a quoted material token; Source assets can use
                    // material names containing spaces.
                    if(material.find_first_of(" \t")!=std::string::npos) append(quote(material)+"\n");
                    else append(material+"\n");
                }else append(quote(material)+"\n");
            }
            const auto& v=source.vertices[i];
            if(v.bone<0||std::size_t(v.bone)>=source.bones.size()||v.weights.empty()||v.weights.size()>3||
               v.nx*v.nx+v.ny*v.ny+v.nz*v.nz<1e-12)throw std::runtime_error("SMD export vertex invalid");
            auto out=line();out<<v.bone;
            for(double x:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})out<<' '<<number(x);
            out<<' '<<v.weights.size();double sum=0;
            for(std::size_t w=0;w<v.weights.size();++w) {
                const auto [bone,weight]=v.weights[w];
                if(bone<0||std::size_t(bone)>=source.bones.size()||number(weight)<0||weight>1)
                    throw std::runtime_error("SMD export weight invalid");
                for(std::size_t j=0;j<w;++j)if(v.weights[j].first==bone)throw std::runtime_error("SMD export weight duplicate");
                sum+=weight;out<<' '<<bone<<' '<<weight;
            }
            if(std::abs(sum-1)>1e-4)throw std::runtime_error("SMD export weight sum invalid");
            out<<'\n';append(out.str());
        }
        append("end\n");
    }
    return result;
}
}
