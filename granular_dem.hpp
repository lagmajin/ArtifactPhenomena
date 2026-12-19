#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// Video-oriented 2D Discrete Element Method for granular segregation.
// Unlike the continuous-field `granular` effect (and the granular3d visual
// proxy), every small and large grain is an individual disc with position,
// velocity and radius. The solver integrates gravity, particle-particle and
// particle-wall unilateral contacts with weak restitution and tangential
// friction, plus a vertically oscillating floor that injects energy and opens
// voids; inverse-mass weighting lets the larger, heavier grains respond less
// to each impulse, the basic setting for Brazil-nut-style rise under shaking.
//
// This is an explicit, heavily damped visual model, not a validated DEM/FEM
// research solver: contact iterations and substeps are fixed and small, the
// normal/tangential laws are simplified, long-time stability and a rigorous
// Brazil-nut law are not guaranteed, and there is no 3D volume or mesh. There
// is no persistent simulation state: render(frame) rebuilds the seed-determined
// initial packing and integrates up to `frame`, so any frame is seekable and
// the instance is a pure function of time like the other time-direct layers.
struct GranularDEM {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr float WALL_L = 70.f, WALL_R = 890.f;
    static constexpr float CEIL_Y = 26.f, BASE_FLOOR = 500.f;
    static constexpr float R_SMALL = 7.f, R_BIG = 13.f;

    static float hash(uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return (x>>8)/16777216.f;
    }

    struct P { float x,y,vx,vy,r; bool big; };

    static std::vector<P> initial(unsigned sd){
        struct B { float x,y; };
        std::vector<B> bigs;
        const int nb=6;
        for(int k=0;k<nb;++k){
            float bx=150.f+k*132.f+(hash(sd+100u+(unsigned)k)-0.5f)*30.f;
            float by=BASE_FLOOR-R_BIG;
            bigs.push_back({bx,by});
        }
        std::vector<P> ps;
        const float dx=17.f, dy=15.f;
        int row=0;
        for(float y=BASE_FLOOR-R_SMALL; y>BASE_FLOOR-R_SMALL-3.f*dy; y-=dy,++row){
            float off=(row%2)? dx*0.5f:0.f;
            for(float x=WALL_L+R_SMALL+off; x<WALL_R-R_SMALL; x+=dx){
                bool near=false;
                for(const B& b:bigs){
                    float ddx=x-b.x, ddy=y-b.y, rad=R_BIG+R_SMALL+3.f;
                    if(ddx*ddx+ddy*ddy<rad*rad){ near=true; break; }
                }
                if(near) continue;
                float jx=(hash(sd+200u+(unsigned)ps.size())-0.5f)*2.f;
                ps.push_back({x+jx,y,0.f,0.f,R_SMALL,false});
            }
        }
        for(const B& b:bigs) ps.push_back({b.x,b.y,0.f,0.f,R_BIG,true});
        return ps;
    }

