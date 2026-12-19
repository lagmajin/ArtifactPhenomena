#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Discrete mass-sheet / position-based structural solver for compressed
// paper and thin-film buckling, presented through the same oblique 2.5D
// camera as the projection layers. This is a genuine history-stepping
// structural model with mesh vertices, stretch/bending distance constraints,
// in-plane end compression and unilateral substrate/adhesion contacts -- a
// different state system from the continuous height/velocity PDE of the grid
// `paper`/`buckling` effects and from the time-direct visual proxies
// paper3d/buckling3d.
//
// It is NOT a continuum FEM: there is no assembled stiffness matrix, stress
// tensor, plastic yield or true shell element; bending is a simple
// second-neighbour distance constraint and contacts are positional
// projections, all heavily damped and run with fixed substeps. Rigorous
// FEM/FEM-shell accuracy, stress recalculation, plasticity, debonding
// mechanics and true 3D geometry remain out of scope. There is no persistent
// state: render(frame) rebuilds the seed-determined sheet and integrates up
// to the requested frame, so every frame is seekable like GranularDEM.
struct BucklingMesh {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr int NW = 18, NH = 11;
    static constexpr float D0 = 34.f;
    static constexpr float CX = 480.f, CY = 286.f;
    static constexpr float SUB = 8.f;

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

    struct V { float x,y,z, vx,vy,vz, w, adh; };

    static std::vector<V> initial(unsigned sd){
        std::vector<V> vs;
        vs.reserve(NW*NH);
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                float gx=CX+(i-(NW-1)*0.5f)*D0;
                float gy=CY+(j-(NH-1)*0.5f)*D0*0.82f;
                float nz=(hash(sd+50u+(unsigned)(j*NW+i))-0.5f)*2.2f;
                float adh=vnoise(i*0.35f+11.f, j*0.35f+7.f, sd+9u);
                vs.push_back({gx,gy,nz, 0,0,0, 1.f, adh});
            }
        }
        return vs;
    }

    static int idx(int i,int j){ return j*NW+i; }

    // One position-based dynamics substep. t is the simulated seconds; the
    // end compression shortens stretch rest lengths, which loads the sheet
    // in-plane; bending constraints resist out-of-plane fold, so the surplus
    // length buckles into wrinkles/blisters. Weak adhesion pins strong sites.
    static void step(std::vector<V>& vs, float dt, float t){
        float compress=std::clamp(0.06f+0.045f*t,0.f,0.40f);
        float cr=1.f-0.55f*compress;          // stretch rest shortening
        float damp=0.985f, zdamp=0.94f;

        for(V& p:vs){
            p.vx*=damp; p.vy*=damp; p.vz*=zdamp;
            // mild out-of-plane settling toward the substrate, no strong g
            p.vz-=60.f*dt;
            p.x+=p.vx*dt; p.y+=p.vy*dt; p.z+=p.vz*dt;
        }

        auto project=[&](int a,int b,float rest,float stiff){
            V& A=vs[a]; V& B=vs[b];
            float dx=B.x-A.x, dy=B.y-A.y, dz=B.z-A.z;
            float l=sqrtf(dx*dx+dy*dy+dz*dz);
            if(l<1e-5f) return;
            float diff=(l-rest)/l;
            float wa=A.w/(A.w+B.w), wb=B.w/(A.w+B.w);
            float k=stiff;
            A.x+=dx*diff*wa*k; A.y+=dy*diff*wa*k; A.z+=dz*diff*wa*k;
            B.x-=dx*diff*wb*k; B.y-=dy*diff*wb*k; B.z-=dz*diff*wb*k;
        };

        const int ITER=4;
        for(int it=0;it<ITER;++it){
            // structural stretch: horizontal and vertical neighbours
            for(int j=0;j<NH;++j){
                for(int i=0;i<NW;++i){
                    int a=idx(i,j);
                    if(i+1<NW) project(a, idx(i+1,j), D0*cr, 1.0f);
                    if(j+1<NH) project(a, idx(i,j+1), D0*0.82f*cr, 1.0f);
                    // bending: second neighbours keep their full rest, so an
                    // out-of-plane fold shortens them and is pushed back.
                    if(i+2<NW) project(a, idx(i+2,j), 2.f*D0*cr, 0.30f);
                    if(j+2<NH) project(a, idx(i,j+2), 2.f*D0*0.82f*cr, 0.30f);
                }
            }
            // unilateral substrate + weak adhesion pinning
            for(V& p:vs){
                if(p.z<0.f){ p.z=0.f; if(p.vz<0.f) p.vz*=-0.05f; }
                float pin=std::clamp((p.adh-0.55f)/0.30f,0.f,1.f)*0.10f;
                if(pin>0.f) p.z+=(0.f-p.z)*pin;
            }
        }

        // Light in-plane and contact damping after the positional solve.
        for(V& p:vs){
            p.vx*=0.90f; p.vy*=0.90f;
            if(p.z<=0.01f) p.vz*=0.80f;
            p.vz=std::clamp(p.vz,-900.f,900.f);
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("bucklingmesh dimensions");
        const float seconds=frame/std::max(fps,1.f);

        std::vector<V> vs=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/SUB;
        int steps=(int)std::lround(frame*SUB);
        float t=0.f;
        for(int s=0;s<steps;++s){ step(vs,dt,t); t+=dt; }

        // Build a dense height/coverage field by bilinear sampling the
        // compressed logical sheet grid of solved vertex heights.
        const int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f), cover((size_t)GW*GH,0.f);
        float compress=std::clamp(0.06f+0.045f*seconds,0.f,0.40f);
        float sxg=D0*(1.f-0.55f*compress), syg=D0*0.82f*(1.f-0.55f*compress);
        auto vAt=[&](int i,int j)->const V& { return vs[idx(std::clamp(i,0,NW-1),std::clamp(j,0,NH-1))]; };
        tbb::parallel_for(0,GH,[&](int py){
            for(int px=0;px<GW;++px){
                float fi=(px-CX)/sxg + (NW-1)*0.5f;
                float fj=(py-CY)/syg + (NH-1)*0.5f;
                if(fi<0.f||fj<0.f||fi>NW-1||fj>NH-1) continue;
                int i=(int)fi, j=(int)fj; float u=fi-i, v=fj-j;
                const V& a=vAt(i,j); const V& b=vAt(i+1,j);
                const V& c=vAt(i,j+1); const V& d=vAt(i+1,j+1);
                float z=(1-v)*((1-u)*a.z+u*b.z)+v*((1-u)*c.z+u*d.z);
                float cov=std::min({1.f, fi, (NW-1)-fi, fj, (NH-1)-fj});
                cov=std::clamp(cov*1.4f,0.f,1.f);
                int k=py*GW+px;
                height[k]=z; cover[k]=cov;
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
                float r=0.05f+0.13f*diff+0.95f*spec+0.22f*fres;
                float g=0.052f+0.13f*diff+0.96f*spec+0.28f*fres;
                float b=0.06f+0.14f*diff+1.00f*spec+0.36f*fres;
                float a=std::clamp(cover[k]*(0.80f+0.10f*std::min(1.f,height[k]*0.05f)),0.f,1.f);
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
