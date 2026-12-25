#pragma once
#include "model_toolchain/frontend.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <limits>
#include <sstream>
#include <stdexcept>
namespace model_toolchain {
constexpr std::uint32_t sequence_metadata_flags=2u|8u|16u|32u|128u|0x100u|0x200u|0x400u;
inline void sequence_text(const std::string& s,std::size_t limit,bool empty=true){
    if((!empty&&s.empty())||s.size()>limit)throw std::runtime_error("sequence text budget");
    for(unsigned char c:s)if(c<32||c==127||c=='"'||c=='\\')throw std::runtime_error("sequence text outside QC syntax");
}
inline void validate_sequence_metadata(const SequenceMetadata& m,std::size_t frames){
    if(m.flags&~sequence_metadata_flags)throw std::runtime_error("unsupported sequence flags");
    for(auto f:{m.fadeIn,m.fadeOut})if(!std::isfinite(f)||f<0||f>std::numeric_limits<float>::max())throw std::runtime_error("invalid sequence fade");
    sequence_text(m.cyclePose,4096);if(bool(m.flags&128u)!=!m.cyclePose.empty())throw std::runtime_error("invalid cycle pose reference");
    sequence_text(m.entryNode,4096);sequence_text(m.exitNode,4096);if(m.entryNode.empty()!=m.exitNode.empty()||(m.reverseTransition&&m.entryNode.empty()))throw std::runtime_error("invalid sequence transition");
    sequence_text(m.activity,4096);if(m.activity.empty()?m.activityWeight!=0:m.activityWeight==0)throw std::runtime_error("invalid sequence activity");
    if((m.flags&32u)&&frames!=1)throw std::runtime_error("allzeros requires one frame");
    if(m.addLayers.size()>32)throw std::runtime_error("sequence layer budget");
    bool local=false;
    for(const auto& layer:m.addLayers){
        local=local||bool(layer.flags&0x1000u);
        sequence_text(layer.name,4096,false);
        if(layer.flags&~0x52c0u)throw std::runtime_error("unsupported layer flags");
        sequence_text(layer.pose,4096);
        if(bool(layer.flags&0x4000u)!=!layer.pose.empty())throw std::runtime_error("invalid layer pose reference");
        double previous=layer.pose.empty()?0:-std::numeric_limits<double>::infinity();
        for(auto value:layer.range){
            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max()||(layer.conditional&&value<previous)||(layer.pose.empty()&&layer.conditional&&value>double(frames-1)))throw std::runtime_error("layer range outside ordered parent frames");previous=value;
            if(!layer.conditional&&value!=0)throw std::runtime_error("unconditional layer range");
        }
        if(layer.conditional?(layer.pose.empty()&&frames<2):layer.flags!=0)throw std::runtime_error("layer outside controlled profile");
    }
    if(bool(m.flags&0x200u)!=local)throw std::runtime_error("sequence local flag differs from layer table");
    if(m.events.size()>1023)throw std::runtime_error("sequence event budget");
    for(const auto& e:m.events){sequence_text(e.name,4096,false);sequence_text(e.options,63);
        if(e.frame<0||std::size_t(e.frame)>=frames)throw std::runtime_error("event frame outside sequence");
        if(e.name[0]>='0'&&e.name[0]<='9'){
            std::size_t n=0;for(unsigned char c:e.name){if(c<'0'||c>'9'||n>(2147483647u-(c-'0'))/10)throw std::runtime_error("invalid numeric event");n=n*10+c-'0';}
        }
    }
}
inline SequenceMetadata read_sequence_metadata(const std::vector<std::uint8_t>& bytes,std::size_t seq,std::size_t frames){
    if(!frames||frames>5000)throw std::runtime_error("sequence metadata frame budget");
    auto u=[&](std::size_t at){return read_u32(bytes,at);};
    auto f=[&](std::size_t at){auto bits=u(at);float v;std::memcpy(&v,&bits,4);return double(v);};
    auto relative=[&](std::size_t owner,std::size_t field){const auto n=std::int64_t(owner)+std::int32_t(u(field));if(n<0||std::uint64_t(n)>=bytes.size())throw std::runtime_error("sequence metadata offset");return std::size_t(n);};
    auto text=[&](std::size_t at,std::size_t limit){std::string s;for(std::size_t i=0;i<=limit;++i){if(at>=bytes.size())throw std::runtime_error("sequence metadata string span");auto c=bytes[at++];if(!c)return s;s+=char(c);}throw std::runtime_error("sequence metadata string budget");};
    SequenceMetadata m;m.flags=u(seq+12)&~5u;m.fadeIn=f(seq+104);m.fadeOut=f(seq+108);m.activity=text(relative(seq,seq+8),4096);m.activityWeight=std::int32_t(u(seq+20));
    if(m.flags&128u){const auto index=u(seq+184),count=u(300),table=u(304);if(count>24||index>=count||table>bytes.size()||count>(bytes.size()-table)/20)throw std::runtime_error("cycle pose index outside parameters");const auto owner=table+index*20;m.cyclePose=text(relative(owner,owner),4096);}else if(u(seq+184))throw std::runtime_error("cycle pose index without flag");
    const auto count=u(seq+24);if(count>1023)throw std::runtime_error("sequence event budget");
    if(count){const auto base=relative(seq,seq+28);if(base>bytes.size()||count>(bytes.size()-base)/80)throw std::runtime_error("sequence event span");
        for(std::size_t i=0;i<count;++i){auto at=base+i*80;SequenceMetadata::Event e;const auto cycle=f(at);
            if(!std::isfinite(cycle)||cycle<0||cycle>1||!frames)throw std::runtime_error("invalid event cycle");
            const auto frame=std::round(cycle*(frames-1));
            if(frames==1?cycle!=0:std::abs(cycle-frame/double(frames-1))>6e-8)throw std::runtime_error("event cycle not integral frame");
            e.frame=int(frame);auto type=u(at+8);
            if(type==0){if(u(at+76)||u(at+4)>2147483647u)throw std::runtime_error("invalid legacy event");e.name=std::to_string(u(at+4));}
            else if(type==0x400){if(u(at+4))throw std::runtime_error("invalid named event id");e.name=text(relative(at,at+76),4096);if(e.name.empty()||(e.name[0]>='0'&&e.name[0]<='9'))throw std::runtime_error("invalid named event");}
            else throw std::runtime_error("unsupported event type");
            e.options=text(at+12,63);m.events.push_back(std::move(e));
        }
    }else if(u(seq+28))throw std::runtime_error("empty sequence event offset");
    const auto layers=u(seq+148);
    if(layers>32)throw std::runtime_error("sequence layer budget");
    if(layers){const auto table=relative(seq,seq+152);const auto total=u(188),sequences=u(192);
        if(total>256||sequences>bytes.size()||total>(bytes.size()-sequences)/212||layers>(bytes.size()-table)/24)throw std::runtime_error("sequence layer span");
        for(std::size_t i=0;i<layers;++i){const auto row=table+i*24;
            const auto index=std::uint16_t(u(row)&65535u);
            if(index>=total)throw std::runtime_error("sequence layer reference");
            SequenceMetadata::Layer layer;layer.flags=u(row+4);
            const auto poseIndex=u(row)>>16;
            if(layer.flags&0x4000u){
                const auto count=u(300),poses=u(304);
                if(count>24||poseIndex>=count||poses>bytes.size()||count>(bytes.size()-poses)/20)throw std::runtime_error("layer pose index outside parameters");
                const auto owner=poses+poseIndex*20;layer.pose=text(relative(owner,owner),4096);
                if(layer.pose.empty())throw std::runtime_error("empty layer pose name");
            }else if(poseIndex)throw std::runtime_error("layer pose index without flag");
            for(std::size_t j=0;j<4;++j){const auto cycle=f(row+8+j*4);layer.range[j]=layer.pose.empty()?cycle*double(frames-1):cycle;if(cycle!=0)layer.conditional=true;if(!std::isfinite(cycle)||(layer.pose.empty()&&(cycle<0||cycle>1)))throw std::runtime_error("invalid layer cycle");}
            layer.conditional=layer.conditional||layer.flags!=0;
            if(!layer.conditional&&layer.flags&0x1000u)layer.range.fill(0);
            const auto target=sequences+index*212;const auto nameAt=std::int64_t(target)+std::int32_t(u(target+4));if(nameAt<0||std::uint64_t(nameAt)>=bytes.size())throw std::runtime_error("sequence layer name outside file");layer.name=text(nameAt,4096);m.addLayers.push_back(std::move(layer));
        }
    }else if(u(seq+152))throw std::runtime_error("empty sequence layer offset");
    validate_sequence_metadata(m,frames);return m;
}
template<class Append> void emit_sequence_options(const SequenceMetadata& m,Append append){
    auto quote=[](const std::string& s){return "\""+s+"\"";};
    for(const auto& layer:m.addLayers){
        if(!layer.conditional){append(" addlayer "+quote(layer.name));continue;}
        std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(17)<<" blendlayer "<<quote(layer.name);
        for(auto v:layer.range)s<<" "<<v;
        if(!layer.pose.empty())s<<" poseparameter "<<quote(layer.pose);
        if(layer.flags&0x1000u)s<<" local";
        if(layer.flags&0x40u)s<<" spline";if(layer.flags&0x80u)s<<" xfade";if(layer.flags&0x200u)s<<" noblend";
        append(s.str());
    }
    if(!m.cyclePose.empty())append(" posecycle "+quote(m.cyclePose));
    if(!m.entryNode.empty())append(std::string(m.entryNode==m.exitNode&&!m.reverseTransition?" node ":m.reverseTransition?" rtransition ":" transition ")+quote(m.entryNode)+(m.entryNode==m.exitNode&&!m.reverseTransition?"":" "+quote(m.exitNode)));
    for(const auto& entry:{std::pair<std::uint32_t,const char*>{2,"snap"},{8,"autoplay"},{16,"post"},{32,"noanimation"},{0x100,"realtime"},{0x400,"hidden"}})if(m.flags&entry.first)append(std::string(" ")+entry.second);
    for(auto entry:{std::pair<const char*,double>{"fadein",m.fadeIn},{"fadeout",m.fadeOut}}){std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(17)<<" "<<entry.first<<" "<<entry.second;append(s.str());}
    if(!m.activity.empty())append(" activity "+quote(m.activity)+" "+std::to_string(m.activityWeight));
    for(const auto& e:m.events)append("\n event "+quote(e.name)+" "+std::to_string(e.frame)+" "+quote(e.options));
}
}
