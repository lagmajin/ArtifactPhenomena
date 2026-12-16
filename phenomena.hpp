#pragma once
#include <tbb/parallel_for.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace artifact {
enum class Effect { Crystal, Reaction, Ink };
struct RGBA { float r,g,b,a; };
struct Config {
    Effect effect;
    int width, height;
    unsigned seed = 42;
    int stepsPerFrame = 4;
    RGBA color = {.42f,.83f,1,1};
};

class Simulation {
    struct Cell { float u=1, v=0; };
    const Config c;
    std::vector<Cell> initial, state, next;
    std::vector<float> grain;
    int frame = 0;

    static float noise(uint32_t x) {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        return (x ^ (x >> 16)) / 4294967296.f;
    }

    void step() {
        const int w=c.width, h=c.height;
        tbb::parallel_for(0,h,[&](int y){
            for(int x=0;x<w;++x){
                int i=y*w+x;
                int l=i-(x>0), r=i+(x+1<w);
                int up=y ? -w : 0, down=y+1<h ? w : 0;
                Cell p=state[i];
                float du=0,dv=0;
                int frozen=0;
                auto visit=[&](int j){
                    Cell q=state[j];
                    du+=q.u-p.u;
                    float k=c.effect==Effect::Ink ? .03f+.17f*std::min(grain[i],grain[j]) : 1.f;
                    dv+=k*(q.v-p.v);
                    frozen+=q.v>=1;
                };
                visit(l); visit(r); visit(i+up); visit(i+down);
                switch(c.effect){
                case Effect::Reaction: {
                    // Gray-Scott, five-point Laplacian, dt = 1
                    float uvv=p.u*p.v*p.v;
                    p.u+=.16f*du-uvv+.035f*(1-p.u);
                    p.v+=.08f*dv+uvv-.097f*p.v;
                    break;
                }
                case Effect::Ink:
                    p.v+=dv;
                    break;
                case Effect::Crystal: {
                    // Offset hex rows. Exposed tips receive more vapor.
                    int side=y%2 ? r : l;
                    visit(side+up); visit(side+down);
                    if(p.v>=1) break;
                    p.u+=.15f*du;
                    if(frozen){
                        float deposit=p.u*(.42f+.22f*grain[i])/(frozen==2 ? 4.f : 1.f);
                        p.u-=deposit;
                        p.v=std::min(1.f,p.v+deposit);
                        if(p.v>=1) p.u=0;
                    }
                    break;
                }
                }
                next[i]=p;
            }
        });
        state.swap(next);
    }
public:
    // Optional row-major alpha mask sets the initial nuclei.
    explicit Simulation(Config config, const std::vector<float>& mask={}):c(config){
        if(c.width<1 || c.height<1 || c.width>16384 || c.height>16384 || c.stepsPerFrame<1)
            throw std::invalid_argument("invalid dimensions or steps");
        int n=c.width*c.height;
        if(!mask.empty() && mask.size()!=size_t(n)) throw std::invalid_argument("mask size");
        initial.resize(n);
        grain.resize(n);
        for(int i=0;i<n;++i){
            int x=i%c.width, y=i/c.width;
            grain[i]=noise(i+c.seed);
            int dx=x-c.width/2, dy=y-c.height/2;
            int radius=c.effect==Effect::Crystal ? 0 : 9;
            bool spot=dx*dx+dy*dy<=radius*radius;
            if(c.effect==Effect::Reaction){
                unsigned id=(y/24)*1024+x/24+c.seed;
                int sx=x%24-5-int(14*noise(id+1000000));
                int sy=y%24-5-int(14*noise(id+2000000));
                spot |= noise(id)<.55f && sx*sx+sy*sy<25;
            }
            float a=mask.empty() ? float(spot) : std::clamp(mask[i],0.f,1.f);
            if(c.effect==Effect::Crystal) a=float(a>=.5f);
            initial[i]={1-a,a};
        }
        state=next=initial;
    }

    void seek(int target){
        if(target<0) throw std::invalid_argument("negative frame");
        if(target<frame){ state=initial; frame=0; }
        while(frame<target){
            for(int s=0;s<c.stepsPerFrame;++s) step();
            ++frame;
        }
    }

    std::vector<RGBA> render(int target){
        seek(target);
        return shade(c.color);
    }

    std::vector<RGBA> shade(RGBA color) const {
        std::vector<RGBA> pixels(state.size());
        for(size_t i=0;i<state.size();++i){
            float v=state[i].v;
            if(c.effect==Effect::Ink) v=1-std::exp(-6*v);
            if(c.effect==Effect::Reaction) v*=2.6f;
            float a=std::clamp(v*color.a,0.f,1.f);
            pixels[i]={a*color.r,a*color.g,a*color.b,a};
        }
        return pixels;
    }
};
}
