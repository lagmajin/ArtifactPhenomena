#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Time-direct sintering of a porous powder compact, presented through an
// oblique 2.5D projection. This is a visual approximation, not a phase-field
// solve: an organic pore lattice in a warped powder disc shrinks as a
// time-driven densification front advances, the compact contracts slightly
// and its rim rounds. Value noise supplies powder/pore heterogeneity.
// Allen-Cahn interface energy, crystal orientation, grain boundaries and
// true 3D geometry are omitted; unlike the grid Effect::Sintering there is
// no persistent solid-fraction field integrated by neighbour stencils.
// Every frame is a pure function of time, so the instance is seekable both ways.
struct Sinter3D {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static float hash(uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return (x>>8)/16777216.f;
    }
    static float noise(float x,float y,unsigned s){
        int i=(int)std::floor(x), j=(int)std::floor(y);
        float u=x-i, v=y-j;
        u=u*u*(3-2*u); v=v*v*(3-2*v);
        unsigned k=s+(unsigned)i+4099u*(unsigned)j;
        return (1-v)*((1-u)*hash(k)+u*hash(k+1))+
               v*((1-u)*hash(k+4099u)+u*hash(k+4100u));
    }
    static float smooth(float e0,float e1,float x){
        float t=std::clamp((x-e0)/(e1-e0),0.f,1.f);
        return t*t*(3-2*t);
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("sinter3d dimensions");
        const float seconds=frame/std::max(fps,1.f);
        const float ph1=hash(seed+101u)*6.2831853f;
        const float ph2=hash(seed+202u)*6.2831853f;
        const float warpOff=hash(seed+303u)*40.f;

        constexpr int W=960,H=540,N=W*H;
        std::vector<float> height(N), alpha(N);

        const float cx=W*(0.5f+0.04f*std::sin(ph1));
        const float cy=H*(0.5f+0.04f*std::cos(ph2));
        // Slow densification; pores shrink and the compact contracts a little.
        const float dens=std::clamp(0.12f+0.085f*seconds,0.f,1.f);
        const float pulse=0.9f+0.1f*std::sin(seconds*1.3f+ph2);
        const float R=150.f*(1.f-0.06f*dens);
        const float period=52.f;

        tbb::parallel_for(0,H,[&](int y){
            for(int x=0;x<W;++x){
                int i=y*W+x;
                float n1=noise(x*0.018f+warpOff, y*0.018f, seed);
                float n2=noise(x*0.018f+warpOff+31.7f, y*0.018f+17.3f, seed);
                float wx=x+(n1-0.5f)*22.f;
                float wy=y+(n2-0.5f)*22.f;
                float dx=wx-cx, dy=wy-cy;
                float rho=std::sqrt(dx*dx+dy*dy);

                float compact=smooth(R+14.f, R-10.f, rho);
                // Organic pore lattice in warped coordinates; some sites are
                // absent and each pore has a seeded size.
                float gx=wx/period, gy=wy/period;
                float fx=gx-std::floor(gx), fy=gy-std::floor(gy);
                float dcx=(fx-0.5f)*period, dcy=(fy-0.5f)*period;
                float dp=std::sqrt(dcx*dcx+dcy*dcy);
                float poreSeed=noise(std::floor(gx)*3.1f+warpOff,
                                     std::floor(gy)*3.1f, seed+11u);
                float poreOn=smooth(0.35f,0.60f,poreSeed);
                float rpore=(10.f+6.f*poreSeed)*(1.f-0.8f*dens);
                float pore=compact*poreOn*smooth(rpore+3.f, rpore-3.f, dp);
                float solid=compact*(1.f-pore);
                float grain=0.5f+0.5f*n2;

                float bed=4.f*solid*(0.7f+0.6f*grain);
                float poreRim=compact*poreOn
                              *std::exp(-((dp-rpore)*(dp-rpore))/(2.f*7.f*7.f))
                              *(1.f-0.5f*dens);
                float edge=std::exp(-((rho-R)*(rho-R))/(2.f*16.f*16.f))*compact;
                float dome=16.f*solid*(0.6f+0.4f*dens)*pulse;

                height[i]=bed+8.f*poreRim+10.f*edge+dome;
                float compactA=0.82f*solid;
                float poreA=0.10f*pore;
                float rimA=0.22f*poreRim+0.18f*edge;
                alpha[i]=std::clamp(std::max(compactA, std::max(poreA, rimA)),0.f,1.f);
            }
        });

        // View straight down for the analytic normals; the final pass
        // reprojects this shaded top view into the oblique 2.5D camera.
        float lx=-0.45f, ly=-0.55f, lz=0.70f;
        float li=1.f/std::sqrt(lx*lx+ly*ly+lz*lz);
        lx*=li; ly*=li; lz*=li;
        float hx=lx, hy=ly, hz=lz+1.f;
        float hi=1.f/std::sqrt(hx*hx+hy*hy+hz*hz);
        hx*=hi; hy*=hi; hz*=hi;

        std::vector<RGBA> inner(N);
        tbb::parallel_for(0,H,[&](int y){
            int yu=std::max(0,y-1), yd=std::min(H-1,y+1);
            for(int x=0;x<W;++x){
                int i=y*W+x;
                int xl=std::max(0,x-1), xr=std::min(W-1,x+1);
                float dhdx=(height[y*W+xr]-height[y*W+xl])*0.5f;
                float dhdy=(height[yd*W+x]-height[yu*W+x])*0.5f;
                const float ns=0.9f;
                float nx=-dhdx*ns, ny=-dhdy*ns, nz=1.f;
                float ni=1.f/std::sqrt(nx*nx+ny*ny+nz*nz);
                nx*=ni; ny*=ni; nz*=ni;

                float diff=std::max(0.f,nx*lx+ny*ly+nz*lz);
                float ndh=std::max(0.f,nx*hx+ny*hy+nz*hz);
                float spec=std::pow(ndh,55.f);
                float fres=std::pow(std::clamp(1.f-nz,0.f,1.f),2.2f);

                // Cool dull ceramic/metal powder with a bright specular rim.
                float r=0.025f+0.11f*diff+0.95f*spec+0.24f*fres;
                float g=0.030f+0.14f*diff+0.98f*spec+0.32f*fres;
                float b=0.040f+0.20f*diff+1.00f*spec+0.42f*fres;
                float a=alpha[i];
                r=std::clamp(r,0.f,1.f);
                g=std::clamp(g,0.f,1.f);
                b=std::clamp(b,0.f,1.f);
                inner[i]={r*a,g*a,b*a,a};
            }
        });

        std::vector<RGBA> out((size_t)w*h);
        auto mix=[](const RGBA& a,const RGBA& b,float u){
            return RGBA{a.r+(b.r-a.r)*u,a.g+(b.g-a.g)*u,
                        a.b+(b.b-a.b)*u,a.a+(b.a-a.a)*u};
        };
        // Inverse oblique projection onto the ground plane with depth
        // compression, narrowing and distance fog. Pools outside the field
        // are already transparent in `inner`, so no ground slab is composited.
        tbb::parallel_for(0,h,[&](int py){
            float horizon=h*0.16f;
            float q=(py+0.5f-horizon)/(h-horizon);
            if(q<=0.f){
                for(int px=0;px<w;++px) out[(size_t)py*w+px]=RGBA{};
                return;
            }
            q=std::clamp(q,0.f,1.f);
            float yv=std::pow(q,1.7f);
            float iyf=yv*(H-1);
            float sx=0.30f+0.70f*std::pow(q,0.8f);
            float fog=0.72f+0.28f*q;
            int iv=(int)iyf, id=std::min(H-1,iv+1);
            float vv=iyf-iv;
            for(int px=0;px<w;++px){
                float ixf=W*0.5f+((px+0.5f)/w-0.5f)*W/sx;
                if(ixf<0.f || ixf>W-1){
                    out[(size_t)py*w+px]=RGBA{};
                    continue;
                }
                int il=(int)ixf, ir=std::min(W-1,il+1);
                float u=ixf-il;
                RGBA top=mix(inner[iv*W+il],inner[iv*W+ir],u);
                RGBA bot=mix(inner[id*W+il],inner[id*W+ir],u);
                RGBA p=mix(top,bot,vv);
                out[(size_t)py*w+px]={p.r*fog,p.g*fog,p.b*fog,p.a*fog};
            }
        });
        return out;
    }
};
}
