#pragma once
#include "phenomena.hpp"

namespace artifact {
// Kinematic approximation of a syrup jet deposited on a moving surface.
// Units are relative to the image height. Positive y points down.
struct Coil {
    float flow=.00085f, speed=.32f, gravity=1.45f;
    float turnsPerSecond=1.65f, belt=.125f;

    struct Point { float x,y,z,radius; };
    static constexpr float pi=3.14159265f;
    float flight() const {
        return 1.26f/(std::sqrt(speed*speed+1.26f*gravity)+speed);
    }
    Point point(float t,float release) const {
        float fall=flight();
        float age=t-release;
        float tau=std::min(age,fall);
        float lag=std::max(0.f,age-fall);
        float v=speed+gravity*tau;
        // Viscous buckling: when the belt carries the thread away slower than
        // it is deposited, the jet coils more tightly and folds on itself.
        float depositSpeed=speed+gravity*fall;
        float buckle=std::clamp(1.f-belt/std::max(.01f,depositSpeed*.35f),0.f,1.f);
        float phase=2*pi*turnsPerSecond*(1.f+1.4f*buckle)*release;
        float radius=(speed+gravity*fall)/(2*pi*turnsPerSecond)*(1.f-.5f*buckle);
        float bend=std::pow(tau/fall,8.f)*radius;
        // The jet flattens once it lands, so deposited discs are wider than
        // the free jet while its cross-section stays flux-conserving.
        float spread=1.f+.5f*std::min(1.f,lag*4.f);
        return {.28f-belt*lag+bend*std::cos(phase),
                .11f+speed*tau+.5f*gravity*tau*tau,
                bend*std::sin(phase),std::sqrt(flow/(pi*v))*spread};
    }
    std::vector<RGBA> render(int w,int h,float seconds) const {
        if(w<1 || h<1 || w>16384 || h>16384 || !(seconds>=0 && seconds<3600)
           || !(speed>0 && gravity>=0 && flow>0 && turnsPerSecond>0 && belt>=0)
           || !std::isfinite(speed+gravity+flow+turnsPerSecond+belt)
           || speed>10 || speed<.05f || gravity>20 || flow>.05f ||
              turnsPerSecond<.25f || turnsPerSecond>10 || belt>2)
            throw std::invalid_argument("coil parameters");
        std::vector<RGBA> out(w*h);
        std::vector<float> depth(w*h,-100);
        // Sample closely enough that neighboring discs overlap.
        float step=1.f/(h*(speed+gravity*flight()+belt+2)*2);
        float start=std::max(0.f,seconds-10.f);
        int count=int(std::ceil((seconds-start)/step));
        for(int n=0;n<=count;++n){
            Point p=point(seconds,std::min(seconds,start+n*step));
            float cx=.5f*w+h*p.x,cy=h*(p.y+.38f*p.z),r=h*p.radius;
            for(int y=std::max(0,int(cy-r-1));y<=std::min(h-1,int(cy+r+1));y++)
            for(int x=std::max(0,int(cx-r-1));x<=std::min(w-1,int(cx+r+1));x++){
                float u=(x+.5f-cx)/r,v=(y+.5f-cy)/r;
                float q=u*u+v*v;
                if(q>1) continue;
                float nz=std::sqrt(1-q);
                int i=y*w+x;
                float z=p.z+.18f*p.y+p.radius*nz;
                if(z<=depth[i]) continue;
                depth[i]=z;
                // Temporarily store the nearest surface normal and radius.
                out[i]={u,v,nz,r};
            }
        }
        // Only shade visible samples. Overlapping discs share many pixels.
        tbb::parallel_for(0,h,[&](int y){
            for(int x=0;x<w;x++){
                int i=y*w+x;
                auto [u,v,nz,r]=out[i];
                if(r==0) continue;
                float q=u*u+v*v;
                float light=std::max(0.f,-.51f*u-.48f*v+.714f*nz);
                float shine=.85f*std::pow(light,32.f);
                float rim=std::pow(1-nz,3.f);
                float a=std::min(1.f,r*(1-std::sqrt(q))+.5f);
                out[i]={a*std::min(1.f,.64f+.33f*light+.2f*rim+shine),
                        a*(.21f+.3f*light+.14f*rim+.48f*shine),
                        a*(.015f+.03f*light+.65f*shine),a};
            }
        });
        return out;
    }
};
}
