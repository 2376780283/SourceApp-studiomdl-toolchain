#include "model_toolchain/animation.h"
#include "model_toolchain/animation_decode.h"
#include <cmath>
#include <stdexcept>
using namespace model_toolchain;
void need(bool b){if(!b)throw std::runtime_error("animation contract");}
int main(int argc,char** argv) {
    need(argc==2); auto built=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc"); need(built.ok());
    const auto& bind=built.document.models[0].geometry;
    auto clip=built.document.sequences[0]; clip.frames.clear();
    for(int f=0;f<300;++f) {auto frame=bind.skeleton[0]; frame.time=f; frame.poses[0].x+=f*0.01; frame.poses[1].rz+=f*0.002; clip.frames.push_back(frame);}
    const auto encoded=encode_animation(bind,clip);
    auto u16=[&](std::size_t at){need(at+2<=encoded.chain.size());return unsigned(encoded.chain[at])|(unsigned(encoded.chain[at+1])<<8);};
    std::size_t owner=0;
    for(std::size_t b=0;b<bind.bones.size();++b) {
        need(encoded.chain[owner]==b&&encoded.chain[owner+1]==12);
        for(std::size_t c=0;c<6;++c) {
            const auto table=owner+4+(c<3?6:0); auto at=table+u16(table+(c%3)*2); std::size_t f=0;
            while(f<300) {
                need(at+2<=encoded.chain.size()); const auto valid=encoded.chain[at],total=encoded.chain[at+1]; need(valid==total&&valid>0);
                for(unsigned k=0;k<valid;++k) {
                    const auto sample=static_cast<std::int16_t>(u16(at+2+k*2));
                    const auto expected=(b==0&&c==0)?(f+k)*0.01:((b==1&&c==5)?(f+k)*0.002:0);
                    need(std::abs(sample*encoded.scales[b][c]-expected)<=encoded.scales[b][c]*0.501+1e-6);
                }
                f+=total; at+=2+valid*2;
            }
            need(f==300);
        }
        if(b+1<bind.bones.size()) {need(u16(owner+2)>0); owner+=u16(owner+2);} else need(u16(owner+2)==0);
    }
    auto reject=[&](auto f){try{f();}catch(const std::runtime_error&){return;}throw std::runtime_error("invalid accepted");};
    reject([&]{encode_animation(bind,clip,encoded.chain.size()-1);});
    const auto decoded=decode_animation(bind,encoded,clip.name,clip.fps,clip.loop);
    need(decoded.frames.size()==300);
    for(std::size_t f=0;f<300;++f) {
        need(std::abs(decoded.frames[f].poses[0].x-clip.frames[f].poses[0].x)<=encoded.scales[0][0]*0.501+1e-6);
        need(std::abs(decoded.frames[f].poses[1].rz-clip.frames[f].poses[1].rz)<=encoded.scales[1][5]*0.501+1e-6);
    }
    auto corrupt=encoded; corrupt.chain.push_back(0); reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    corrupt=encoded; corrupt.chain[16]=0; reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    corrupt=encoded; corrupt.chain[16]=1; corrupt.chain[17]=1;
    reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    corrupt=encoded; corrupt.chain[2]=4; corrupt.chain[3]=0;
    reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    for(std::size_t size:{std::size_t(0),std::size_t(15),encoded.chain.size()-1}) {
        corrupt=encoded;corrupt.chain.resize(size);reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    }
    corrupt=encoded; corrupt.chain[10]=0; corrupt.chain[11]=0; reject([&]{decode_animation(bind,corrupt,clip.name,30,false);});
    auto shared=encoded.scales;
    for(auto& bone:shared) for(auto& scale:bone) scale=static_cast<float>(scale*2);
    need(encode_animation_with_scales(bind,clip,shared).scales==shared);
    shared[0][0]=0; reject([&]{encode_animation_with_scales(bind,clip,shared);});
    shared=encoded.scales; shared[0][0]=static_cast<float>(shared[0][0]/2);
    reject([&]{encode_animation_with_scales(bind,clip,shared);});
    auto bad=clip; bad.frames[1].time=3; reject([&]{encode_animation(bind,bad);});
    need(encode_animation(bind,clip,encoded.chain.size()).chain==encoded.chain);
}
