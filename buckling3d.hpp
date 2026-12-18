#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Time-direct compression buckling of an adhered film, presented through
// an oblique 2.5D projection. This is a visual approximation, not a shell
// or fracture solve. An adhesion field pins most of the sheet; where
// adhesion is weak, stronger in-plane compression concentrates sharper
// wrinkles and rounded blister-like lifts, suggested with anisotropic
// value-noise ridges and smooth caps. The biharmonic/FEM bending, velocity
// history, stress tensor and true debonding/adhesion mechanics of the grid
// Effect::Buckling are not integrated; there is no persistent sheet state.
// Every frame is a pure function of time, so the instance is seekable both ways.
struct Buckling3D {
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
            throw std::invalid_argument("buckling3d dimensions");
        const float seconds=frame/std::max(fps,1.f);
        const float ph1=hash(seed+101u)*6.2831853f;
        const float ph2=hash(seed+202u)*6.2831853f;
        const float warpOff=hash(seed+303u)*40.f;

        constexpr int W=960,H=540,N=W*H;
        std::vector<float> height(N), alpha(N);

        const float cx=W*(0.5f+0.04f*std::sin(ph1));
        const float cy=H*(0.5f+0.04f*std::cos(ph2));
        const float R=175.f;
        // Buckling is driven by stronger in-plane compression than paper.
        const float compress=std::clamp(0.35f+0.07f*seconds,0.f,1.f);
        const float pulse=0.90f+0.10f*std::sin(seconds*1.4f+ph2);
        const float ang=0.4f*std::sin(ph1);
        const float ca=std::cos(ang), sa=std::sin(ang);

        tbb::parallel_for(0,H,[&](int y){
            for(int x=0;x<W;++x){
                int i=y*W+x;
                float n1=noise(x*0.018f+warpOff, y*0.018f, seed);
                float n2=noise(x*0.018f+warpOff+31.7f, y*0.018f+17.3f, seed);
                float wx0=x+(n1-0.5f)*22.f;
                float wy0=y+(n2-0.5f)*22.f;
                float dx=wx0-cx, dy=wy0-cy;
                float rho=std::sqrt(dx*dx+dy*dy);
                float sheet=smooth(R+14.f, R-10.f, rho);

                // Adhesion map: high pins the film flat; weak sites release
                // compression into sharp wrinkles and local lifts/blisters.
                float adh=noise(x*0.020f+warpOff*0.7f, y*0.020f, seed+9u);
                float release=smooth(0.55f,0.25f,adh);

                float rx= dx*ca+dy*sa;
                float ry=-dx*sa+dy*ca;
                float wx=rx+(n1-0.5f)*24.f;
                float wy=ry+(n2-0.5f)*24.f;
                float nLow=noise(wx*0.012f+warpOff, wy*0.012f, seed);
                float nMid=noise(wx*0.030f+warpOff*0.5f, wy*0.085f, seed+5u);
                float nHi=noise(x*0.09f, y*0.09f, seed+3u);

                float ridge=std::pow(std::max(0.f,1.f-std::abs(2.f*nMid-1.f)),3.f);
                float ridgeB=ridge*(0.35f+0.9f*release)*(1.15f+0.25f*compress);
                float amp=(15.f+24.f*compress)*pulse;

                // Rounded blister lifts where weak adhesion meets compression.
                float blisterField=smooth(0.60f,0.82f,
                    nLow*0.6f+nMid*0.4f+0.28f*(1.f-adh)+0.08f*compress);
                float blisterRim=std::exp(-((blisterField-0.55f)*(blisterField-0.55f))
                                          /(2.f*0.10f*0.10f));
                float blister=26.f*blisterField*release*compress*pulse;

                height[i]=sheet*(3.f+3.f*nHi+5.f*nLow+amp*ridgeB+blister+8.f*blisterRim);
                alpha[i]=std::clamp(sheet*(0.78f+0.15f*ridgeB+0.20f*blisterField),0.f,1.f);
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

                // Cool adhered-film grey with a bright specular curled edge.
                float r=0.045f+0.13f*diff+0.95f*spec+0.20f*fres;
                float g=0.048f+0.13f*diff+0.96f*spec+0.26f*fres;
                float b=0.055f+0.14f*diff+1.00f*spec+0.34f*fres;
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
