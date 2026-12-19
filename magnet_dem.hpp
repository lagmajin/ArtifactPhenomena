#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Video-oriented 2D Discrete Element Model for magnetised grains.
//
// The grid `magnet` effect is a continuous height/pressure field and
// ferro3d is a time-direct visual proxy with no integrated history. This
// companion tracks individual soft magnetic discs with position, velocity,
// radius and an induced moment/phase. An external field biases alignment and
// chain growth, a simplified head-to-tail neighbour attraction suggests
// dipolar chains/clusters, and soft unilateral contacts, walls, damping and
// velocity clamps keep the explicit substepped integration closed. It is a
// distinct Lagrangian history state, not the grid PDE and not the ferro3d
// noise/hexagon presentation.
//
// It is NOT a rigorous dipole tensor / Maxwell / free-surface coupled solve:
// the neighbour force is a normalised visual approximation, there is no
// true magnetic field solve, no 3D volume and no validated chain-formation
// law. Like GranularDEM it is an explicit, heavily damped visual model.
// CPU-only, no GPU parity host. render(frame) rebuilds the seed-determined
// initial state and integrates up to `frame`, so frames are seekable.
struct MagnetDEM {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr float WALL_L = 120.f, WALL_R = 840.f;
    static constexpr float CEIL_Y = 70.f, BASE_FLOOR = 452.f;
    static constexpr float R_G = 11.f;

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

    struct M { float x,y,vx,vy,r,ph,adh,mom; };

    static std::vector<M> initial(unsigned sd){
        std::vector<M> ms;
        const int cols=8, rows=6;
        for(int j=0;j<rows;++j){
            for(int i=0;i<cols;++i){
                float gx=WALL_L+40.f+i*((WALL_R-WALL_L-80.f)/(cols-1));
                float gy=BASE_FLOOR-24.f-j*34.f;
                float jx=(hash(sd+10u+(unsigned)(j*cols+i))-0.5f)*16.f;
                float jy=(hash(sd+40u+(unsigned)(j*cols+i))-0.5f)*12.f;
                float ph=6.2831853f*hash(sd+70u+(unsigned)(j*cols+i));
                float adh=vnoise(i*0.4f+3.f, j*0.4f+8.f, sd+9u);
                ms.push_back({gx+jx,gy+jy,0.f,0.f,R_G*(0.85f+0.3f*hash(sd+90u+(unsigned)(j*cols+i))),
                              ph,adh,0.4f+0.6f*adh});
            }
        }
        return ms;
    }

