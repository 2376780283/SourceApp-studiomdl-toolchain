#include "model_toolchain/tangents.h"
#include <cmath>
#include <stdexcept>

namespace model_toolchain {
namespace {
using V=std::array<double,3>;
V sub(const V& a,const V& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
double dot(const V& a,const V& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
V cross(const V& a,const V& b) { return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}; }
V unit(const V& v) {
    const double length=std::sqrt(dot(v,v));
    if(!std::isfinite(length)||length<1e-12) throw std::runtime_error("degenerate tangent/geometry vector");
    return {v[0]/length,v[1]/length,v[2]/length};
}
struct Derivatives { V s,t; };
Derivatives derivatives(const VvdVertex& a,const VvdVertex& b,const VvdVertex& c) {
    const auto e1=sub(b.position,a.position),e2=sub(c.position,a.position);
    (void)unit(cross(e1,e2));
    const double du1=b.uv[0]-a.uv[0],dv1=b.uv[1]-a.uv[1];
    const double du2=c.uv[0]-a.uv[0],dv2=c.uv[1]-a.uv[1];
    const double det=du1*dv2-du2*dv1;
    if(!std::isfinite(det)) throw std::runtime_error("nonfinite tangent UV determinant");
    // Source leaves zero derivatives when the UV determinant vanishes.
    if(std::abs(det)<1e-12) return {};
    V s{},t{};
    for(std::size_t k=0;k<3;++k) { s[k]=(e1[k]*dv2-e2[k]*dv1)/det; t[k]=(e2[k]*du1-e1[k]*du2)/det; }
    return {unit(s),unit(t)};
}
int handedness(const V& s,const V& t,const V& normal) {
    const double orientation=dot(cross(s,t),normal);
    if(!std::isfinite(orientation)||std::abs(orientation)<1e-12) throw std::runtime_error("degenerate tangent handedness");
    return orientation<0?-1:1;
}
}
std::vector<VvdVertex> generate_tangents(const std::vector<VvdVertex>& vertices,
                                       const std::vector<std::array<std::uint32_t,3>>& triangles) {
    if(vertices.empty()||vertices.size()>1000000||triangles.empty()||triangles.size()>333333)
        throw std::runtime_error("tangent input budget/count invalid");
    for(const auto& vertex:vertices) {
        for(double value:vertex.position) if(!std::isfinite(value)) throw std::runtime_error("non-finite tangent position");
        for(double value:vertex.uv) if(!std::isfinite(value)) throw std::runtime_error("non-finite tangent UV");
        if(std::abs(dot(vertex.normal,vertex.normal)-1)>1e-4||!std::isfinite(dot(vertex.normal,vertex.normal)))
            throw std::runtime_error("tangent input normal must be unit length");
    }
    std::vector<V> sums(vertices.size(),V{0,0,0}), tsums=sums;
    std::vector<int> signs(vertices.size(),0);
    std::vector<bool> used(vertices.size(),false);
    for(const auto& triangle:triangles) {
        for(auto id:triangle) if(id>=vertices.size()) throw std::runtime_error("tangent triangle index outside vertex pool");
        const auto& a=vertices[triangle[0]]; const auto& b=vertices[triangle[1]]; const auto& c=vertices[triangle[2]];
        const auto [s,t]=derivatives(a,b,c);
        for(auto id:triangle) {
            used[id]=true;
            if(dot(s,s)==0 && dot(t,t)==0) continue;
            const int sign=handedness(s,t,vertices[id].normal);
            if(signs[id]&&signs[id]!=sign) throw std::runtime_error("mixed mirrored tangent seam requires vertex split");
            signs[id]=sign;
            for(std::size_t k=0;k<3;++k) { sums[id][k]+=s[k]; tsums[id][k]+=t[k]; }
        }
    }
    auto result=vertices;
    for(std::size_t i=0;i<vertices.size();++i) {
        if(!used[i]) throw std::runtime_error("unused tangent vertex");
        const auto& normal=vertices[i].normal;
        if(!signs[i]) {
            // Experimental fallback: Source can emit zero tangents here, while
            // our VVD contract requires an orthonormal basis. Choose the least
            // aligned axis to keep the projection numerically stable.
            std::size_t axis=0;
            for(std::size_t k=1;k<3;++k) if(std::abs(normal[k])<std::abs(normal[axis])) axis=k;
            V basis{}; basis[axis]=1;
            auto fallback=unit(cross(basis,normal));
            result[i].tangent={fallback[0],fallback[1],fallback[2],1};
            continue;
        }
        auto s=sums[i]; const double projection=dot(normal,s)/dot(normal,normal);
        for(std::size_t k=0;k<3;++k) s[k]-=normal[k]*projection;
        s=unit(s);
        const double orientation=dot(cross(s,tsums[i]),normal);
        if(!std::isfinite(orientation)||std::abs(orientation)<1e-12) throw std::runtime_error("cancelled tangent handedness");
        const int sign=orientation<0?-1:1;
        // Source determines final handedness from the accumulated basis.
        // Cross-triangle terms can change it even within one seam partition.
        result[i].tangent={s[0],s[1],s[2],double(sign)};
    }
    return result;
}
TangentMesh generate_tangent_mesh(const std::vector<VvdVertex>& vertices,
                                 const std::vector<std::array<std::uint32_t,3>>& triangles,
                                 std::size_t maxVertices) {
    if(vertices.empty()||vertices.size()>maxVertices||maxVertices>1000000||
       triangles.empty()||triangles.size()>333333)
        throw std::runtime_error("tangent mesh input/expansion budget invalid");
    TangentMesh result{vertices,triangles,{}};
    result.sourceVertices.reserve(vertices.size());
    for(std::size_t i=0;i<vertices.size();++i) result.sourceVertices.push_back(static_cast<std::uint32_t>(i));
    std::vector<int> signs(vertices.size(),0);
    // A source vertex needs at most two copies, one for each handedness.
    std::vector<std::uint32_t> opposite(vertices.size(),1000000);
    for(auto& triangle:result.triangles) {
        const auto original=triangle;
        for(auto id:original) if(id>=vertices.size()) throw std::runtime_error("tangent mesh index outside vertex pool");
        const auto [s,t]=derivatives(vertices[original[0]],vertices[original[1]],vertices[original[2]]);
        // No UV orientation is defined for degenerate triangles: do not let
        // them create mirrored seam copies or pollute a valid adjacent basis.
        if(dot(s,s)==0 && dot(t,t)==0) continue;
        for(std::size_t corner=0;corner<3;++corner) {
            const auto id=original[corner];
            const int sign=handedness(s,t,vertices[id].normal);
            if(!signs[id]) signs[id]=sign;
            if(signs[id]==sign) continue;
            if(opposite[id]==1000000) {
                if(result.vertices.size()>=maxVertices) throw std::runtime_error("tangent seam expansion budget exceeded");
                opposite[id]=static_cast<std::uint32_t>(result.vertices.size());
                result.vertices.push_back(vertices[id]); result.sourceVertices.push_back(id);
            }
            triangle[corner]=opposite[id];
        }
    }
    // Reuse strict validation and accumulation on the remapped complete material mesh.
    result.vertices=generate_tangents(result.vertices,result.triangles);
    return result;
}
}
