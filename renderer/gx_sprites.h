#pragma once
#include "gx_vertices.h"
#include "gx_transforms.h"
#include "gx_materials.h"
#include <cmath>
#include <span>
// [PZ2] Flames, sparks and light spots: the game works out where they are on the screen by itself and draws them flat, but with their depth, behind and in front of things.
// When the picture is drawn from a slightly different camera than the game's (between two steps, or with the mouse's last word) they have to move with the scene.
namespace gx {
inline bool depth_sprite(const DrawPacket& d) {   // flat, tested against the depth of the scene, writing none, over the whole picture
    if(!d.texture || d.texture->gpu_only) return false;   // the game's own glow: copies of the picture laid over it, exactly on the nearest depth
    return d.transforms->projection[3][3]!=0 && (d.uniforms->pixel[1]&31)==7 && d.blend.mode==1 && d.state->viewport && (*d.state->viewport)[2]>=600 && d.state->descriptors[0]==Mode::none;
}
inline void carry_sprites(std::span<Vertex> vertices,const Transforms& flat,const Projection& scene,const std::array<std::array<float,4>,3>& view) {
    const auto& o=flat.projection; const auto r=std::min<uint32_t>(flat.current,61); const auto &mx=flat.position_rows[r],&my=flat.position_rows[r+1],&mz=flat.position_rows[r+2]; const auto& s=scene;
    const float ax=o[0][0]*mx[0],ay=o[1][1]*my[1],az=o[2][2]*mz[2]; if(!(std::abs(ax)>1e-9f) || !(std::abs(ay)>1e-9f) || !(std::abs(s[0][0])>1e-6f) || !(std::abs(s[1][1])>1e-6f) || s[3][2]==0) return;
    for(auto& v:vertices) {   // only what changes is added, in doubles: far away the depth of a glow differs from its lamp's in the last bits
        const auto& p=v.position; const double ex=double(mx[0])*p[0]+double(mx[1])*p[1]+double(mx[2])*p[2]+mx[3],ey=double(my[0])*p[0]+double(my[1])*p[1]+double(my[2])*p[2]+my[3],ez=double(mz[0])*p[0]+double(mz[1])*p[1]+double(mz[2])*p[2]+mz[3];
        const double x=o[0][0]*ex+o[0][3],y=o[1][1]*ey+o[1][3],d=o[2][2]*ez+o[2][3],below=d*s[3][2]-s[2][2]; if(!(std::abs(below)>1e-12)) continue;
        const double z=s[2][3]/below,w=s[3][2]*z; if(!(w>0) || !std::isfinite(z)) continue;
        const double a[3]={(x*w-s[0][2]*z)/s[0][0],(y*w-s[1][2]*z)/s[1][1],z}; double m[3]; for(int i=0;i<3;++i) { m[i]=view[i][3]; for(int k=0;k<3;++k) m[i]+=(double(view[i][k])-(i==k))*a[k]; }   // how far it goes
        const double b[3]={a[0]+m[0],a[1]+m[1],a[2]+m[2]},w2=s[3][2]*b[2]; if(!(w2>1)) { v.position[0]=1e7f; continue; }   // behind the camera now
        const double px=(s[0][0]*a[0]+s[0][2]*z)/w,py=(s[1][1]*a[1]+s[1][2]*z)/w;
        v.position[0]+=float(((s[0][0]*b[0]+s[0][2]*b[2])/w2-px)/ax); v.position[1]+=float(((s[1][1]*b[1]+s[1][2]*b[2])/w2-py)/ay); if(std::abs(az)>1e-12f) v.position[2]+=float(-double(s[2][3])*m[2]/(double(s[3][2])*b[2]*z)/az);
    }
}
}
