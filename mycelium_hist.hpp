#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping nutrient/hypha solver on a small seekable grid, presented
// through the shared oblique 2.5D camera.
//
// The large continuous grid `mycelium` Simulation already diffuses nutrient,
// consumes it under biomass and extends/branches isolated tips from six
// neighbours, and mycelium3d is a time-direct visual proxy with no history.
// This companion is a separate, much smaller CPU-only Lagrangian-history
// slice: independent nutrient/biomass fields rebuilt from the seed and
// re-integrated over fixed substeps with horizontal-fibre-biased diffusion,
// tip focus growth, branching thresholds and consumption. It is a normalised,
// heavily damped video model, NOT a strict nutrient-conservation / hyphal
// mechanics / branching-law solve; there is no true 3D network or FEM and the
// six-neighbour fibre topology is simplified to four neighbours. CPU-only,
// no GPU parity host. render(frame) re-integrates from the seed, so frames
// are seekable like the other time-direct layers.
struct MyceliumHist {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr int NW = 26, NH = 10;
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

    struct V { float gx,gy, nutrient, biomass, adh; };

    static int idx(int i,int j){ return j*NW+i; }

    static std::vector<V> initial(unsigned sd){
        std::vector<V> vs;
        vs.reserve(NW*NH);
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                float gx=CX+(i-(NW-1)*0.5f)*D0;
                float gy=CY+(j-(NH-1)*0.5f)*D0*0.82f;
                float adh=vnoise(i*0.35f+3.f, j*0.35f+7.f, sd+9u);
                int dx=i-NW/2, dy=j-NH/2;
                bool seedNuc=(dx*dx+dy*dy)<=3; // central inoculation disc
                float biomass=seedNuc?0.30f:0.f;
                vs.push_back({gx,gy,1.f,biomass,adh});
            }
        }
        return vs;
    }

    static void step(std::vector<V>& vs, float dt){
        (void)dt; // fixed normalised substeps, like the other seekable solvers
        std::vector<float> oldN(vs.size());
        for(size_t k=0;k<vs.size();++k) oldN[k]=vs[k].nutrient;

        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                int k=idx(i,j);
                V& p=vs[k];
                if(!std::isfinite(p.nutrient)||!std::isfinite(p.biomass)){
                    p.nutrient=1.f; p.biomass=0.f; continue;
                }
                auto at=[&](int ii,int jj)->float{
                    ii=std::clamp(ii,0,NW-1); jj=std::clamp(jj,0,NH-1);
                    return oldN[idx(ii,jj)];
                };
                float l=at(i-1,j), r=at(i+1,j), u=at(i,j-1), d=at(i,j+1);
                float lap=(l+r+u+d)-4.f*p.nutrient;
                float horiz=.4f*((l-p.nutrient)+(r-p.nutrient)); // fibre-biased spread
                float nutrient=std::max(0.f, p.nutrient + (lap+horiz)*.03f);

                int tips=0;
                auto hypha=[&](int ii,int jj){
                    ii=std::clamp(ii,0,NW-1); jj=std::clamp(jj,0,NH-1);
                    if(vs[idx(ii,jj)].biomass>.05f) ++tips;
                };
                hypha(i-1,j); hypha(i+1,j); hypha(i,j-1); hypha(i,j+1);

                float biomass=p.biomass;
                if(biomass>.05f){
                    nutrient-=.09f*std::min(1.f,biomass); // existing network consumes
                } else if(tips>0 && nutrient>.15f){
                    float focus = tips==1 ? 1.f : tips==2 ? .15f : .02f;
                    float grow=.22f*nutrient*focus*(.35f+.65f*p.adh);
                    biomass=std::min(1.f,grow);
                    nutrient-=grow*.5f;
                }
                p.nutrient=std::clamp(nutrient,0.f,1.f);
                p.biomass=std::clamp(biomass,0.f,1.f);
            }
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("myceliumhist dimensions");

        std::vector<V> vs=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/float(SUB);
        int steps=(int)std::lround(frame*SUB);
        for(int s=0;s<steps;++s) step(vs,dt);

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f), cover((size_t)GW*GH,0.f), emit((size_t)GW*GH,0.f);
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
                float nutrient=lerp(&V::nutrient), biomass=lerp(&V::biomass);
                float gx=(1-v)*((1-u)*a.gx+u*b.gx)+v*((1-u)*c.gx+u*d.gx);
                float gy=(1-v)*((1-u)*a.gy+u*b.gy)+v*((1-u)*c.gy+u*d.gy);
                float dx=gx-CX, dy=gy-CY;
                float trace=smth(54.f,40.f,fabsf(dy));
                float endFade=smth(300.f,240.f,fabsf(dx));
                float cov=trace*endFade*smth(biomass+0.05f*nutrient,0.03f,0.20f);
                int k=py*GW+px;
                cover[k]=cov;
                height[k]=trace*endFade*(3.f+26.f*biomass+3.f*nutrient);
                emit[k]=cov*std::clamp(biomass*0.18f,0.f,0.3f);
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
                const float ns=0.9f;
                float nx=-dhdx*ns, ny=-dhdy*ns, nz=1.f;
                float ni=1.f/sqrtf(nx*nx+ny*ny+nz*nz);
                nx*=ni; ny*=ni; nz*=ni;
                float diff=std::max(0.f,nx*lx+ny*ly+nz*lz);
                float ndh=std::max(0.f,nx*hx+ny*hy+nz*hz);
                float spec=powf(ndh,55.f);
                float fres=powf(std::clamp(1.f-nz,0.f,1.f),2.2f);
                float em=emit[k];
                // pale organic blue-white hyphae
                float r=0.03f+0.12f*diff+0.95f*spec+0.26f*fres + 0.30f*em;
                float g=0.06f+0.18f*diff+1.00f*spec+0.38f*fres + 0.20f*em;
                float b=0.10f+0.28f*diff+1.00f*spec+0.50f*fres + 0.15f*em;
                float a=cover[k]*std::clamp(0.08f+0.85f*biomassAt(height,k)+0.10f*0.f,0.f,1.f);
                // alpha uses the sampled biomass via height/cover; keep simple:
                a=cover[k]*std::clamp(0.10f+0.85f*std::min(1.f,height[k]/29.f),0.f,1.f);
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
    // helper removed: alpha derived from height/cover inline
    static float biomassAt(const std::vector<float>&,int){ return 0.f; }
};
}
