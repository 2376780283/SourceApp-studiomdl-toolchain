#include "model_toolchain/pc_project.h"
#include "../core/hitboxes.h"
#include "../core/attachments.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/pc_animation.h"
#include <array>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <limits>
#include <sstream>
#include <stdexcept>
namespace model_toolchain {
namespace {
void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Input {
  const std::vector<std::uint8_t> &d;
  void span(std::size_t at, std::size_t n, std::size_t stride = 1) const {
    auto size = checked_multiply(n, stride);
    require(at <= d.size() && size <= d.size() - at, "PC span outside input");
  }
  unsigned b(std::size_t at) const {
    span(at, 1);
    return d[at];
  }
  unsigned h(std::size_t at) const {
    return b(at) | (b(checked_add(at, 1)) << 8);
  }
  std::uint32_t u(std::size_t at) const { return read_u32(d, at); }
  std::int64_t i(std::size_t at) const {
    auto v = u(at);
    return v >= 0x80000000u ? std::int64_t(v) - 0x100000000ll : v;
  }
  std::size_t count(std::size_t at, std::size_t max = 64 * 1024 * 1024) const {
    auto v = i(at);
    require(v >= 0 && std::uint64_t(v) <= max, "PC count outside budget");
    return std::size_t(v);
  }
  std::size_t rel(std::size_t owner, std::size_t field) const {
    auto v = std::int64_t(owner) + i(field);
    require(v >= 0 && std::uint64_t(v) <= d.size(),
            "PC relative outside input");
    return std::size_t(v);
  }
  double f(std::size_t at) const {
    auto bits = u(at);
    float v;
    std::memcpy(&v, &bits, 4);
    require(std::isfinite(v), "PC nonfinite value");
    return v;
  }
  std::string reportText(std::size_t at,std::size_t limit) const {
    std::string result;
    for(std::size_t i=0;i<limit;++i){const auto c=b(checked_add(at,i));if(!c)return result;result+=char(c);}
    throw std::runtime_error("PC report string missing terminator");
  }
  std::string text(std::size_t at) const {
    std::string s;
    for (unsigned k = 0; k <= 4096; ++k) {
      auto c = b(checked_add(at, k));
      if (!c)
        return s;
      require(c >= 32 && c != 127 && c != '"', "PC name outside SMD syntax");
      s += char(c);
    }
    throw std::runtime_error("PC string budget exceeded");
  }
};
std::string jointContentsToQc(std::uint32_t contents){constexpr std::uint32_t solid=1u,grate=8u,monster=0x02000000u,ladder=0x20000000u;if(contents&~(solid|grate|monster|ladder))throw std::runtime_error("PC joint contents unsupported");std::string result;if(contents&grate)result+="grate ";result+=(contents&solid)?"solid":"notsolid";if(contents&ladder)result+=" ladder";if(contents&monster)result+=" monster";return result;}
// Escape report text independently of QC/SMD token restrictions. Virtual paths
// remain unresolved; event options can contain quotes and control characters.
std::string reportJsonString(const std::string& value){
  std::string result="\"";
  constexpr char hex[]="0123456789abcdef";
  for(const unsigned char c:value){
    if(c<32){result+="\\u00";result+=hex[c>>4];result+=hex[c&15];}
    else {if(c=='\\'||c=='"')result+='\\';result+=char(c);}
  }
  return result+'"';
}
std::string foldedQcName(std::string value){for(auto& c:value)if(c>='A'&&c<='Z')c=char(c+32);return value;}
std::string uniqueQcName(const std::string& requested,std::set<std::string>& used){
  require(!requested.empty(),"PC empty body name");
  for(std::size_t suffix=1;;++suffix){
    const auto candidate=suffix==1?requested:requested+"_"+std::to_string(suffix);
    if(used.insert(foldedQcName(candidate)).second)return candidate;
    if(suffix==std::numeric_limits<std::size_t>::max())throw std::runtime_error("PC body name budget exceeded");
  }
}
} // namespace
std::vector<ProjectTextFile>
export_pc_geometry_project(const ExperimentalBindGroup &group, bool csgo49) {
  require(checked_add(checked_add(group.mdl.size(), group.vvd.size()),
                      group.vtx.size()) <= 64 * 1024 * 1024,
          "PC input byte budget exceeded");
  Input md{group.mdl}, vd{group.vvd}, tx{group.vtx};
  md.span(0, 408);
  vd.span(0, 64);
  tx.span(0, 36);
  require(md.u(0) == 0x54534449 && md.u(4) == (csgo49 ? 49u : 48u) &&
              md.u(76) == group.mdl.size(),
          "requires selected PC MDL48/CSGO49 model148 profile");
  // Source studio.h: mstudiomodelgroup_t is two owner-relative string
  // offsets, with the array rooted at studiohdr_t::includemodelindex.
  const auto includeCount=md.count(336,128);
  std::string includedModels="[";
  if(includeCount){
    const auto table=md.rel(0,340);md.span(table,includeCount,8);
    for(std::size_t i=0;i<includeCount;++i){
      const auto owner=table+i*8;
      const auto label=md.text(md.rel(owner,owner));
      const auto path=md.text(md.rel(owner,owner+4));
      require(!path.empty(),"PC included model path empty");
      if(i)includedModels+=",";
      includedModels+="{\"label\":"+reportJsonString(label)+",\"path\":"+
          reportJsonString(path)+",\"resolved\":false}";
    }
  }
  includedModels+="]";
  // Inventory only: local sequence descriptors do not reconstruct blends,
  // events, activity binding or sequences supplied by included models.
  const auto sequenceBoneCount=md.count(156,128);
  const auto sequenceCount=md.count(188,4096);
  const auto localAnimationCount=md.count(180,4096);
  std::size_t blendWork=0,eventWork=0,eventTextBytes=0,layerWork=0;
  std::string localSequences="[";
  if(sequenceCount){
    const auto table=md.rel(0,192);md.span(table,sequenceCount,212);
    for(std::size_t i=0;i<sequenceCount;++i){
      const auto owner=table+i*212;
      const auto name=md.text(md.rel(owner,owner+4));
      require(!name.empty(),"PC local sequence label empty");
      const auto activityName=md.i(owner+8)?md.text(md.rel(owner,owner+8)):std::string{};
      const auto events=md.count(owner+24,65536);
      require(events<=65536-eventWork,"PC sequence event work budget exceeded");
      eventWork+=events;
      std::string eventRecords="[";
      if(events){
        const auto table=md.rel(owner,owner+28);md.span(table,events,80);
        for(std::size_t event=0;event<events;++event){
          const auto record=table+event*80;
          std::ostringstream cycle;cycle.imbue(std::locale::classic());
          cycle<<std::setprecision(std::numeric_limits<float>::max_digits10)<<md.f(record);
          const auto options=md.reportText(record+12,64);
          const auto eventName=md.i(record+76)?md.reportText(md.rel(record,record+76),4097):std::string{};
          const auto textBytes=checked_add(options.size(),eventName.size());
          require(textBytes<=8*1024*1024-eventTextBytes,"PC sequence event text budget exceeded");
          eventTextBytes+=textBytes;
          if(event)eventRecords+=",";
          eventRecords+="{\"cycle\":"+cycle.str()+",\"event\":"+std::to_string(md.i(record+4))+
              ",\"type\":"+std::to_string(md.i(record+8))+",\"options\":"+reportJsonString(options)+
              ",\"name\":"+reportJsonString(eventName)+"}";
        }
      }
      eventRecords+="]";
      const auto layers=md.count(owner+148,65536);
      require(layers<=65536-layerWork,"PC sequence autolayer work budget exceeded");
      layerWork+=layers;
      std::ostringstream layerRecords;layerRecords.imbue(std::locale::classic());
      layerRecords<<std::setprecision(std::numeric_limits<float>::max_digits10)<<'[';
      if(layers){
        const auto table=md.rel(owner,owner+152);md.span(table,layers,24);
        for(std::size_t layer=0;layer<layers;++layer){
          const auto record=table+layer*24;
          auto signedShort=[&](std::size_t at){const auto raw=md.h(at);return raw>=0x8000?int(raw)-65536:int(raw);};
          if(layer)layerRecords<<',';
          // Keep raw local references: virtual include remapping and pose-driven
          // layer interpretation require semantics not recovered by this API.
          layerRecords<<"{\"sequence\":"<<signedShort(record)<<",\"pose\":"<<signedShort(record+2)
              <<",\"flags\":"<<md.u(record+4)<<",\"start\":"<<md.f(record+8)
              <<",\"peak\":"<<md.f(record+12)<<",\"tail\":"<<md.f(record+16)
              <<",\"end\":"<<md.f(record+20)<<'}';
        }
      }
      layerRecords<<']';
      const auto blends=md.count(owner+56,1000000);
      const auto width=md.count(owner+68,1000000),height=md.count(owner+72,1000000);
      const auto cells=checked_multiply(width,height);
      require(((width&&height)||(!width&&!height&&!blends))&&cells<=1000000-blendWork,
              "PC sequence blend grid outside budget");
      blendWork+=cells;
      const auto indices=cells?md.rel(owner,owner+60):0;
      if(cells)md.span(indices,cells,2);
      std::string animationIndices="[";
      for(std::size_t cell=0;cell<cells;++cell){
        // mstudioseqdesc_t::anim() returns a signed short local anim ID.
        const auto index=md.h(indices+cell*2);
        require(index<0x8000&&index<localAnimationCount,"PC sequence animation index outside local table");
        if(cell)animationIndices+=",";
        animationIndices+=std::to_string(index);
      }
      animationIndices+="]";
      // Source write.cpp may share earlier weight tables, so keep signed
      // owner-relative offsets. Report raw finite float32 values unchanged.
      const auto weightTable=md.rel(owner,owner+156);
      md.span(weightTable,sequenceBoneCount,4);
      std::ostringstream weights;weights.imbue(std::locale::classic());
      weights<<std::setprecision(std::numeric_limits<float>::max_digits10)<<'[';
      for(std::size_t bone=0;bone<sequenceBoneCount;++bone){
        if(bone)weights<<',';
        weights<<md.f(weightTable+bone*4);
      }
      weights<<']';
      if(i)localSequences+=",";
      localSequences+="{\"index\":"+std::to_string(i)+",\"name\":"+
          reportJsonString(name)+",\"flags\":"+std::to_string(md.u(owner+12))+
          ",\"activityName\":"+reportJsonString(activityName)+
          ",\"declaredEventCount\":"+std::to_string(events)+
          ",\"events\":"+eventRecords+
          ",\"autolayers\":"+layerRecords.str()+
          ",\"declaredBlendCount\":"+std::to_string(blends)+
          ",\"blendGrid\":["+std::to_string(width)+","+std::to_string(height)+"]"+
          ",\"localAnimationIndices\":"+animationIndices+
          ",\"boneWeights\":"+weights.str()+
          ",\"semanticsRecovered\":false}";
    }
  }
  localSequences+="]";
  auto checksum = md.u(8);
  require(
      vd.u(0) == 0x56534449 && vd.u(4) == 4 && vd.u(8) == checksum &&
          vd.u(12) == 1 && vd.u(48) == 0,
      "requires VVD4 single LOD without fixups (argument order: MDL VVD VTX)");
  require(tx.u(0) == 7 && tx.u(16) == checksum && tx.u(20) == 1,
          "PC VTX companion differs");
  auto bones = md.count(156, 128), bonebase = md.count(160);
  require(bones > 0, "PC no bones");
  md.span(bonebase, bones, 216);
  SmdDocument bind;
  SmdDocument::Frame pose{0, {}};
  std::set<std::string> boneNames;
  for (std::size_t b = 0; b < bones; ++b) {
    auto at = bonebase + b * 216;
    auto parent = md.i(at + 4);
    require(parent >= -1 && parent < std::int64_t(b) &&
                parent != std::int64_t(b),
            "PC bone parent invalid");
    auto name = md.text(md.rel(at, at));
    auto folded = name;
    for (auto &c : folded)
      if (c >= 'A' && c <= 'Z')
        c += 32;
    require(!name.empty() && boneNames.insert(folded).second,
            "PC bone name invalid");
    bind.bones.push_back({int(b), name, int(parent)});
    pose.poses.push_back({int(b), md.f(at + 32), md.f(at + 36), md.f(at + 40),
                          md.f(at + 60), md.f(at + 64), md.f(at + 68)});
  }
  bind.skeleton = {pose};
  bind.frames = 1;
  std::vector<std::string> boneSurfaces;std::vector<std::uint32_t> boneContents;
  constexpr std::uint32_t supportedJointContents=1u|8u|0x02000000u|0x20000000u;
  for(std::size_t b=0;b<bones;++b){const auto at=bonebase+b*216;require((md.u(at+160)&~0x007fff1fu)==0,"PC bone flags unsupported: "+std::to_string(md.u(at+160)));const auto offset=md.count(at+176);boneSurfaces.push_back(md.text(checked_add(at,offset)));require(!boneSurfaces.back().empty(),"PC bone surface property missing");const auto contents=md.u(at+180);require((contents&~supportedJointContents)==0,"PC bone contents unsupported");boneContents.push_back(contents);}
  auto prepared = prepare_bind_pose(bind);
  for (std::size_t b = 0; b < bones; ++b) {
    auto at = bonebase + b * 216;
    double norm = 0, dot = 0;
    for (unsigned c = 0; c < 4; ++c) {
      auto q = md.f(at + 44 + c * 4);
      norm += q * q;
      dot += q * prepared[b].quaternion[c];
    }
    require(std::abs(norm - 1) < 1e-5 && std::abs(std::abs(dot) - 1) < 1e-5,
            "PC bind quaternion differs");
    for (unsigned c = 0; c < 12; ++c) {
      auto expected = prepared[b].poseToBone[c];
      require(std::abs(md.f(at + 96 + c * 4) - expected) <=
                  1e-4 * (1 + std::abs(expected)),
              "PC poseToBone differs");
    }
  }
  auto pi = std::acos(-1.0);
  for (auto &p : pose.poses)
    if (bind.bones[p.bone].parent == -1) {
      auto x = p.x;
      p.x = p.y;
      p.y = -x;
      p.rz -= pi / 2;
    }
  auto textures = md.count(204, 32768), texturebase = md.count(208),
       refs = md.count(220), families = md.count(224), skin = md.count(228);
  require(textures && refs && families, "PC skin table missing");
  md.span(texturebase, textures, 64);
  md.span(skin, checked_multiply(refs, families), 2);
  std::vector<std::string> names;
  for (std::size_t k = 0; k < textures; ++k) {
    auto at = texturebase + k * 64;
    auto name = md.text(md.rel(at, at));
    require(!name.empty(), "PC empty material name");
    names.push_back(name);
  }
  auto qcString=[](std::string value){
    require(value.find_first_of("\"\r\n") == std::string::npos && value.find('\\')==std::string::npos,
            "PC QC string requires unsupported escaping");
    return "\""+value+"\"";
  };
  constexpr std::size_t projectBudget=64*1024*1024;
  auto appendQc=[&](std::string& text,const std::string& addition){
    require(addition.size()<=projectBudget-text.size(),"PC QC output budget exceeded");text+=addition;
  };
  // studiohdr_t::surfacepropindex (Source studio.h) points from the header
  // base to the model-level surface property string.
  const auto surfacePropertyOffset=md.count(308,group.mdl.size());
  const auto surfaceProperty=md.text(surfacePropertyOffset);
  auto recoveredMaterials=std::string("$surfaceprop ")+qcString(surfaceProperty)+"\n";
  auto metadataLine=[&](const char* command,const std::vector<double>& values){std::ostringstream line;line.imbue(std::locale::classic());line<<command<<std::setprecision(17);for(auto value:values)line<<' '<<value;appendQc(recoveredMaterials,line.str()+"\n");};
  if(group.mdl.at(378))metadataLine("$allowrootlods",{static_cast<double>(group.mdl.at(378))});
  if(md.u(152)&0x2000u)metadataLine("$constantdirectionallight",{group.mdl.at(376)/255.0});
  metadataLine("$eyeposition",{md.f(84),-md.f(80),md.f(88)});
  metadataLine("$illumposition",{md.f(96),-md.f(92),md.f(100)});
  for(const auto& bounds:std::vector<std::pair<const char*,std::size_t>>{{"$bbox",104},{"$cbox",128}}){std::vector<double> values;for(std::size_t i=0;i<6;++i)values.push_back(md.f(bounds.second+4*i));for(std::size_t axis=0;axis<3;++axis)require(values[axis]<=values[axis+3],"PC inverted header bounds");metadataLine(bounds.first,values);}
  if(auto hdr2=md.count(400,group.mdl.size())){const auto cosine=md.f(checked_add(hdr2,12));require(cosine>=-1&&cosine<=1,"PC max eye deflection cosine invalid");metadataLine("$maxeyedeflection",{std::acos(cosine)*180/std::acos(-1.0)});}
  for(std::size_t b=0;b<bones;++b){const auto parent=bind.bones[b].parent;const auto inherited=parent<0?surfaceProperty:boneSurfaces[static_cast<std::size_t>(parent)];if(boneSurfaces[b]!=inherited)appendQc(recoveredMaterials,"$jointsurfaceprop "+qcString(bind.bones[b].name)+" "+qcString(boneSurfaces[b])+"\n");const auto inheritedContents=parent<0?md.u(296):boneContents[static_cast<std::size_t>(parent)];if(boneContents[b]!=inheritedContents)appendQc(recoveredMaterials,"$jointcontents "+qcString(bind.bones[b].name)+" "+jointContentsToQc(boneContents[b])+"\n");}
  for(std::size_t b=0;b<bones;++b){
    const auto flags=md.u(bonebase+b*216+160);
    if(flags&0x40000u)appendQc(recoveredMaterials,"$bonemerge "+qcString(bind.bones[b].name)+"\n");
    for(const auto bit:{0x00200000u,0x00400000u})if(flags&bit)
      appendQc(recoveredMaterials,std::string("$bonesaveframe ")+qcString(bind.bones[b].name)+(bit==0x00200000u?" position\n":" rotation\n"));
  }
  for(std::size_t b=0;b<bones;++b)for(const auto bit:{8u,16u})if(md.u(bonebase+b*216+160)&bit)appendQc(recoveredMaterials,"$screenalign "+qcString(bind.bones[b].name)+(bit==8u?" sphere\n":" cylinder\n"));
  // CSGO hitboxes may use capsule extensions absent from the legacy layout.
  emit_attachment_qc(group.mdl,[&](const std::string& line){appendQc(recoveredMaterials,line);});
  if(!csgo49)emit_hitbox_qc(group.mdl,[&](const std::string& line){appendQc(recoveredMaterials,line);});
  {
    const auto count=md.count(212,256),table=md.count(216);md.span(table,count,4);
    for(std::size_t i=0;i<count;++i){auto directory=md.text(md.count(table+i*4));
      for(auto& c:directory)if(c=='\\')c='/';
      appendQc(recoveredMaterials,"$cdmaterials "+qcString(directory)+"\n");
    }
    require(checked_multiply(refs,families)<=1000000,"PC skin work budget exceeded");
    for(std::size_t i=0;i<refs*families;++i)
      require(md.h(skin+i*2)<textures,"PC skin material reference invalid");
    {
      // Emit even a single family: QC may declare unused materials which
      // would otherwise disappear when rebuilding from geometry alone.
      // SMD identifies material by name, so distinct skin columns sharing a
      // base material cannot encode different replacements in recovered QC.
      auto materialIdentity=[](std::string name){
        for(auto& c:name){if(c=='\\')c='/';if(c>='A'&&c<='Z')c+=32;}
        const auto slash=name.find_last_of('/'),dot=name.find_last_of('.');
        if(dot!=std::string::npos && (slash==std::string::npos || dot>slash))name.resize(dot);
        return name;
      };
      std::map<std::string,std::size_t> columns;
      for(std::size_t ref=0;ref<refs;++ref){auto baseIndex=md.h(skin+ref*2);require(baseIndex<textures,"PC base skin material invalid");
        auto previous=columns.emplace(materialIdentity(names[baseIndex]),ref);
        if(!previous.second)for(std::size_t family=0;family<families;++family)
          require(md.h(skin+(family*refs+ref)*2)==md.h(skin+(family*refs+previous.first->second)*2),"PC skin columns alias ambiguously");
      }
      appendQc(recoveredMaterials,"$texturegroup \"skinfamilies\"\n{\n");
      for(std::size_t family=0;family<families;++family){appendQc(recoveredMaterials,"  {");
        for(std::size_t ref=0;ref<refs;++ref){auto index=md.h(skin+(family*refs+ref)*2);
          require(index<textures,"PC alternate skin material invalid");
          appendQc(recoveredMaterials," "+qcString(names[index]));
        }
        appendQc(recoveredMaterials," }\n");
      }
      appendQc(recoveredMaterials,"}\n");
    }
  }
  auto vertices = vd.count(16, 1000000), vertexbase = vd.count(56);
  vd.span(vertexbase, vertices, 48);
  auto bodies = md.count(232, 128), bodybase = md.count(236),
       optbase = tx.rel(0, 32);
  require(bodies && tx.u(28) == bodies, "PC body count differs");
  md.span(bodybase, bodies, 16);
  tx.span(optbase, bodies, 8);
  std::vector<ProjectTextFile> files;
  std::size_t triangles = 0, work = 0, used = 0, modelsTotal = 0;
  std::string qc =
      "// PARTIAL GEOMETRY ONLY: see extraction-report.json. Not an equivalent "
      "recovered QC.\n$modelname \"recovered.mdl\"\n";
  appendQc(qc,recoveredMaterials);
  std::size_t expectedBodyBase=1;
  std::set<std::string> usedQcBodyNames;
  for (std::size_t b = 0; b < bodies; ++b) {
    auto body = bodybase + b * 16, models = md.count(body + 4, 128),
         mb = md.rel(body, body + 12),
         ob = tx.rel(optbase + b * 8, optbase + b * 8 + 4);
    require(tx.u(optbase + b * 8) == models, "PC model count differs");
    const bool grouped=csgo49||models>1||(models==1&&md.u(mb+80)==0);
    {
      require(models && md.u(body+8)==expectedBodyBase,"PC bodygroup base differs");
      expectedBodyBase=checked_multiply(expectedBodyBase,models);
      const auto originalBodyName=md.text(md.rel(body,body));
      require(!originalBodyName.empty(),"PC empty body name");
      if(grouped)appendQc(qc,"$bodygroup "+qcString(uniqueQcName(originalBodyName,usedQcBodyNames))+"\n{\n");
    }
    modelsTotal += models;
    require(modelsTotal <= 128, "PC aggregate model budget exceeded");
    md.span(mb, models, 148);
    tx.span(ob, models, 8);
    for (std::size_t m = 0; m < models; ++m) {
      auto model = mb + m * 148, nm = md.count(model + 72, 32768),
           meshes = md.rel(model, model + 76), nv = md.count(model + 80),
           vb = md.count(model + 84);
      require(vb % 48 == 0 && vb / 48 <= vertices && nv <= vertices - vb / 48,
              "PC model VVD range differs");
      md.span(meshes, nm, 116);
      auto optimized = ob + m * 8;
      require(tx.u(optimized) == 1, "PC multiple LODs unsupported");
      auto lod = tx.rel(optimized, optimized + 4);
      require(tx.u(lod) == nm, "PC mesh count differs");
      auto ombase = tx.rel(lod, lod + 4);
      tx.span(ombase, nm, 9);
      std::ostringstream out;
      out.imbue(std::locale::classic());
      out << std::setprecision(17) << "version 1\nnodes\n";
      for (auto &bone : bind.bones)
        out << bone.id << " \"" << bone.name << "\" " << bone.parent << '\n';
      out << "end\nskeleton\ntime 0\n";
      for (auto &p : pose.poses)
        out << p.bone << ' ' << p.x << ' ' << p.y << ' ' << p.z << ' ' << p.rx
            << ' ' << p.ry << ' ' << p.rz << '\n';
      out << "end\ntriangles\n";
      std::size_t covered = 0;
      for (std::size_t j = 0; j < nm; ++j) {
        auto mesh = meshes + j * 116, material = md.count(mesh),
             count = md.count(mesh + 8), first = md.count(mesh + 12);
        require(md.rel(mesh, mesh + 4) == model && first == covered &&
                    first <= nv && count <= nv - first && material < refs,
                "PC mesh range differs");
        covered += count;
        material = md.h(skin + material * 2);
        require(material < textures, "PC skin material invalid");
        // PC SMD permits quoted material tokens, including names with spaces.
        const auto& materialName=names[material];
        require(materialName.size() <= 259 &&
                    materialName.find_first_of("\r\n\"\\") == std::string::npos &&
                    materialName.find("//") == std::string::npos &&
                    materialName.find("/*") == std::string::npos && materialName != "end",
                "PC material outside SMD profile");
        auto om = ombase + j * 9, ng = tx.count(om), gb = tx.rel(om, om + 4);
        require(tx.b(om + 8) == 0, "requires PC VTX25/27 mesh profile");
        const std::size_t groupStride=csgo49?33:25,stripStride=csgo49?35:27;
        tx.span(gb, ng, groupStride);
        for (std::size_t g = 0; g < ng; ++g) {
          auto groupAt = gb + g * groupStride, nvert = tx.count(groupAt),
               vo = tx.rel(groupAt, groupAt + 4), ni = tx.count(groupAt + 8),
               io = tx.rel(groupAt, groupAt + 12), ns = tx.count(groupAt + 16),
               so = tx.rel(groupAt, groupAt + 20);
          const auto groupFlags = tx.b(groupAt + 24);
          require(groupFlags == 0 || groupFlags == 2,
                  "PC strip group unsupported");
          const bool hardware = (groupFlags & 2) != 0;
          tx.span(vo, nvert, 9);
          tx.span(io, ni, 2);
          tx.span(so, ns, stripStride);
          if(csgo49){const auto topology=tx.count(groupAt+25);tx.span(tx.rel(groupAt,groupAt+29),topology,2);}
          std::array<int, 128> palette;
          palette.fill(-1);
          work += ng + ns;
          require(work <= 1000000, "PC work budget exceeded");
          for (std::size_t s = 0; s < ns; ++s) {
            auto strip = so + s * stripStride, n = tx.count(strip),
                 start = tx.count(strip + 4), vc = tx.count(strip + 8),
                 fv = tx.count(strip + 12), sf = std::size_t(tx.b(strip + 18)),
                 changes = tx.count(strip + 19, 128),
                 cb = tx.rel(strip, strip + 23);
            require(start <= ni && n <= ni - start && fv <= nvert &&
                        vc <= nvert - fv && (sf == 1 || sf == 2) &&
                        (sf != 1 || n % 3 == 0),
                    "PC strip range invalid");
            tx.span(cb, changes, 8);
            if(csgo49){const auto topology=tx.count(strip+27);tx.span(tx.rel(strip,strip+31),topology,2);}
            require(hardware || changes == 0,
                    "software strip has hardware palette changes");
            work += n + changes;
            require(work <= 1000000, "PC work budget exceeded");
            for (std::size_t k = 0; k < changes; ++k) {
              auto slot = tx.count(cb + k * 8, 127);
              auto bone = tx.i(cb + k * 8 + 4);
              require(bone >= -1 && bone < std::int64_t(bones),
                      "PC palette bone invalid");
              palette[slot] = int(bone);
            }
            auto index = [&](std::size_t k) {
              auto v = tx.h(io + (start + k) * 2);
              require(v >= fv && v - fv < vc, "PC strip vertex invalid");
              return v;
            };
            for (std::size_t k = (sf == 1 ? 0 : 2); k < n;
                 k += (sf == 1 ? 3 : 1)) {
              std::array<unsigned, 3> tri =
                  sf == 1
                      ? std::array<unsigned, 3>{index(k), index(k + 1),
                                                index(k + 2)}
                      : std::array<unsigned, 3>{index(k % 2 ? k - 1 : k - 2),
                                                index(k % 2 ? k - 2 : k - 1),
                                                index(k)};
              if (tri[0] == tri[1] || tri[1] == tri[2] || tri[0] == tri[2])
                continue;
              require(++triangles <= 1000000, "PC triangle budget exceeded");
              if (materialName.find_first_of(" \t") != std::string::npos)
                out << '"' << materialName << '"' << '\n';
              else
                out << materialName << '\n';
              for (auto idx : tri) {
                auto ov = vo + idx * 9;
                auto original = tx.h(ov + 4);
                require(original < count, "PC original vertex invalid");
                auto at = vertexbase + vb + (first + original) * 48;
                auto nw = vd.b(at + 15);
                require(nw >= 1 && nw <= 3 && tx.b(ov + 3) == nw,
                        "PC influence count differs");
                double sum = 0;
                std::set<unsigned> influence, weightIndices;
                for (unsigned w = 0; w < nw; ++w) {
                  auto id = tx.b(ov + w), slot = tx.b(ov + 6 + w),
                       bone = vd.b(at + 12 + w);
                  auto weight = vd.f(at + w * 4);
                  require(id < nw && weightIndices.insert(id).second &&
                              (hardware
                                   ? (slot < 128 &&
                                      palette[slot] == int(vd.b(at + 12 + id)))
                                   : slot == vd.b(at + 12 + id)) &&
                              bone < bones && influence.insert(bone).second &&
                              weight >= 0 && weight <= 1,
                          "PC palette or weight invalid");
                  sum += weight;
                }
                require(std::abs(sum - 1) <= 1e-4, "PC weight sum invalid");
                double x = vd.f(at + 16), y = vd.f(at + 20), z = vd.f(at + 24),
                       nx = vd.f(at + 28), ny = vd.f(at + 32),
                       nz = vd.f(at + 36);
                const auto normalLength2=nx*nx+ny*ny+nz*nz;
                require(std::isfinite(normalLength2) &&
                            (normalLength2 <= 1e-12 || std::abs(normalLength2 - 1) <= 0.002),
                        "PC normal invalid");
                if(normalLength2<=1e-12){nx=0;ny=0;nz=1;}
                out << vd.b(at + 12) << ' ' << y << ' ' << -x << ' ' << z << ' '
                    << ny << ' ' << -nx << ' ' << nz << ' ' << vd.f(at + 40)
                    << ' ' << 1 - vd.f(at + 44) << ' ' << nw;
                for (unsigned w = 0; w < nw; ++w)
                  out << ' ' << vd.b(at + 12 + w) << ' ' << vd.f(at + w * 4);
                out << '\n';
              }
              require(out.tellp() >= 0 &&
                          std::uint64_t(out.tellp()) <= 256ull * 1024 * 1024 - used,
                      "PC output byte budget exceeded");
            }
          }
        }
      }
      require(covered == nv, "PC mesh coverage differs");
      out << "end\n";
      auto name =
          "body_" + std::to_string(b) + "_model_" + std::to_string(m) + ".smd";
      auto text = out.str();
      if(grouped && !nv){require(!nm,"PC blank model has meshes");appendQc(qc,"  blank\n");continue;}
      used += text.size();
      require(used <= 256ull * 1024 * 1024, "PC output byte budget exceeded");
      files.push_back({name, std::move(text)});
      if(grouped)appendQc(qc,"  studio "+qcString(name)+"\n");
      else appendQc(qc,"$body "+qcString(uniqueQcName("body_" + std::to_string(b) + "_model_" +
            std::to_string(m),usedQcBodyNames))+" \"" + name + "\"\n");
    }
    if(grouped)appendQc(qc,"}\n");
  }
  auto animations = recover_pc_raw_animations(group.mdl, bind);
  for (auto &file : animations.files) {
    require(file.text.size() <= 64 * 1024 * 1024 - used,
            "PC project output budget exceeded");
    used += file.text.size();
    files.push_back(std::move(file));
  }
  // Samples are intentionally not added as QC sequences: Delta, IK and
  // original sequence semantics have not been reconstructed.
  require(qc.size()<=projectBudget-used,"PC project output budget exceeded");
  used+=qc.size();
  files.push_back({"model.qc", std::move(qc)});
  files.push_back(
      {"extraction-report.json",
       std::string("{\n  \"profile\": \"")+(csgo49?"CSGO MDL49/model148 VTX33/35 VVD4":"PC MDL48/model148 VTX25/27 VVD4")+"\",\n  \"partial\": "
       "true,\n  \"bones\": " +
           std::to_string(bones) +
           ",\n  \"triangles\": " + std::to_string(triangles) +
           ",\n  \"bodygroupsRecovered\": " + (csgo49?"true":"false") +
           ",\n  \"materialDirectoriesRecovered\": " + (csgo49?"true":"false") +
           ",\n  \"skinFamiliesRecovered\": " + (csgo49?"true":"false") +
           ",\n  \"includedModels\": " + includedModels +
           ",\n  \"includeDependenciesResolved\": false" +
           ",\n  \"localSequences\": " + localSequences +
           ",\n  \"animationDescriptions\": " + animations.reportJson +
           ",\n  \"omitted\": [\"unsupported animations, all sequence "
           "semantics and Delta base composition\", "
           "\"IK, movement, includes, procedural bones and controllers\", "
           "\"Flex and PHY; CSGO hitboxes\", \"other LODs\", "
           "\"material files and original QC metadata\"],\n"
           "  \"sequenceSemanticsRecovered\": false,\n"
           "  \"recompileReady\": false,\n"
           "  \"recompileBlockers\": [\"sequence semantics were not reconstructed\", \"IK rules were not reconstructed\", \"Flex, PHY and original QC command history were not reconstructed\"" +
           (includeCount?std::string(", \"included model dependencies were not resolved\""):std::string{})+
           "]\n}\n"});
  require(files.back().text.size()<=projectBudget-used,"PC project output budget exceeded");
  return files;
}
} // namespace model_toolchain
