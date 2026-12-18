#include "model_toolchain/resource_group.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/physics.h"
#include "model_toolchain/animated_group.h"
#include "model_toolchain/group_read.h"
#include "phy_properties.h"
#include "phy_surface.h"
#include "resource_vvd.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
namespace model_toolchain {
namespace {
struct View {
  std::vector<std::uint8_t> bytes;
  void span(std::size_t at, std::size_t n) const {
    if (at > bytes.size() || n > bytes.size() - at)
      throw std::runtime_error("truncated resource span");
  }
  unsigned u(std::size_t at) const { return read_u32(bytes, at); }
  std::size_t count(std::size_t at, std::size_t limit = 1000000) const {
    auto n = u(at);
    if (n > limit)
      throw std::runtime_error("resource count budget exceeded");
    return n;
  }
  std::size_t rel(std::size_t owner, std::size_t field, std::size_t n) const {
    const auto raw = u(field);
    const std::int64_t displacement = raw <= 0x7fffffff
                                          ? std::int64_t(raw)
                                          : std::int64_t(raw) - 0x100000000LL;
    const auto target = std::int64_t(owner) + displacement;
    if (target < 0)
      throw std::runtime_error("resource relative offset before file");
    auto at = std::size_t(target);
    span(at, n);
    return at;
  }
  void finite(std::size_t at) const {
    auto bits = u(at);
    float f;
    std::memcpy(&f, &bits, 4);
    if (!std::isfinite(f))
      throw std::runtime_error("nonfinite resource value");
  }
};
std::string quote(const std::string &s) {
  std::string out = "\"";
  const char *hex = "0123456789abcdef";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += char(c);
    } else if (c < 32 || c >= 127) {
      out += "\\u00";
      out += hex[c >> 4];
      out += hex[c & 15];
    } else
      out += char(c);
  }
  return out + '"';
}
View load(const std::filesystem::path &path, std::size_t &retained) {
  View v;
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw std::runtime_error("cannot open resource");
  char chunk[4096];
  while (in.read(chunk, sizeof(chunk)) || in.gcount()) {
    auto n = std::size_t(in.gcount());
    if (n > 64 * 1024 * 1024 - retained)
      throw std::runtime_error("resource group byte budget exceeded");
    retained += n;
    v.bytes.insert(v.bytes.end(), chunk, chunk + n);
  }
  if (!in.eof())
    throw std::runtime_error("resource read failed");
  return v;
}
// Walk each LOD separately. This validates containers/ranges, not skinning,
// material replacement semantics or MDL/VVD vertex remapping.
std::string vtx(const View &v, unsigned checksum, const View &md) {
  v.span(0, 36);
  if (v.u(0) != 7 || v.u(16) != checksum)
    throw std::runtime_error("VTX version/checksum mismatch");
  auto lods = v.count(20, 8), bodies = v.count(28, 4096);
  if (!lods)
    throw std::runtime_error("VTX has no LOD");
  auto replacementLists = v.rel(0, 24, lods * 8);
  std::size_t replacementWork = 0;
  for (std::size_t l = 0; l < lods; ++l) {
    auto list = replacementLists + l * 8, n = v.count(list, 65536);
    auto entries = v.rel(list, list + 4, n * 6);
    for (std::size_t i = 0; i < n; ++i) {
      auto entry = entries + i * 6, name = v.rel(entry, entry + 2, 1);
      bool ended = false;
      for (std::size_t j = 0; j < 4096 && name + j < v.bytes.size(); ++j) {
        if (++replacementWork > 4000000)
          throw std::runtime_error("VTX replacement text budget exceeded");
        if (v.bytes[name + j] == 0) {
          ended = true;
          break;
        }
      }
      if (!ended)
        throw std::runtime_error("VTX replacement name unterminated");
    }
  }
  const bool mapped = md.u(4) == 48;
  std::size_t mdlBodies = 0;
  if (mapped) {
    md.span(0, 240);
    if (md.count(232, 4096) != bodies)
      throw std::runtime_error("MDL/VTX body count mismatch");
    mdlBodies = md.rel(0, 236, bodies * 16);
  }
  auto base = v.rel(0, 32, bodies * 8);
  std::size_t meshes = 0, groups = 0, strips = 0, indices = 0, work = 0;
  auto budget = [&](std::size_t n) {
    work = checked_add(work, n);
    if (work > 4000000)
      throw std::runtime_error("VTX traversal budget exceeded");
  };
  for (std::size_t b = 0; b < bodies; ++b) {
    auto body = base + b * 8, nm = v.count(body, 4096),
         models = v.rel(body, body + 4, nm * 8);
    budget(nm);
    std::size_t mdlModels = 0;
    if (mapped) {
      auto bodyAt = mdlBodies + b * 16;
      if (md.count(bodyAt + 4, 4096) != nm)
        throw std::runtime_error("MDL/VTX model count mismatch");
      mdlModels = md.rel(bodyAt, bodyAt + 12, nm * 148);
    }
    for (std::size_t m = 0; m < nm; ++m) {
      auto model = models + m * 8, nl = v.count(model, 8),
           ls = v.rel(model, model + 4, nl * 12);
      if (nl != lods)
        throw std::runtime_error("VTX model LOD count differs");
      std::size_t mdlMeshes = 0, mdlMeshCount = 0;
      if (mapped) {
        auto modelAt = mdlModels + m * 148;
        mdlMeshCount = md.count(modelAt + 72);
        mdlMeshes = md.rel(modelAt, modelAt + 76, mdlMeshCount * 116);
      }
      for (std::size_t l = 0; l < nl; ++l) {
        auto lod = ls + l * 12, n = v.count(lod),
             ms = v.rel(lod, lod + 4, n * 9);
        if (mapped && n != mdlMeshCount)
          throw std::runtime_error("MDL/VTX mesh count mismatch");
        v.finite(lod + 8);
        budget(n);
        meshes += n;
        for (std::size_t k = 0; k < n; ++k) {
          auto mesh = ms + k * 9;
          std::size_t mdlVertexLimit = 65536;
          if (mapped) {
            auto meshAt = mdlMeshes + k * 116;
            if (md.rel(meshAt, meshAt + 4, 148) != mdlModels + m * 148)
              throw std::runtime_error("MDL mesh owner mismatch");
            mdlVertexLimit = md.count(meshAt + 52 + l * 4);
            if (mdlVertexLimit > md.count(meshAt + 8))
              throw std::runtime_error("MDL mesh LOD count exceeds root mesh");
          }
          bool wide = v.bytes[mesh + 8] & 128;
          auto ng = v.count(mesh),
               gs = v.rel(mesh, mesh + 4, ng * (wide ? 33 : 25));
          budget(ng);
          groups += ng;
          for (std::size_t g = 0; g < ng; ++g) {
            auto group = gs + g * (wide ? 33 : 25), nv = v.count(group, 65536),
                 vs = v.rel(group, group + 4, nv * 9);
            auto ni = v.count(group + 8), ix = v.rel(group, group + 12, ni * 2);
            auto ns = v.count(group + 16),
                 ss = v.rel(group, group + 20, ns * (wide ? 35 : 27));
            budget(nv + ni + ns);
            indices += ni;
            strips += ns;
            if (bool(v.bytes[group + 24] & 128) != wide)
              throw std::runtime_error("VTX group layout flags differ");
            for (std::size_t j = 0; j < nv; ++j) {
              if (v.bytes[vs + j * 9 + 3] > 3)
                throw std::runtime_error("VTX vertex weight count invalid");
              auto at = vs + j * 9;
              const auto original =
                  unsigned(v.bytes[at + 4]) | (unsigned(v.bytes[at + 5]) << 8);
              if (mapped && original >= mdlVertexLimit)
                throw std::runtime_error(
                    "VTX original vertex exceeds MDL mesh LOD");
            }
            for (std::size_t j = 0; j < ni; ++j) {
              auto value = unsigned(v.bytes[ix + j * 2]) |
                           (unsigned(v.bytes[ix + j * 2 + 1]) << 8);
              if (value >= nv)
                throw std::runtime_error("VTX index out of range");
            }
            for (std::size_t j = 0; j < ns; ++j) {
              auto s = ss + j * (wide ? 35 : 27), count = v.count(s),
                   first = v.count(s + 4), verts = v.count(s + 8),
                   start = v.count(s + 12);
              if (first > ni || count > ni - first || start > nv ||
                  verts > nv - start)
                throw std::runtime_error("VTX strip range invalid");
              auto flags = v.bytes[s + 18];
              if (flags != 1 && flags != 2)
                throw std::runtime_error("VTX topology flags unsupported");
              if (flags == 1 && count % 3)
                throw std::runtime_error("VTX trilist index count invalid");
              budget(count);
              for (std::size_t k = 0; k < count; ++k) {
                auto offset = ix + (first + k) * 2;
                auto index = unsigned(v.bytes[offset]) |
                             (unsigned(v.bytes[offset + 1]) << 8);
                if (index < start || index - start >= verts)
                  throw std::runtime_error(
                      "VTX strip index outside vertex interval");
              }
              auto changes = v.count(s + 19);
              v.rel(s, s + 23, changes * 8);
              budget(changes);
              if (wide) {
                auto topology = v.count(s + 27);
                v.rel(s, s + 31, topology * 2);
              }
            }
            if (wide) {
              auto topology = v.count(group + 25);
              v.rel(group, group + 29, topology * 2);
            }
          }
        }
      }
    }
  }
  std::ostringstream out;
  out << "\"version\":7,\"lods\":" << lods << ",\"bodies\":" << bodies
      << ",\"meshesAcrossLods\":" << meshes << ",\"groups\":" << groups
      << ",\"strips\":" << strips << ",\"indicesAcrossLods\":" << indices
      << ",\"mdlMeshLodIndicesChecked\":" << (mapped ? "true" : "false")
      << ",\"validation\":\"bounded topology structure "
         "only\",\"geometryQualified\":false";
  return out.str();
}
std::string phy(const View &v, unsigned checksum, PhyProperties* decoded = nullptr) {
  v.span(0, 16);
  if (v.u(0) != 16 || v.u(4) != 0 || v.u(12) != checksum)
    throw std::runtime_error("PHY header/checksum unsupported");
  auto solids = v.count(8, 4096);
  std::size_t at = 16, known = 0;
  PhySurfaceSummary geometry;
  for (std::size_t i = 0; i < solids; ++i) {
    auto n = v.count(at, 64 * 1024 * 1024);
    at += 4;
    v.span(at, n);
    if (n < 4)
      throw std::runtime_error("PHY solid too short");
    if (std::memcmp(v.bytes.data() + at, "VPHY", 4) == 0) {
      if (n < 28)
        throw std::runtime_error("truncated VPHY header");
      // version/modelType are serialized shorts; type zero is COLLIDE_POLY.
      if (v.u(at + 4) != 0x100)
        throw std::runtime_error("VPHY version/model type unsupported");
      if (v.u(at + 8) > n - 28 || v.u(at + 24) > n - 28 - v.u(at + 8))
        throw std::runtime_error("VPHY surface/axis map span invalid");
      for (auto field : {12u, 16u, 20u})
        v.finite(at + field);
      auto surface = inspect_phy_surface(v, at + 28, v.u(at + 8));
      geometry.hulls += surface.hulls;
      geometry.triangles += surface.triangles;
      geometry.pointReferences += surface.pointReferences;
      if (geometry.triangles > 1000000 || geometry.hulls > 100000)
        throw std::runtime_error("PHY aggregate geometry budget exceeded");
      ++known;
    }
    at += n;
  }
  if (v.bytes.size() - at > 4 * 1024 * 1024)
    throw std::runtime_error("PHY text budget exceeded");
  // Preserve opaque text; brace counts alone are not KeyValues validation.
  std::ostringstream out;
  out << inspect_phy_properties(
             std::string(v.bytes.begin() + at, v.bytes.end()), solids, decoded)
      << ',';
  out << "\"boundedHullCount\":" << geometry.hulls
      << ",\"boundedTriangleCount\":" << geometry.triangles
      << ",\"physicsCoordinateSpace\":\"unconverted local\",";
  out << "\"solids\":" << solids << ",\"vphyTaggedSolids\":" << known
      << ",\"propertyBytes\":" << v.bytes.size() - at << ",\"propertyText\":"
      << quote(std::string(v.bytes.begin() + at, v.bytes.end()))
      << ",\"validation\":\"bounded container "
         "only\",\"collisionGeometryRecovered\":false,\"constraintsDecoded\":"
         "false";
  return out.str();
}
} // namespace
static std::string audit_ragdoll(const View& md,const View& data) {
  md.span(0,408);
  if(md.u(0)!=0x54534449 || (md.u(4)!=48 && md.u(4)!=49) || md.u(76)!=md.bytes.size())
    throw std::runtime_error("ragdoll requires PC MDL48/49");
  PhyProperties properties;
  phy(data,md.u(8),&properties);
  const auto solids=data.u(8);
  const auto bones=md.count(156,128);
  if(!solids || solids>24 || !bones)throw std::runtime_error("ragdoll solid/bone count unsupported");
  std::size_t surfaceAt=16;
  for(unsigned i=0;i<solids;++i){
    const auto size=data.u(surfaceAt);surfaceAt+=4;
    if(data.u(surfaceAt)!=0x59485056)throw std::runtime_error("ragdoll requires validated VPHY solids");
    surfaceAt+=size;
  }
  // RagdollCreateObjects creates bodies and constraints in text order.
  unsigned created=0;
  for(const auto& block:properties.document.blocks){
    if(block.kind=="solid"){
      const auto& solid=properties.solids.at(created);
      if(solid.index!=created)throw std::runtime_error("ragdoll solids must be in creation order");
      ++created;
    } else if(block.kind=="ragdollconstraint" && created!=solids)
      throw std::runtime_error("ragdoll constraint before solid creation");
  }
  const auto table=md.rel(0,160,bones*216);
  auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
  std::map<std::string,unsigned> names;
  std::vector<unsigned> parents(bones), mapping(bones);
  for(unsigned i=0;i<bones;++i) {
    const auto at=table+i*216, text=md.rel(at,at,1);
    std::string name;
    for(std::size_t k=text;;++k){md.span(k,1);if(!md.bytes[k])break;if(name.size()>=4096)throw std::runtime_error("ragdoll bone name budget exceeded");name+=char(md.bytes[k]);}
    if(name.empty()||!names.emplace(fold(name),i).second)throw std::runtime_error("ragdoll duplicate/empty bone name");
    parents[i]=md.u(at+4);mapping[i]=md.u(at+172);
    if((parents[i]!=0xffffffff && parents[i]>=bones)||mapping[i]>=solids)
      throw std::runtime_error("ragdoll parent/physicsbone out of range");
    for(unsigned k=0;k<12;++k)md.finite(at+96+k*4);
    // Studio_CalcBoneToBoneTransform uses rigid inverse transforms. Reject
    // finite but scaled, reflected or singular matrices before physics reuse.
    double rotation[3][3];
    for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c){auto bits=md.u(at+96+(r*4+c)*4);float value;std::memcpy(&value,&bits,4);rotation[r][c]=value;}
    for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c){double dot=0;for(unsigned k=0;k<3;++k)dot+=rotation[r][k]*rotation[c][k];
      if(std::abs(dot-(r==c?1.0:0.0))>0.0001)throw std::runtime_error("ragdoll inverse bind is not rigid");}
    const auto determinant=rotation[0][0]*(rotation[1][1]*rotation[2][2]-rotation[1][2]*rotation[2][1])-rotation[0][1]*(rotation[1][0]*rotation[2][2]-rotation[1][2]*rotation[2][0])+rotation[0][2]*(rotation[1][0]*rotation[2][1]-rotation[1][1]*rotation[2][0]);
    if(std::abs(determinant-1)>0.0001)throw std::runtime_error("ragdoll inverse bind has reflected orientation");
  }
  for(unsigned i=0;i<bones;++i){std::set<unsigned> path;for(auto p=i;p!=0xffffffff;p=parents[p])if(!path.insert(p).second)throw std::runtime_error("ragdoll bone hierarchy cycle");}
  std::vector<int> direct(bones,-1);
  std::set<std::string> solidNames;
  for(const auto& solid:properties.solids){
    const auto name=fold(solid.name);const auto found=names.find(name);
    if(found==names.end()||!solidNames.insert(name).second)throw std::runtime_error("ragdoll solid bone missing/duplicate");
    direct[found->second]=int(solid.index);
  }
  for(unsigned i=0;i<bones;++i){
    auto p=i;while(p!=0xffffffff && direct[p]<0)p=parents[p];
    const auto expected=p==0xffffffff?0u:unsigned(direct[p]);
    if(mapping[i]!=expected)throw std::runtime_error("ragdoll physicsbone differs from StudioMDL ancestor mapping");
  }
  std::vector<int> jointParent(solids,-1);
  for(const auto& joint:properties.joints){
    if(jointParent[joint.child]!=-1)throw std::runtime_error("ragdoll duplicate joint child");
    jointParent[joint.child]=int(joint.parent);
  }
  unsigned roots=0;
  for(unsigned i=0;i<solids;++i){if(jointParent[i]<0)++roots;std::set<int> path;for(int p=int(i);p!=-1;p=jointParent[p])if(!path.insert(p).second)throw std::runtime_error("ragdoll joint cycle");}
  if(roots!=1 || properties.joints.size()!=solids-1)throw std::runtime_error("ragdoll constraints are not one connected tree");
  return "{\"structuralOnly\":true,\"engineQualified\":false,\"bones\":"+std::to_string(bones)+",\"solids\":"+std::to_string(solids)+",\"constraints\":"+std::to_string(properties.joints.size())+",\"physicsBoneMappingChecked\":true}\n";
}
std::string check_ragdoll_resources(const std::filesystem::path &mdl,const std::filesystem::path &physics) {
  std::size_t retained=0;const auto md=load(mdl,retained),data=load(physics,retained);
  return audit_ragdoll(md,data);
}
PhysicsRebuild rebuild_preserved_physics(const std::vector<std::uint8_t>& originalMdl,
 const std::vector<std::uint8_t>& originalPhy, ExperimentalBindGroup rebuilt) {
  if(originalMdl.size()+originalPhy.size()+rebuilt.mdl.size()+rebuilt.vvd.size()+rebuilt.vtx.size()>64*1024*1024)
    throw std::runtime_error("physics rebuild byte budget exceeded");
  read_experimental_group_animations(rebuilt);
  View original{originalMdl}, physics{originalPhy}, target{rebuilt.mdl};
  audit_ragdoll(original,physics);
  if(target.u(4)!=49 || target.u(76)!=target.bytes.size())throw std::runtime_error("physics target must be generated MDL49");
  PhyProperties decoded;phy(physics,original.u(8),&decoded);
  auto names=[](const View& md){
    std::map<std::string,std::size_t> result;const auto n=md.count(156,128),table=md.rel(0,160,n*216);
    for(std::size_t i=0;i<n;++i){const auto at=table+i*216,text=md.rel(at,at,1);std::string name;
      for(auto p=text;;++p){md.span(p,1);if(!md.bytes[p])break;if(name.size()>=4096)throw std::runtime_error("physics bone name budget");char c=char(md.bytes[p]);if(c>='A'&&c<='Z')c+=32;name+=c;}
      if(name.empty()||!result.emplace(name,at).second)throw std::runtime_error("duplicate physics bone name");}
    return result;
  };
  const auto before=names(original),after=names(target);
  if(before.size()!=after.size())throw std::runtime_error("physics preservation requires unchanged bone set");
  auto patch=[](std::vector<std::uint8_t>& bytes,std::size_t at,unsigned value){read_u32(bytes,at);for(unsigned i=0;i<4;++i)bytes[at+i]=std::uint8_t(value>>(i*8));};
  double maxError=0;
  for(const auto& entry:before){
    auto found=after.find(entry.first);if(found==after.end())throw std::runtime_error("physics target bone missing");
    for(unsigned k=0;k<12;++k){const auto a=entry.second+96+k*4,b=found->second+96+k*4;original.finite(a);target.finite(b);
      float x,y;auto xb=original.u(a),yb=target.u(b);std::memcpy(&x,&xb,4);std::memcpy(&y,&yb,4);
      maxError=std::max(maxError,std::abs(double(x)-y));
      if(std::abs(double(x)-y)>0.0001)throw std::runtime_error("physics bind space changed; payload transformation required");}
    // Match named parent relationships, not unstable ordinal bone IDs.
    auto parentName=[](const View& md,std::size_t at){auto p=md.u(at+4);if(p==0xffffffff)return std::string{};if(p>=md.count(156,128))throw std::runtime_error("physics target parent out of range");const auto table=md.u(160),owner=table+p*216;const auto text=md.rel(owner,owner,1);std::string s;for(auto k=text;;++k){md.span(k,1);if(!md.bytes[k])break;if(s.size()>=4096)throw std::runtime_error("physics parent name budget");char c=char(md.bytes[k]);if(c>='A'&&c<='Z')c+=32;s+=c;}return s;};
    if(parentName(original,entry.second)!=parentName(target,found->second))throw std::runtime_error("physics preservation requires unchanged named hierarchy");
    patch(rebuilt.mdl,found->second+172,original.u(entry.second+172));
  }
  // Restore typed solid payloads, then serialize sizes/header and property blocks.
  std::size_t at=16;
  for(auto& solid:decoded.document.solids){if(solid.index!=(&solid-decoded.document.solids.data()))throw std::runtime_error("physics solid blocks must be ordered");
    const auto size=physics.u(at);at+=4;solid.collisionPayload.assign(physics.bytes.begin()+at,physics.bytes.begin()+at+size);at+=size;}
  finalize_experimental_group_checksum(rebuilt);
  BinaryWriter writer(64*1024*1024);writer.u32(16);writer.u32(0);writer.u32(unsigned(decoded.document.solids.size()));writer.u32(read_u32(rebuilt.mdl,8));
  for(const auto& solid:decoded.document.solids){writer.u32(unsigned(solid.collisionPayload.size()));for(auto b:solid.collisionPayload)writer.u8(b);}
  std::ostringstream text;text.imbue(std::locale::classic());
  for(const auto& block:decoded.document.blocks){text<<block.kind<<" {\n";for(const auto& field:block.fields)text<<'"'<<field.first<<"\" \""<<field.second<<"\"\n";text<<"}\n";}
  for(unsigned char c:text.str())writer.u8(c);writer.u8(0);
  auto output=writer.bytes();const auto report=audit_ragdoll(View{rebuilt.mdl},View{output});
  return {std::move(rebuilt),std::move(output),"{\"preservedExistingPayloads\":true,\"generatedConvexHulls\":false,\"maxInverseBindError\":"+std::to_string(maxError)+",\"audit\":"+report+"}\n",report};
}
std::string export_phy_local_obj(const std::filesystem::path &mdl,
                                 const std::filesystem::path &physics) {
  std::size_t retained = 0;
  const auto model = load(mdl, retained);
  model.span(0, 80);
  if (model.u(0) != 0x54534449 ||
      (model.u(4) != 44 && model.u(4) != 48 && model.u(4) != 49) ||
      model.u(76) != model.bytes.size())
    throw std::runtime_error("unsupported MDL header/length");
  const auto data = load(physics, retained);
  phy(data,
      model.u(8)); // Validate all solids and properties before generating text.
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(9)
      << "# Raw IVP physics-local coordinates; units and axes unconverted.\n"
      << "# Not a collision QC/SMD project; constraints and bone placement are "
         "not applied.\n";
  std::size_t at = 16, vertices = 0, previousHull = 0;
  for (std::size_t solid = 0; solid < data.u(8); ++solid) {
    const auto size = data.u(at);
    at += 4;
    if (data.u(at) != 0x59485056)
      throw std::runtime_error("unsupported PHY backend for geometry export");
    previousHull = static_cast<std::size_t>(-1);
    inspect_phy_surface(
        data, at + 28, data.u(at + 8),
        [&](std::size_t hull,
            const std::array<std::array<float, 3>, 3> &triangle) {
          if (vertices >= 3000000)
            throw std::runtime_error("PHY OBJ vertex budget exceeded");
          if (hull != previousHull) {
            out << "g solid_" << solid << "_hull_" << hull << '\n';
            previousHull = hull;
          }
          for (const auto &point : triangle)
            out << "v " << point[0] << ' ' << point[1] << ' ' << point[2]
                << '\n';
          out << "f " << vertices + 1 << ' ' << vertices + 2 << ' '
              << vertices + 3 << '\n';
          vertices += 3;
          if (out.tellp() > 32 * 1024 * 1024)
            throw std::runtime_error("PHY OBJ text budget exceeded");
        });
    at += size;
  }
  return out.str();
}
std::string inspect_resource_group(const std::filesystem::path &mdl) {
  std::size_t retained = 0;
  auto main = load(mdl, retained);
  main.span(0, 80);
  if (main.u(0) != 0x54534449)
    throw std::runtime_error("MDL signature invalid");
  auto version = main.u(4), checksum = main.u(8);
  if (version != 44 && version != 48 && version != 49)
    throw std::runtime_error("MDL inventory version unsupported");
  if (main.u(76) != main.bytes.size())
    throw std::runtime_error("MDL declared length differs");
  auto stem = mdl;
  stem.replace_extension();
  std::ostringstream out;
  out << "{\"structuralOnly\":true,\"mdlVersion\":" << version
      << ",\"checksum\":" << checksum << ",\"selectedVtx\":null,\"files\":[";
  bool comma = false;
  for (const auto *suffix :
       {".vvd", ".dx90.vtx", ".dx80.vtx", ".sw.vtx", ".vtx", ".phy", ".ani"}) {
    if (comma)
      out << ',';
    comma = true;
    const auto path = std::filesystem::path(stem.string() + suffix);
    out << "{\"path\":" << quote(path.string())
        << ",\"role\":" << quote(suffix);
    try {
      if (!std::filesystem::exists(path)) {
        out << ",\"status\":\"missing\"}";
        continue;
      }
      auto v = load(path, retained);
      std::string details;
      const std::string ext(suffix);
      if (ext.find("vtx") != std::string::npos)
        details = vtx(v, checksum, main);
      else if (ext == ".phy")
        details = phy(v, checksum);
      else if (ext == ".vvd") {
        const auto summary = inspect_vvd(v, checksum);
        details =
            "\"validation\":\"bounded vertices and LOD fixups\",\"lods\":" +
            std::to_string(summary.lods) + ",\"lodVertexCounts\":[";
        for (std::size_t l = 0; l < summary.lods; ++l) {
          if (l)
            details += ',';
          details += std::to_string(summary.counts[l]);
        }
        details += ']';
      } else
        details = "\"validation\":\"presence only; use explicit ANI check\"";
      out << ",\"status\":\"inspected\",\"bytes\":" << v.bytes.size() << ','
          << details;
    } catch (const std::exception &e) {
      out << ",\"status\":\"invalid\",\"diagnostic\":" << quote(e.what());
    }
    out << '}';
  }
  out << "],\"includedModels\":[";
  // Known PC48 header layout only. Root-relative virtual paths are reported,
  // never resolved against an invented game root or allowed to escape it.
  if (version == 48) {
    main.span(0, 344);
    auto count = main.count(336, 128), table = main.rel(0, 340, count * 8);
    for (std::size_t i = 0; i < count; ++i) {
      auto entry = table + i * 8, name = main.rel(entry, entry + 4, 1);
      std::string value;
      bool ended = false;
      for (std::size_t j = 0; j < 4096 && name + j < main.bytes.size(); ++j) {
        if (main.bytes[name + j] == 0) {
          ended = true;
          break;
        }
        value += char(main.bytes[name + j]);
      }
      if (!ended)
        throw std::runtime_error("MDL include name unterminated");
      if (i)
        out << ',';
      out << "{\"virtualPath\":" << quote(value)
          << ",\"status\":\"unresolved; explicit game root required\"}";
    }
  }
  out << "],\"includeDependenciesResolved\":false,\"engineQualified\":false}\n";
  return out.str();
}
} // namespace model_toolchain
