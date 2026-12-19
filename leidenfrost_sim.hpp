#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping Leidenfrost droplet solver with a vapour cushion,
// presented through the same oblique 2.5D camera as the projection layers.
// The grid `leidenfrost` effect is a continuous film/pressure field and
// leidenfrost3d is a time-direct visual proxy with no integrated history;
// this companion tracks discrete droplets as Lagrangian state (in-plane
// drift, substrate gap / vapour-film thickness, flattening and surface
// tension recovery) and integrates a damped non-contact cushion model,
// so the hover, vapour rim and deformation come from time stepping.
//
// It is a normalised video model, not a rigorous buoyancy / vapour-flow /
// free-surface 3D coupled solve: the cushion is a spring-damper gap force,
// drift is prescribed convection and droplets are soft discs. True
// evaporation rate, Navier-Stokes vapour flow, coalescence and 3D geometry
// are omitted. CPU-only, no GPU parity host. render(frame) rebuilds the
// seed droplets and re-integrates, so frames are seekable.
struct LeidenfrostSim {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr float CX = 480.f, CY = 300.f;
    static constexpr int SUB = 8;
    static constexpr float PLATE_L = 130.f, PLATE_R = 830.f;
    static constexpr float PLATE_T = 330.f, PLATE_B = 452.f;
    static constexpr float GAP0 = 15.f;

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

    struct D {
        float x,y,vx,vy;       // in-plane plate motion
        float lift, lv;        // substrate gap (vapour film) and its velocity
        float r;               // base radius
        float sq, sqv;         // flattening and recovery velocity
        float vapor;           // vapour amount / rim strength
        float ph;
    };

    static std::vector<D> initial(unsigned sd){
        std::vector<D> ds;
        const int count=5;
        for(int k=0;k<count;++k){
            float fx=(k+0.5f)/count;
            float x=PLATE_L+fx*(PLATE_R-PLATE_L)+(hash(sd+10u+(unsigned)k)-0.5f)*70.f;
            float y=PLATE_T+0.35f*(PLATE_B-PLATE_T)+(hash(sd+40u+(unsigned)k)-0.5f)*90.f;
            float r=27.f+13.f*hash(sd+70u+(unsigned)k);
            float ph=6.2831853f*hash(sd+90u+(unsigned)k);
            float lift=GAP0*(0.8f+0.4f*hash(sd+120u+(unsigned)k));
            ds.push_back({x,y,0.f,0.f,lift,0.f,r,0.f,0.f,0.7f,ph});
        }
        return ds;
    }

