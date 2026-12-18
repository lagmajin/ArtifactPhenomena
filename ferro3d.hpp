#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Time-direct ferrofluid staged as a height field, presented through an
// oblique 2.5D projection. The magnetic field and the free surface are not
// solved as a coupled 3D system: spike growth is gated by a dipole-like field
// over a seeded hexagonal lattice, normals shade the relief, and the top-view
// field is reprojected with depth compression and distance fog. One magnet
// drifts on a slow Lissajous path. Every frame is a pure function of time, so
// the instance is seekable in both directions.
struct Ferro3D {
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
    struct Magnet { float x,y,strength,height; };
    static Magnet magnet(float t,float ph1,float ph2){
        float a1=t*0.24f+ph1, a2=t*0.19f+ph2;
        float x=960*(0.5f+0.27f*std::sin(a1));
        float y=540*(0.5f+0.20f*std::cos(a2));
        float s=1.35f+0.07f*std::sin(t*0.31f+ph1*1.7f);
        return {x,y,s,72.f};
    }
    // Axial dipole falloff (d^3/r^3): compact pool directly under the magnet.
    static float field(float x,float y,const Magnet& m){
        float dx=x-m.x, dy=y-m.y;
        float rho2=dx*dx+dy*dy;
        float d2=m.height*m.height;
        float r2=rho2+d2;
        return m.strength*d2*m.height/(r2*std::sqrt(r2));
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("ferro3d dimensions");
        const float seconds=frame/std::max(fps,1.f);
        const float ph1=hash(seed+101u)*6.2831853f;
        const float ph2=hash(seed+202u)*6.2831853f;
        const float warpOff=hash(seed+303u)*40.f;
        const Magnet m=magnet(seconds,ph1,ph2);

        constexpr int W=960,H=540,N=W*H;
        std::vector<float> height(N), alpha(N);

        tbb::parallel_for(0,H,[&](int y){
            for(int x=0;x<W;++x){
                int i=y*W+x;
                float B=field((float)x,(float)y,m);
                alpha[i]=smooth(0.10f,0.26f,B);
                float bulge=9.f*smooth(0.06f,0.50f,B);
                float crit=smooth(0.40f,0.58f,B);

                float n1=noise(x*0.018f+warpOff, y*0.018f, seed);
                float n2=noise(x*0.018f+warpOff+31.7f, y*0.018f+17.3f, seed);
                float wx=x+(n1-0.5f)*18.f;
                float wy=y+(n2-0.5f)*18.f;
                const float k=6.2831853f/32.f;
                float p=std::cos(k*wx)
                       +std::cos(k*(-0.5f*wx+0.8660254f*wy))
                       +std::cos(k*(-0.5f*wx-0.8660254f*wy));
                float lattice=std::pow(std::clamp((p+1.5f)/4.5f,0.f,1.f),2.2f);
                float drive=0.65f+0.35f*std::clamp(B/1.35f,0.f,1.f);
                float spike=52.f*crit*lattice*drive;
                height[i]=bulge+spike;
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

                float r=0.012f+0.10f*diff+0.90f*spec+0.20f*fres;
                float g=0.016f+0.13f*diff+0.95f*spec+0.26f*fres;
                float b=0.026f+0.20f*diff+1.00f*spec+0.38f*fres;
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
        // Inverse oblique projection: each screen pixel maps back onto the
        // ground plane. Depth is compressed toward a horizon, the far side is
        // narrower, and distance fog thins it. Pools outside the field are
        // already transparent in `inner`, so no ground slab is composited.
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
