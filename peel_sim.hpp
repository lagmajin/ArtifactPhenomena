#pragma once
#include "phenomena.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace artifact {
// History-stepping peeling solver for a film lifting off a substrate,
// presented through the same oblique 2.5D camera as the projection layers.
// This is the deepening companion to the continuous grid `peel` effect
// (adhesion is a random field, stress is not recomputed) and the time-direct
// peel3d visual proxy (no history). Here every sheet vertex carries a
// bonded/debond amount; a debond front advects from an initial edge defect,
// faster where adhesion is weak and where the lifting curl concentrates
// stress, and debonded vertices are released from the substrate into a
// damped curl height. The front and the lifted flap are integrated over
// time and rebuilt from the seed on every frame, so frames are seekable.
//
// It is NOT a continuum FEM and does not recompute a full stress tensor:
// front concentration is a scalar curl/advection feedback, bending is a
// damped target spring, and there is no plasticity, fracture mechanics or
// true 3D shell. Those remain out of scope. CPU-only, no GPU parity host.
struct PeelSim {
    int width = 480, height = 270;
    unsigned seed = 42;
    float fps = 30;

    static constexpr int FW = 960, FH = 540;
    static constexpr int NW = 20, NH = 13;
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

    struct V { float x,y,z,vz,adh,deb; };

    static int idx(int i,int j){ return j*NW+i; }

    static std::vector<V> initial(unsigned sd){
        std::vector<V> vs;
        vs.reserve(NW*NH);
        for(int j=0;j<NH;++j){
            for(int i=0;i<NW;++i){
                float gx=CX+(i-(NW-1)*0.5f)*D0;
                float gy=CY+(j-(NH-1)*0.5f)*D0*0.82f;
                float adh=vnoise(i*0.35f+11.f, j*0.35f+7.f, sd+9u);
                float deb=(i==0)?0.5f:0.f; // initial edge defect / peel start
                vs.push_back({gx,gy,0.f,0.f,adh,deb});
            }
        }
        return vs;
    }

    static void step(std::vector<V>& vs, float dt){
        const float kFront=2.3f, curlAmp=150.f, kZ=16.f;
        // 1) Debond-front advection: bonded vertices just past a debonded
        //    neighbour release progressively. Weak adhesion (low adh) and
        //    curl/front concentration speed it; debond is monotone history.
        for(int j=0;j<NH;++j){
            for(int i=1;i<NW;++i){
                V& p=vs[idx(i,j)];
                if(p.deb>=1.f) continue;
                const V& L=vs[idx(i-1,j)];
                if(L.deb<=0.25f) continue;
                float front=std::clamp(0.4f+0.6f*std::max(L.z,p.z)*0.012f+0.3f*L.deb,0.f,1.5f);
                float rate=kFront*(1.25f-p.adh)*(0.35f+0.65f*front);
                p.deb=std::clamp(p.deb+rate*dt,0.f,1.f);
            }
        }
        // 2) Released flap lifts into a damped curl; bonded sites stay
        //    pinned to the substrate. deb drives a smooth lift so the front
        //    edge rises and the peeled region carries a curled height.
        for(V& p:vs){
            float target=0.f;
            if(p.deb>0.02f){
                float lift=smth(0.05f,0.9f,p.deb);
                target=curlAmp*lift*(0.40f+0.60f*p.deb);
            }
            p.vz+=(target-p.z)*kZ*dt;
            p.vz*=0.82f;
            p.z+=p.vz*dt;
            if(p.deb<=0.02f){ p.z=0.f; p.vz=0.f; }
            if(p.z<0.f){ p.z=0.f; if(p.vz<0.f) p.vz*=-0.05f; }
            p.z=std::clamp(p.z,0.f,235.f);
            p.vz=std::clamp(p.vz,-800.f,800.f);
        }
    }

    std::vector<RGBA> render(int frame) const {
        if(frame<0) throw std::invalid_argument("negative frame");
        const int w=width, h=height;
        if(w<1 || h<1 || w>16384 || h>16384)
            throw std::invalid_argument("peelsim dimensions");
        const float seconds=frame/std::max(fps,1.f);
        (void)seconds;

        std::vector<V> vs=initial(seed);
        const float dt=(1.f/std::max(fps,1.f))/float(SUB);
        int steps=(int)std::lround(frame*SUB);
        for(int s=0;s<steps;++s) step(vs,dt);

        constexpr int GW=FW, GH=FH;
        std::vector<float> height((size_t)GW*GH,0.f), cover((size_t)GW*GH,0.f);
        auto vAt=[&](int i,int j)->const V& { return vs[idx(std::clamp(i,0,NW-1),std::clamp(j,0,NH-1))]; };
        tbb::parallel_for(0,GH,[&](int py){
            for(int px=0;px<GW;++px){
                float fi=(px-CX)/D0 + (NW-1)*0.5f;
                float fj=(py-CY)/(D0*0.82f) + (NH-1)*0.5f;
                if(fi<0.f||fj<0.f||fi>NW-1||fj>NH-1) continue;
                int i=(int)fi, j=(int)fj; float u=fi-i, v=fj-j;
                const V& a=vAt(i,j); const V& b=vAt(i+1,j);
                const V& c=vAt(i,j+1); const V& d=vAt(i+1,j+1);
                float z=(1-v)*((1-u)*a.z+u*b.z)+v*((1-u)*c.z+u*d.z);
                float cov=std::min({1.f, fi, (NW-1)-fi, fj, (NH-1)-fj});
                int k=py*GW+px;
                height[k]=z; cover[k]=std::clamp(cov*1.4f,0.f,1.f);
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
                // Warm adhered-film grey; the lifted curl catches a bright rim.
                float r=0.09f+0.14f*diff+0.95f*spec+0.28f*fres;
                float g=0.07f+0.12f*diff+0.90f*spec+0.22f*fres;
                float b=0.05f+0.10f*diff+0.80f*spec+0.18f*fres;
                float a=std::clamp(cover[k]*(0.80f+0.12f*std::min(1.f,height[k]*0.05f)),0.f,1.f);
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