    static void integrate(std::vector<P>& ps, float dt, float t){
        const float g=1500.f, e=0.12f;
        const float vibF=8.5f, vibA=13.f, omega=6.2831853f*vibF;
        float floorY=BASE_FLOOR+vibA*sinf(omega*t);
        float vFloor=vibA*omega*cosf(omega*t);

        for(P& p:ps){
            p.vy+=g*dt;
            p.x+=p.vx*dt;
            p.y+=p.vy*dt;
        }
        for(P& p:ps){
            if(p.x-p.r<WALL_L){
                p.x=WALL_L+p.r;
                if(p.vx<0.f) p.vx=-p.vx*e;
                p.vy*=0.98f; p.vx*=0.9f;
            }
            if(p.x+p.r>WALL_R){
                p.x=WALL_R-p.r;
                if(p.vx>0.f) p.vx=-p.vx*e;
                p.vy*=0.98f; p.vx*=0.9f;
            }
            if(p.y-p.r<CEIL_Y){
                p.y=CEIL_Y+p.r;
                if(p.vy<0.f) p.vy=-p.vy*e;
            }
            if(p.y+p.r>floorY){
                p.y=floorY-p.r;
                float rel=p.vy-vFloor;
                if(rel>0.f) p.vy=vFloor-e*rel;
                p.vx*=0.86f;
            }
            p.vx*=0.995f;
        }
        // Two relaxation/impulse passes for unilateral disc contacts.
        for(int pass=0;pass<2;++pass){
            for(size_t i=0;i<ps.size();++i){
                for(size_t j=i+1;j<ps.size();++j){
                    P& a=ps[i]; P& b=ps[j];
                    float dx=b.x-a.x, dy=b.y-a.y, rr=a.r+b.r;
                    float d2=dx*dx+dy*dy;
                    if(d2<=0.0001f || d2>=rr*rr) continue;
                    float d=sqrtf(d2), nx=dx/d, ny=dy/d, ov=rr-d;
                    float ma=a.r*a.r, mb=b.r*b.r;
                    float ima=1.f/ma, imb=1.f/mb, sum=ima+imb;
                    float wa=ima/sum, wb=imb/sum;
                    a.x-=nx*ov*wa; a.y-=ny*ov*wa;
                    b.x+=nx*ov*wb; b.y+=ny*ov*wb;
                    float rvx=b.vx-a.vx, rvy=b.vy-a.vy;
                    float vn=rvx*nx+rvy*ny;
                    if(vn<0.f){
                        float jimp=-(1.f+0.10f)*vn/sum;
                        float ix=jimp*nx, iy=jimp*ny;
                        a.vx-=ix*ima; a.vy-=iy*ima;
                        b.vx+=ix*imb; b.vy+=iy*imb;
                        float tx=-ny, ty=nx;
                        float vt=(b.vx-a.vx)*tx+(b.vy-a.vy)*ty;
                        float jt=-vt*0.15f/sum;
                        float jtx=jt*tx, jty=jt*ty;
                        a.vx-=jtx*ima; a.vy-=jty*ima;
                        b.vx+=jtx*imb; b.vy+=jty*imb;
                    }
                }
            }
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("granulardem dimensions");
        const float seconds=frame/std::max(fps,1.f);

        std::vector<P> ps=initial(seed);
        const int sub=6;
        const float dt=(1.f/std::max(fps,1.f))/float(sub);
        int steps=frame*sub;
        float t=0.f;
        for(int s=0;s<steps;++s){ integrate(ps,dt,t); t+=dt; }
        float floorY=BASE_FLOOR+13.f*sinf(6.2831853f*8.5f*seconds);

        std::vector<RGBA> out((size_t)w*h, RGBA{0,0,0,0});
        const float sx=float(w)/float(FW);

        auto blend=[&](int X,int Y,float r,float g,float b,float a){
            if(X<0||Y<0||X>=w||Y>=h||a<=0.f) return;
            a=std::clamp(a,0.f,1.f);
            int idx=Y*w+X;
            out[idx]={r*a,g*a,b*a,a};
        };
        // Container walls and the oscillating floor (2D cross-section).
        auto vline=[&](float fx,float y0,float y1){
            int X=(int)(fx*sx);
            int ya=(int)(y0*sx), yb=(int)(y1*sx);
            if(ya>yb) std::swap(ya,yb);
            for(int Y=ya;Y<=yb;++Y){ blend(X,Y,0.30f,0.38f,0.50f,0.55f); blend(X+1,Y,0.30f,0.38f,0.50f,0.30f); }
        };
        vline(WALL_L,CEIL_Y,BASE_FLOOR+18);
        vline(WALL_R,CEIL_Y,BASE_FLOOR+18);
        {
            int Y=(int)(floorY*sx);
            int xl=(int)(WALL_L*sx), xr=(int)(WALL_R*sx);
            for(int X=xl;X<=xr;++X){ blend(X,Y,0.34f,0.42f,0.55f,0.6f); blend(X,Y+1,0.34f,0.42f,0.55f,0.3f); }
        }

        for(const P& p:ps){
            float cx=p.x*sx, cy=p.y*sx, rr=p.r*sx;
            int x0=std::max(0,(int)(cx-rr-1)), x1=std::min(w-1,(int)(cx+rr+1));
            int y0=std::max(0,(int)(cy-rr-1)), y1=std::min(h-1,(int)(cy+rr+1));
            float baseR=p.big?0.85f:0.30f;
            float baseG=p.big?0.62f:0.42f;
            float baseB=p.big?0.30f:0.58f;
            for(int Y=y0;Y<=y1;++Y){
                for(int X=x0;X<=x1;++X){
                    float ddx=(X+0.5f-cx), ddy=(Y+0.5f-cy);
                    float dist=sqrtf(ddx*ddx+ddy*ddy);
                    if(dist>rr+0.5f) continue;
                    float cov=std::clamp((rr+0.5f-dist)/1.5f,0.f,1.f);
                    float nz=sqrtf(std::max(0.f,1.f-(dist/rr)*(dist/rr)));
                    float diff=0.35f+0.65f*nz;
                    float lx=-0.45f, ly=-0.55f, lz=0.70f;
                    float ni=1.f/sqrtf(lx*lx+ly*ly+lz*lz);
                    float spec=powf(std::max(0.f,nz*lz+(-ddx/rr)*lx*ni+(-ddy/rr)*ly*ni),24.f)*0.5f;
                    float r=std::clamp(baseR*diff+spec,0.f,1.f);
                    float g=std::clamp(baseG*diff+spec,0.f,1.f);
                    float b=std::clamp(baseB*diff+spec,0.f,1.f);
                    blend(X,Y,r,g,b,cov);
                }
            }
        }
        return out;
    }
};
}
