#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping electromigration damage solver on an oblique conductor
// trace, presented through the same oblique 2.5D camera as the projection
// layers. The grid `electromigration` effect relaxes a continuous potential
// and advects density/flux, and electromigration3d is a time-direct visual
// proxy with no integrated history. This companion keeps per-vertex material
// density, upstream void-like depletion, downstream hillock accumulation and
// stress concentration as explicit state, advects material with an electron
// wind and accumulates damage over fixed substeps; render(frame) rebuilds the
// seed state and re-integrates, so frames are seekable.
//
// It is a normalised video model, not a coupled electric-field / vacancy-flux
// conservation / stress-tensor / thermal / grain-boundary solve: the wind is
// a prescribed upwind drift, adhesion/material noise modulates accumulation,
// and stress is a scalar front/flux feedback used for shading and growth.
// True 3D conductor geometry is omitted. CPU-only, no GPU parity host.
struct ElectromigrationSim {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr int NW = 24, NH = 10;
    static constexpr float D0 = 34.f;
    static constexpr float CX = 480.f, CY = 286.f;
    static constexpr int SUB = 8;

    static float hash(uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return (x>>8)/16777216.f;
    }
    static float vnoise(float x,float y,uint32_t s){
        int i=(int)std::floor(x), j=(int)std::floor(y);
        float u=x-i, v=y-j;
        u=u*u*(3-2*u); v=v*v*(3-2*v);
        auto h=[&](uint32_t k){ return hash(k); };
        uint32_t k=s+(uint32_t)i+4099u*(uint32_t)j;
        return (1-v)*((1-u)*h(k)+u*h(k+1))+
               v*((1-u)*h(k+4099u)+u*h(k+4100u));
    }
    static float smth(float e0,float e1,float x){
        float t=std::clamp((x-e0)/(e1-e0),0.f,1.f);
        return t*t*(3-2*t);
    }

    struct V { float gx,gy, mat,voidd,hill,stress,adh; };

    static int idx(int i,int j){ return j*NW+i; }