    static void integrate(std::vector<M>& ms, float dt, float t){
        const float g=520.f, e=0.10f;
        const float omega=6.2831853f*1.1f;
        const float field=0.5f+0.5f*sinf(omega*t); // slow external-field modulation

        for(M& p:ms){
            if(!std::isfinite(p.x)||!std::isfinite(p.vx)||!std::isfinite(p.mom)){
                p.x=480; p.y=360; p.vx=p.vy=0; p.mom=0.5f;
            }
            // gravity + weak field-driven vertical alignment/wander
            p.vy += g*dt;
            float align=.30f*p.mom*(1.f-p.mom) - .05f*field;
            p.vy -= align*260.f*dt;
            p.vx += sinf(omega*t+p.ph)*14.f*field*dt*(0.4f+p.adh);
            p.x+=p.vx*dt; p.y+=p.vy*dt;
        }
        // walls / floor / soft contacts
        for(M& p:ms){
            if(p.x-p.r<WALL_L){ p.x=WALL_L+p.r; if(p.vx<0)p.vx=-p.vx*e; p.vy*=0.98f; p.vx*=0.9f; }
            if(p.x+p.r>WALL_R){ p.x=WALL_R-p.r; if(p.vx>0)p.vx=-p.vx*e; p.vy*=0.98f; p.vx*=0.9f; }
            if(p.y-p.r<CEIL_Y){ p.y=CEIL_Y+p.r; if(p.vy<0)p.vy=-p.vy*e; }
            if(p.y+p.r>BASE_FLOOR){ p.y=BASE_FLOOR-p.r; if(p.vy>0)p.vy=-p.vy*e; p.vx*=0.86f; }
            p.vx*=0.985f; p.vy*=0.985f;
        }
        // neighbour head-to-tail attraction + unilateral soft repulsion
        for(int pass=0;pass<2;++pass){
            for(size_t i=0;i<ms.size();++i){
                for(size_t j=i+1;j<ms.size();++j){
                    M& a=ms[i]; M& b=ms[j];
                    float dx=b.x-a.x, dy=b.y-a.y;
                    float d2=dx*dx+dy*dy;
                    float rr=a.r+b.r;
                    if(d2<=1e-4f || d2>rr*3.2f*rr*3.2f) continue;
                    float d=sqrtf(d2), nx=dx/d, ny=dy/d;
                    float ma=a.r*a.r, mb=b.r*b.r, ima=1.f/ma, imb=1.f/mb, sum=ima+imb;
                    float wa=ima/sum, wb=imb/sum;
                    if(d<rr){
                        float ov=rr-d;
                        a.x-=nx*ov*wa; a.y-=ny*ov*wa;
                        b.x+=nx*ov*wb; b.y+=ny*ov*wb;
                        float rvx=b.vx-a.vx, rvy=b.vy-a.vy, vn=rvx*nx+rvy*ny;
                        if(vn<0.f){
                            float jimp=-(1.f+0.10f)*vn/sum;
                            a.vx-=jimp*nx*ima; a.vy-=jimp*ny*ima;
                            b.vx+=jimp*nx*imb; b.vy+=jimp*ny*imb;
                            float tx=-ny, ty=nx, vt=(b.vx-a.vx)*tx+(b.vy-a.vy)*ty;
                            float jt=-vt*0.12f/sum, jtx=jt*tx, jty=jt*ty;
                            a.vx-=jtx*ima; a.vy-=jty*ima; b.vx+=jtx*imb; b.vy+=jty*imb;
                        }
                    } else {
                        // simplified dipolar chain/cluster attraction, stronger along field (vertical)
                        float along=fabsf(ny);
                        float strength=(0.10f+0.22f*along)*field*(0.5f+0.5f*a.mom*b.mom);
                        float pull=strength*(d-rr);
                        a.vx+=nx*pull*ima*60.f; a.vy+=ny*pull*ima*60.f;
                        b.vx-=nx*pull*imb*60.f; b.vy-=ny*pull*imb*60.f;
                    }
                }
            }
        }
        for(M& p:ms){
            p.vx=std::clamp(p.vx,-320.f,320.f); p.vy=std::clamp(p.vy,-320.f,320.f);
            p.mom=std::clamp(p.mom+0.02f*(field-p.mom)*dt*60.f*0.016f,0.2f,1.2f);
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("magnetdem dimensions");

        std::vector<M> ms=initial(seed);
        const int sub=6;
        const float dt=(1.f/std::max(fps,1.f))/float(sub);
        int steps=frame*sub;
        float t=0.f;
        for(int s=0;s<steps;++s){ integrate(ms,dt,t); t+=dt; }

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f), cover((size_t)GW*GH,0.f), emit((size_t)GW*GH,0.f);
        for(const M& p:ms){
            int x0=std::max(0,(int)(p.x-p.r-4)), x1=std::min(GW-1,(int)(p.x+p.r+4));
            int y0=std::max(0,(int)(p.y-p.r-4)), y1=std::min(GH-1,(int)(p.y+p.r+4));
            for(int y=y0;y<=y1;++y){
                for(int x=x0;x<=x1;++x){
                    float dx=x+0.5f-p.x, dy=y+0.5f-p.y, d=sqrtf(dx*dx+dy*dy);
                    if(d>p.r+3.f) continue;
                    int k=y*GW+x;
                    float body=smth(p.r+2.f,p.r-2.f,d);
                    float rim=expf(-((d-p.r)*(d-p.r))/(2.f*std::max(2.5f,p.r*0.18f)*std::max(2.5f,p.r*0.18f)));
                    cover[k]=std::max(cover[k],body*0.92f);
                    height[k]+=0.30f*body+0.55f*rim;
                    emit[k]=std::max(emit[k], rim*(0.20f+0.55f*p.mom));
                }
            }
        }
        for(size_t k=0;k<(size_t)GW*GH;++k){
            height[k]=std::clamp(height[k],0.f,1.3f);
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
                const float ns=0.9f;
                float nx=-dhdx*ns, ny=-dhdy*ns, nz=1.f;
                float ni=1.f/sqrtf(nx*nx+ny*ny+nz*nz);
                nx*=ni; ny*=ni; nz*=ni;
                float diff=std::max(0.f,nx*lx+ny*ly+nz*lz);
                float ndh=std::max(0.f,nx*hx+ny*hy+nz*hz);
                float spec=powf(ndh,55.f);
                float fres=powf(std::clamp(1.f-nz,0.f,1.f),2.2f);
                float em=emit[k];
                float r=0.06f+0.13f*diff+0.92f*spec+0.24f*fres+0.45f*em;
                float g=0.10f+0.17f*diff+0.96f*spec+0.34f*fres+0.70f*em;
                float b=0.16f+0.26f*diff+1.00f*spec+0.48f*fres+1.10f*em;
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