    static void step(std::vector<D>& ds, float dt, float simT){
        const float grav=300.f, kCush=520.f, dCush=46.f, kSq=120.f, dSq=14.f;
        for(D& p:ds){
            if(!std::isfinite(p.x)||!std::isfinite(p.lift)){ p.x=CX; p.y=CY; p.vx=p.vy=p.lv=p.sqv=0.f; p.lift=GAP0; }
            // Gravity closes the gap; the vapour cushion is a spring-damper
            // pushing back toward the equilibrium film thickness (no contact).
            p.lv += -grav*dt;
            float comp=GAP0-p.lift;                 // >0 when film is thin
            float fup=kCush*comp - dCush*p.lv;
            p.lv += fup*dt;
            p.lift += p.lv*dt;
            if(p.lift<2.f){ p.lift=2.f; if(p.lv<0.f) p.lv*=-0.1f; }
            p.lift=std::clamp(p.lift,2.f,95.f);
            p.lv=std::clamp(p.lv,-500.f,500.f);

            // Hot plate feeds vapour; leakage/drift slowly drains it.
            float gen=std::clamp((GAP0+6.f-p.lift)/GAP0,0.f,1.f);
            p.vapor=std::clamp(p.vapor + (0.9f*gen - 0.22f*p.vapor)*dt,0.15f,1.4f);

            // Slow in-plane convection / vapour-flow drift.
            float dx=sinf(simT*0.7f+p.ph)*14.f + sinf(simT*0.31f+p.ph*1.7f)*7.f;
            float dy=cosf(simT*0.55f+p.ph*1.3f)*10.f;
            p.vx += (dx-p.vx)*0.6f*dt;
            p.vy += (dy-p.vy)*0.6f*dt;
            p.x += p.vx*dt; p.y += p.vy*dt;

            // Soft disc-disc repulsion so droplets do not overlap.
            for(D& q:ds){
                if(&q==&p) continue;
                float ddx=p.x-q.x, ddy=p.y-q.y, rr=p.r+q.r*0.85f;
                float d2=ddx*ddx+ddy*ddy;
                if(d2>1e-4f && d2<rr*rr){
                    float d=sqrtf(d2), nx=ddx/d, ny=ddy/d, ov=(rr-d)*0.5f;
                    p.x+=nx*ov; p.y+=ny*ov; q.x-=nx*ov; q.y-=ny*ov;
                    float rvx=p.vx-q.vx, rvy=p.vy-q.vy, vn=rvx*nx+rvy*ny;
                    if(vn<0.f){ float j=-0.25f*vn; p.vx+=j*nx; p.vy+=j*ny; q.vx-=j*nx; q.vy-=j*ny; }
                }
            }
            // Plate bounds with soft reflection/friction.
            if(p.x<p.r+PLATE_L){ p.x=p.r+PLATE_L; p.vx=std::fabs(p.vx)*0.3f; p.vy*=0.9f; }
            if(p.x>PLATE_R-p.r){ p.x=PLATE_R-p.r; p.vx=-std::fabs(p.vx)*0.3f; p.vy*=0.9f; }
            if(p.y<PLATE_T+p.r*0.6f){ p.y=PLATE_T+p.r*0.6f; p.vy=std::fabs(p.vy)*0.3f; p.vx*=0.9f; }
            if(p.y>PLATE_B-p.r*0.5f){ p.y=PLATE_B-p.r*0.5f; p.vy=-std::fabs(p.vy)*0.3f; p.vx*=0.9f; }
            p.vx*=0.985f; p.vy*=0.985f;
            p.vx=std::clamp(p.vx,-260.f,260.f); p.vy=std::clamp(p.vy,-260.f,260.f);

            // Flattening under cushion pressure, surface-tension recovery.
            float targetSq=std::clamp(0.55f*std::max(0.f,comp)/GAP0 + 0.18f*p.vapor,0.f,0.6f);
            p.sqv += (targetSq-p.sq)*kSq*dt - dSq*p.sqv*dt;
            p.sq += p.sqv*dt;
            p.sq=std::clamp(p.sq,0.f,0.62f);
            p.sqv=std::clamp(p.sqv,-200.f,200.f);
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("leidenfrostsim dimensions");

        std::vector<D> ds=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/float(SUB);
        int steps=(int)std::lround(frame*SUB);
        float simT=0.f;
        for(int s=0;s<steps;++s){ step(ds,dt,simT); simT+=dt; }

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f);
        std::vector<float> cover((size_t)GW*GH,0.f);
        std::vector<float> emit((size_t)GW*GH,0.f);

        for(const D& p:ds){
            float rx=p.r*(1.f+0.55f*p.sq);
            float ry=p.r*(1.f-0.32f*p.sq);
            // shadow offset grows with hover height (non-contact)
            float shx=p.x+p.lift*0.18f, shy=p.y+p.lift*0.42f;
            int x0=std::max(0,(int)(std::min({p.x,shx,shx-rx,p.x-rx})-6));
            int x1=std::min(GW-1,(int)(std::max({p.x,shx,shx+rx,p.x+rx})+6));
            int y0=std::max(0,(int)(std::min({p.y,shy,shy-ry,p.y-ry})-6));
            int y1=std::min(GH-1,(int)(std::max({p.y,shy,shy+ry,p.y+ry})+6));
            for(int y=y0;y<=y1;++y){
                for(int x=x0;x<=x1;++x){
                    int k=y*GW+x;
                    // soft plate shadow, fainter and more separated when hovering
                    float sdx=(x+0.5f-shx)/rx, sdy=(y+0.5f-shy)/(ry*0.7f);
                    float sd2=sdx*sdx+sdy*sdy;
                    if(sd2<1.f){
                        float sh=smth(1.f,0.2f,sd2)*(0.34f-0.16f*std::clamp(p.lift/90.f,0.f,1.f));
                        cover[k]=std::max(cover[k],sh);
                        height[k]+=-0.10f*sh;
                    }
                    // vapour film rim between droplet and plate
                    float dx=x+0.5f-p.x, dy=y+0.5f-p.y;
                    float ex=dx/rx, ey=dy/ry, e2=ex*ex+ey*ey;
                    float rimW=0.16f+0.05f*p.vapor;
                    float ring=expf(-((sqrtf(e2)-0.92f)*(sqrtf(e2)-0.92f))/(2.f*rimW*rimW));
                    emit[k]=std::max(emit[k], ring*(0.30f+0.55f*p.vapor)*(0.5f+0.5f*std::clamp((GAP0+8-p.lift)/GAP0,0.f,1.f)));
                    // droplet body: flattened dome with surface-tension rim
                    if(e2<1.05f){
                        float body=smth(1.05f,0.82f,e2);
                        float dome=sqrtf(std::max(0.f,1.f-e2))*(1.f-0.35f*p.sq);
                        float rim=expf(-((sqrtf(e2)-0.9f)*(sqrtf(e2)-0.9f))/(2.f*0.05f*0.05f));
                        cover[k]=std::max(cover[k],body*0.95f);
                        height[k]+=0.30f*dome+0.5f*rim;
                    }
                }
            }
        }
        for(size_t k=0;k<(size_t)GW*GH;++k){
            height[k]=std::clamp(height[k],-0.4f,1.2f);
            cover[k]=std::clamp(cover[k],0.f,1.f);
            emit[k]=std::clamp(emit[k],0.f,1.3f);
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
                // cool liquid body, pale vapour-blue rim
                float r=0.07f+0.13f*diff+0.92f*spec+0.24f*fres + 0.45f*em;
                float g=0.11f+0.18f*diff+0.96f*spec+0.34f*fres + 0.70f*em;
                float b=0.15f+0.24f*diff+1.00f*spec+0.46f*fres + 1.05f*em;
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