    static std::vector<V> initial(unsigned sd){
        std::vector<V> vs;
        vs.reserve(NW*NH);
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                float gx=CX+(i-(NW-1)*0.5f)*D0;
                float gy=CY+(j-(NH-1)*0.5f)*D0*0.82f;
                float adh=vnoise(i*0.35f+11.f, j*0.35f+7.f, sd+9u);
                float mat=0.80f+0.20f*adh;
                vs.push_back({gx,gy,mat,0.f,0.f,0.f,adh});
            }
        }
        return vs;
    }

    static void step(std::vector<V>& vs, float dt, float simT, unsigned sd){
        const float warp=hash(sd+303u)*40.f;
        const float flow=simT*26.f;
        const float kAdv=2.4f, kGrow=1.7f, kStress=2.0f;
        const float cfl=std::min(0.25f, kAdv*dt);
        std::vector<float> oldMat(vs.size());
        for(size_t k=0;k<vs.size();++k) oldMat[k]=vs[k].mat;

        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                int k=idx(i,j);
                V& p=vs[k];
                if(!std::isfinite(p.mat)||!std::isfinite(p.voidd)||!std::isfinite(p.hill)){
                    p.mat=0.85f; p.voidd=p.hill=p.stress=0.f; continue;
                }
                // electron-wind +x upwind advection of material density
                if(i>0){
                    float left=oldMat[idx(i-1,j)];
                    p.mat=std::clamp(p.mat + cfl*(left-p.mat),0.f,1.f);
                }
                float dx=p.gx-CX;
                float adv=vnoise(p.gx*0.020f-flow*0.02f+warp, p.gy*0.060f, sd+3u);
                float jN=vnoise(p.gx*0.015f+warp*0.5f, p.gy*0.015f, sd+5u);
                float jC=smth(0.55f,0.80f,jN);
                float voidN=vnoise(p.gx*0.012f+warp, p.gy*0.030f, sd+9u);
                float hillN=vnoise(p.gx*0.012f+warp+50.f, p.gy*0.030f+20.f, sd+11u);
                float up=smth(30.f,-70.f,dx);
                float down=smth(-30.f,70.f,dx);
                float mature=std::clamp(0.35f+0.06f*simT,0.f,1.f);
                float mod=std::clamp(1.10f-0.5f*p.adh,0.35f,1.15f);

                float tV=smth(0.60f,0.80f, voidN+0.18f*jC)*up*mature*mod;
                float tH=smth(0.60f,0.82f, hillN+0.10f*jC)*down*mature*mod;
                p.voidd=std::clamp(p.voidd + kGrow*std::max(0.f,tV)*dt*(1.f-p.voidd),0.f,1.f);
                p.hill =std::clamp(p.hill  + kGrow*std::max(0.f,tH)*dt*(1.f-p.hill),0.f,1.f);

                float rim=std::min(1.f,p.voidd+p.hill);
                float tS=std::clamp(0.35f+0.7f*adv*jC+1.1f*rim,0.f,1.5f);
                p.stress=std::clamp(p.stress+(tS-p.stress)*kStress*dt,0.f,1.5f);
            }
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("electromigrationsim dimensions");
        const float seconds=frame/std::max(fps,1.f);

        std::vector<V> vs=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/float(SUB);
        int steps=(int)std::lround(frame*SUB);
        float simT=0.f;
        for(int s=0;s<steps;++s){ step(vs,dt,simT,seed); simT+=dt; }

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f);
        std::vector<float> cover((size_t)GW*GH,0.f);
        std::vector<float> emit((size_t)GW*GH,0.f);
        const float warp=hash(seed+303u)*40.f;
        const float flow=seconds*26.f;

        auto vAt=[&](int i,int j)->const V& { return vs[idx(std::clamp(i,0,NW-1),std::clamp(j,0,NH-1))]; };
        tbb::parallel_for(0,GH,[&](int py){
            for(int px=0;px<GW;++px){
                float fi=(px-CX)/D0 + (NW-1)*0.5f;
                float fj=(py-CY)/(D0*0.82f) + (NH-1)*0.5f;
                if(fi<0.f||fj<0.f||fi>NW-1||fj>NH-1) continue;
                int i=(int)fi, j=(int)fj; float u=fi-i, v=fj-j;
                const V& a=vAt(i,j); const V& b=vAt(i+1,j);
                const V& c=vAt(i,j+1); const V& d=vAt(i+1,j+1);
                auto lerp=[&](float V::*m){
                    return (1-v)*((1-u)*(a.*m)+u*(b.*m))+v*((1-u)*(c.*m)+u*(d.*m));
                };
                float voidd=lerp(&V::voidd), hill=lerp(&V::hill), stress=lerp(&V::stress);
                float gx=(1-v)*((1-u)*a.gx+u*b.gx)+v*((1-u)*c.gx+u*d.gx);
                float gy=(1-v)*((1-u)*a.gy+u*b.gy)+v*((1-u)*c.gy+u*d.gy);
                float dx=gx-CX, dy=gy-CY;
                float adv=vnoise(gx*0.020f-flow*0.02f+warp, gy*0.060f, seed+3u);
                float trace=smth(54.f,40.f,fabsf(dy));
                float endFade=smth(300.f,240.f,fabsf(dx));
                float cov=trace*endFade;
                int k=py*GW+px;
                cover[k]=cov;
                height[k]=cov*(8.f+5.f*adv+30.f*hill-16.f*voidd);
                emit[k]=cov*std::clamp(stress*0.30f,0.f,0.5f);
            }
        });

        float lx=-0.45f, ly=-0.55f, lz=0.70f;
        float li=1.f/sqrtf(lx*lx+ly*ly+lz*lz);
        lx*=li; ly*=li; lz*=li;
        float hx=lx, hy=ly, hz=lz+1.f;
        float hi=1.f/sqrtf(hx*hx+hy*hy+hz*hz);
        hx*=hi; hy*=hi; hz*=hi;

        std::vector<RGBA> inner((size_t)GW*GH);
        tbb::parallel_for(0,GH,[&](int y){
            int yu=std::max(0,y-1), yd=std::min(GH-1,y+1);
            for(int x=0;x<GW;++x){
                int k=y*GW+x;
                int xl=std::max(0,x-1), xr=std::min(GW-1,x+1);
                float dhdx=(height[y*GW+xr]-height[y*GW+xl])*0.5f;
                float dhdy=(height[yd*GW+x]-height[yu*GW+x])*0.5f;
                const float ns2=0.9f;
                float nx=-dhdx*ns2, ny=-dhdy*ns2, nz=1.f;
                float ni=1.f/sqrtf(nx*nx+ny*ny+nz*nz);
                nx*=ni; ny*=ni; nz*=ni;
                float diff=std::max(0.f,nx*lx+ny*ly+nz*lz);
                float ndh=std::max(0.f,nx*hx+ny*hy+nz*hz);
                float spec=powf(ndh,55.f);
                float fres=powf(std::clamp(1.f-nz,0.f,1.f),2.2f);
                float em=emit[k];
                float r=0.10f+0.16f*diff+0.95f*spec+0.30f*fres + 0.50f*em;
                float g=0.055f+0.10f*diff+0.88f*spec+0.22f*fres + 0.30f*em;
                float b=0.030f+0.06f*diff+0.78f*spec+0.16f*fres + 0.20f*em;
                float a=cover[k]*std::clamp(0.82f+0.10f*std::min(1.f,height[k]*0.02f)+0.15f*std::min(1.f,height[k]*0.02f),0.35f,1.f);
                r=std::clamp(r,0.f,1.f); g=std::clamp(g,0.f,1.f); b=std::clamp(b,0.f,1.f);
                inner[k]={r*a,g*a,b*a,a};
            }
        });

        std::vector<RGBA> out((size_t)w*h);
        auto mix=[](const RGBA& A,const RGBA& B,float u){
            return RGBA{A.r+(B.r-A.r)*u,A.g+(B.g-A.g)*u,A.b+(B.b-A.b)*u,A.a+(B.a-A.a)*u};
        };
        tbb::parallel_for(0,h,[&](int py){
            float horizon=h*0.16f;
            float q=(py+0.5f-horizon)/(h-horizon);
            if(q<=0.f){ for(int px=0;px<w;++px) out[(size_t)py*w+px]=RGBA{}; return; }
            q=std::clamp(q,0.f,1.f);
            float yv=powf(q,1.7f), iyf=yv*(GH-1);
            float sx=0.30f+0.70f*powf(q,0.8f), fog=0.72f+0.28f*q;
            int iv=(int)iyf, id=std::min(GH-1,iv+1); float vv=iyf-iv;
            for(int px=0;px<w;++px){
                float ixf=GW*0.5f+((px+0.5f)/w-0.5f)*GW/sx;
                if(ixf<0.f||ixf>GW-1){ out[(size_t)py*w+px]=RGBA{}; continue; }
                int il=(int)ixf, ir=std::min(GW-1,il+1); float u=ixf-il;
                RGBA top=mix(inner[iv*GW+il],inner[iv*GW+ir],u);
                RGBA bot=mix(inner[id*GW+il],inner[id*GW+ir],u);
                RGBA p=mix(top,bot,vv);
                out[(size_t)py*w+px]={p.r*fog,p.g*fog,p.b*fog,p.a*fog};
            }
        });
        return out;
    }
};
}
