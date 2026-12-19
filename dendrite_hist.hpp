#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping coupled temperature/solid-fraction dendrite solver on a
// small seekable grid, presented through the shared oblique 2.5D camera.
//
// The large continuous grid `dendrite` Simulation (and its GPU parity host)
// already integrates temperature diffusion, a Gibbs-Thomson-like interface
// equilibrium, four-fold anisotropy and latent heat on the full state grid.
// This companion is a separate, much smaller CPU-only Lagrangian-history
// slice: an independent phi/T field pair rebuilt from the seed and
// re-integrated up to the requested frame, with no contact with the grid
// core or the gpu-parity numerical reference. It keeps the same qualitative
// ingredients (smooth heterogeneity, interface normal/anisotropy, clamped
// equilibrium growth, latent heat feedback) but is a normalised, heavily
// damped video model. It is NOT a strict Allen-Cahn/Gibbs-Thomson solver,
// does not resolve grain boundaries, full heat conservation, nucleation
// statistics or a 3D volume; those remain on the deepening roadmap.
struct DendriteHist {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr int NW = 48, NH = 27;
    static constexpr float D0 = 20.f;
    static constexpr float CX = 480.f, CY = 286.f;
    static constexpr int SUB = 6;
    static constexpr float TM = 0.50f, HALF = 0.05f, LATENT = 0.50f, AMBIENT = 0.30f;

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

    struct V { float gx,gy,T,phi,grain; };

    static int idx(int i,int j){ return j*NW+i; }

    static std::vector<V> initial(unsigned sd){
        std::vector<V> vs;
        vs.reserve(NW*NH);
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                float gx=CX+(i-(NW-1)*0.5f)*D0;
                float gy=CY+(j-(NH-1)*0.5f)*D0*0.82f;
                float grain=vnoise(i*0.22f+3.f, j*0.22f+8.f, sd+9u);
                int dx=i-NW/2, dy=j-NH/2;
                bool seedNuc=(dx*dx+dy*dy)<=4; // radius ~2 cells, like grid dendrite
                float a=seedNuc?1.f:0.f;
                float T=std::clamp(0.30f-0.09f*a+(grain-0.5f)*0.05f,0.f,1.f);
                float phi=1.f-a; // solid fraction: 1 in liquid, 0 at the solid seed
                vs.push_back({gx,gy,T,phi,grain});
            }
        }
        return vs;
    }

    static float lapT(const std::vector<V>& vs,int i,int j){
        auto at=[&](int ii,int jj)->float{
            ii=std::clamp(ii,0,NW-1); jj=std::clamp(jj,0,NH-1);
            return vs[idx(ii,jj)].T;
        };
        float c=vs[idx(i,j)].T;
        return at(i-1,j)+at(i+1,j)+at(i,j-1)+at(i,j+1)-4.f*c;
    }

    static void step(std::vector<V>& vs, float dt){
        std::vector<float> lap(vs.size());
        for(size_t k=0;k<vs.size();++k){
            int i=(int)k%NW, j=(int)k/NW;
            lap[k]=lapT(vs,i,j);
        }
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                int k=idx(i,j);
                V& p=vs[k];
                if(!std::isfinite(p.T)||!std::isfinite(p.phi)){ p.T=AMBIENT; p.phi=1.f; continue; }
                // temperature diffusion + slow equilibration toward ambient
                p.T += 0.12f*lap[k]*(0.7f+0.6f*p.grain);
                p.T += 0.015f*(AMBIENT-p.T);

                float phi=p.phi;
                int solid=0; float nx=0.f, ny=0.f;
                auto inspect=[&](int ii,int jj,float dx,float dy){
                    ii=std::clamp(ii,0,NW-1); jj=std::clamp(jj,0,NH-1);
                    if(vs[idx(ii,jj)].phi<0.5f){ ++solid; nx+=dx; ny+=dy; }
                };
                inspect(i-1,j,-1,0); inspect(i+1,j,1,0);
                inspect(i,j-1,0,-1); inspect(i,j+1,0,1);

                bool interface=(phi>1e-4f && phi<0.9999f) || (solid>0 && solid<4);
                if(interface){
                    float aniso=solid? 1.f+0.55f*cosf(4.f*atan2f(ny,nx)) : 1.f;
                    float tip=std::clamp((2.f-solid)/2.f,-0.5f,1.f);
                    float eq = p.T<=TM-HALF?0.f : p.T>=TM+HALF?1.f :
                               (p.T-(TM-HALF))/(2.f*HALF);
                    float rate=0.05f*aniso*(0.55f+0.9f*tip)*(0.6f+0.8f*p.grain)*(1.f+0.5f*phi);
                    float d=std::clamp(eq-phi,-rate,rate);
                    phi+=d;
                    p.T-=LATENT*d; // latent heat release at the front
                }
                p.phi=std::clamp(phi,0.f,1.f);
                p.T=std::clamp(p.T,0.f,1.f);
            }
        }
        (void)dt; // fixed normalised substeps, like the other seekable solvers
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("dendritehist dimensions");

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
                float phi=lerp(&V::phi), T=lerp(&V::T);
                float gx=(1-v)*((1-u)*a.gx+u*b.gx)+v*((1-u)*c.gx+u*d.gx);
                float gy=(1-v)*((1-u)*a.gy+u*b.gy)+v*((1-u)*c.gy+u*d.gy);
                float solid=1.f-phi; // 1 at the grown dendrite
                float cov=smth(0.02f,0.16f,solid);
                float dx=gx-CX, dy=gy-CY;
                float rad=sqrtf(dx*dx+dy*dy);
                float rim=expf(-((rad-30.f)*(rad-30.f))/(2.f*18.f*18.f))*0.0f; // no global disc rim
                (void)rim;
                int k=py*GW+px;
                cover[k]=cov;
                height[k]=cov*(26.f*solid + 6.f*T);
                // latent warmth glow concentrated where solid is growing and warm
                emit[k]=cov*std::clamp((0.45f-T)*1.4f,0.f,0.5f)*solid;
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
                // cold ice-blue dendrite with a faint latent-heat glow at the front
                float r=0.05f+0.13f*diff+0.95f*spec+0.24f*fres + 0.55f*em;
                float g=0.10f+0.18f*diff+1.00f*spec+0.36f*fres + 0.45f*em;
                float b=0.18f+0.28f*diff+1.00f*spec+0.50f*fres + 0.30f*em;
                float a=cover[k];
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
