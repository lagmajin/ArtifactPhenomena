#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping cavitation bubble solver with liquid inertia, presented
// through the same oblique 2.5D camera as the projection layers. The grid
// `cavitation` effect approximates Rayleigh-Plesset with heavy damping and
// does not integrate liquid inertia, and cavitation3d is a time-direct
// acoustic visual proxy with no radius history. This companion keeps an
// explicit (R, Rdot) state per acoustic antinode and integrates an
// inertia/gas-pressure/acoustic-drive ODE with viscous and surface-tension
// terms, plus a collapse -> rebound pulse, over fixed substeps.
//
// It is a normalised, heavily damped video model, not a strict SI
// Rayleigh-Plesset solve: units are scaled to pixels/video-seconds, the
// violent final collapse is clamped and rebound is imposed, and explicit
// collapse shock waves, nucleation statistics, mass transfer and true 3D
// bubble geometry are omitted. CPU-only, no GPU parity host. There is no
// persistent state: render(frame) rebuilds the seed nuclei and integrates up
// to the requested frame, so frames are seekable like the other solvers.
struct CavitationRP {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr float CX = 480.f, CY = 286.f;
    static constexpr int SUB = 10;
    static constexpr float R0 = 16.f, RMIN = 2.5f, RMAX = R0*3.4f;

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

    struct N { float x,y,R,Rdot,phase,collapse; };

    static std::vector<N> initial(unsigned sd){
        std::vector<N> ns;
        const int count=8;
        for(int k=0;k<count;++k){
            float fx=(k+0.5f)/count;
            float x=120.f+fx*720.f+(hash(sd+10u+(unsigned)k)-0.5f)*46.f;
            float y=CY+(hash(sd+40u+(unsigned)k)-0.5f)*150.f;
            float r=R0*(0.82f+0.36f*hash(sd+70u+(unsigned)k));
            float ph=6.2831853f*hash(sd+90u+(unsigned)k);
            ns.push_back({x,y,r,0.f,ph,0.f});
        }
        return ns;
    }

    static void step(N& n, float dt, float simT){
        if(!std::isfinite(n.R) || !std::isfinite(n.Rdot)){ n.R=R0; n.Rdot=0.f; }
        const float omega=6.2831853f*1.15f;
        float drive=sinf(omega*simT+n.phase);
        float pInf=1.0f+0.95f*drive;                 // normalised ambient/acoustic pressure
        float pg=0.55f*powf(R0/std::max(n.R,RMIN), 3.f*1.35f); // gas restoring pressure
        float pv=0.06f;
        float mu=0.020f*n.Rdot/std::max(n.R,1.5f);    // viscous term (normalised)
        float sig=0.050f/std::max(n.R,1.5f);          // surface-tension term
        float Rddot=2600.f*(pg+pv-pInf-4.f*mu-2.f*sig)
                     /std::max(n.R,1.5f)
                  -1.5f*n.Rdot*n.Rdot/std::max(n.R,1.5f);
        n.Rdot+=Rddot*dt;
        n.Rdot*=0.985f;                               // numerical/acoustic damping
        n.R+=n.Rdot*dt;

        n.collapse*=expf(-dt*6.f);
        if(n.R<RMIN*1.35f && n.Rdot<0.f){
            // Violent end of collapse: clamp, emit a flash/rim pulse and
            // rebound from the compressed gas. Not a resolved shock wave.
            n.R=RMIN*1.35f;
            n.collapse=1.f;
            n.Rdot=std::fabs(n.Rdot)*0.45f+70.f;
        }
        n.R=std::clamp(n.R,RMIN,RMAX);
        n.Rdot=std::clamp(n.Rdot,-RMAX*22.f,RMAX*22.f);
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("cavitationrp dimensions");
        std::vector<N> ns=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/float(SUB);
        int steps=(int)std::lround(frame*SUB);
        float simT=0.f;
        for(int s=0;s<steps;++s){
            for(N& n:ns) step(n,dt,simT);
            simT+=dt;
        }

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f);
        std::vector<float> cover((size_t)GW*GH,0.f);
        std::vector<float> emit((size_t)GW*GH,0.f);

        for(const N& n:ns){
            float rad=n.R;
            int x0=std::max(0,(int)(n.x-rad-4)), x1=std::min(GW-1,(int)(n.x+rad+4));
            int y0=std::max(0,(int)(n.y-rad-4)), y1=std::min(GH-1,(int)(n.y+rad+4));
            float rimW=std::max(2.5f,rad*0.16f);
            for(int y=y0;y<=y1;++y){
                for(int x=x0;x<=x1;++x){
                    float dx=x+0.5f-n.x, dy=y+0.5f-n.y;
                    float d=sqrtf(dx*dx+dy*dy);
                    int k=y*GW+x;
                    float cav=smth(rad+2.f,rad-2.f,d);          // 1 inside cavity
                    float rim=expf(-((d-rad)*(d-rad))/(2.f*rimW*rimW));
                    cover[k]=std::max(cover[k],cav*0.92f);
                    height[k]+=-0.18f*cav + 0.55f*rim;
                    float pulse=rim*(0.25f+0.75f*n.collapse);
                    emit[k]=std::max(emit[k], pulse + n.collapse*expf(-(d*d)/(2.f*rad*rad))*0.8f);
                }
            }
        }
        for(size_t k=0;k<(size_t)GW*GH;++k){
            height[k]=std::clamp(height[k],-0.5f,1.2f);
            cover[k]=std::clamp(cover[k],0.f,1.f);
            emit[k]=std::clamp(emit[k],0.f,1.4f);
        }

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
                float r=0.05f+0.12f*diff+0.90f*spec+0.22f*fres + 0.55f*em;
                float g=0.08f+0.16f*diff+0.95f*spec+0.30f*fres + 0.75f*em;
                float b=0.12f+0.24f*diff+1.00f*spec+0.42f*fres + 1.10f*em;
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
