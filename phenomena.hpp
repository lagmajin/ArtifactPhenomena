#pragma once
#include <tbb/parallel_for.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace artifact {
enum class Effect { Crystal, Reaction, Ink, Phase };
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
                case Effect::Phase: {
                    // u is temperature (melting point .5), v is liquid fraction.
                    // Substrate cooling toward the supercooled ambient removes
                    // latent heat. Phase change is limited to cells next to a
                    // mostly opposite-phase neighbor (hex stencil), so the
                    // metastable liquid stays liquid ahead of the front and
                    // the front advances at the interface rate, not instantly.
                    constexpr float Tm=.5f, half=.07f, latent=.30f, ambient=.34f;
                    float T=p.u+du*.14f*(.65f+.7f*grain[i]);
                    T+=.03f*(ambient-T);
                    float phi=p.v;
                    int side=y%2 ? r : l;
                    auto opposed=[&](int j){ return std::abs(state[j].v-phi)>.20f; };
                    bool interface=(phi>1e-4f && phi<.9999f) ||
                        opposed(l) || opposed(r) || opposed(i+up) || opposed(i+down) ||
                        opposed(side+up) || opposed(side+down);
                    if(interface){
                        float eq=T<=Tm-half ? 0.f : T>=Tm+half ? 1.f :
                                 (T-(Tm-half))/(2*half);
                        float rate=.032f*(.6f+.8f*grain[i]);
                        float d=std::clamp(eq-phi,-rate,rate);
                        phi+=d;
                        T-=latent*d;
                    }
                    p.u=std::clamp(T,0.f,1.f);
                    p.v=std::clamp(phi,0.f,1.f);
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
            if(c.effect==Effect::Phase){
                // Smooth heterogeneity so the front grows lobes, not white noise.
                float s1=float((c.seed%628u))/100.f, s2=float((c.seed/7u%628u))/100.f;
                grain[i]=std::clamp(.5f+.26f*std::sin(x*.021f+s1)*std::cos(y*.019f+s2)
                                    +.18f*std::sin((x*.8f+y)*.043f+s1*1.7f)
                                    +.12f*std::sin(y*.11f-x*.05f+s2)
                                    +.10f*std::sin(x*.33f+s1*3.f)*std::sin(y*.29f+s2*2.f),0.f,1.f);
            }
            int dx=x-c.width/2, dy=y-c.height/2;
            int radius=c.effect==Effect::Crystal ? 0 :
                       c.effect==Effect::Phase ? std::clamp(std::min(c.width,c.height)/24,3,48) : 9;
            bool spot=dx*dx+dy*dy<=radius*radius;
            if(c.effect==Effect::Phase){
                float ang=std::atan2(float(dy),float(dx));
                float rr=radius*(1+.18f*std::sin(3*ang+float(c.seed))+.10f*std::sin(8*ang));
                spot=dx*dx+dy*dy<=rr*rr;
            }
            if(c.effect==Effect::Reaction){
                unsigned id=(y/24)*1024+x/24+c.seed;
                int sx=x%24-5-int(14*noise(id+1000000));
                int sy=y%24-5-int(14*noise(id+2000000));
                spot |= noise(id)<.55f && sx*sx+sy*sy<25;
            }
            float a=mask.empty() ? float(spot) : std::clamp(mask[i],0.f,1.f);
            if(c.effect==Effect::Crystal) a=float(a>=.5f);
            if(c.effect==Effect::Phase){
                // a is the initial solid fraction: cold solid in supercooled liquid.
                float T=.36f-.09f*a+(grain[i]-.5f)*.05f;
                initial[i]={std::clamp(T,0.f,1.f),1-a};
            } else initial[i]={1-a,a};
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
            if(c.effect==Effect::Phase){
                // Solid fraction. Freshly frozen ice near Tm is translucent;
                // older solid that cooled toward the ambient is opaque.
                v=(1-v)*std::clamp(.45f+(.5f-state[i].u)*2.2f,.45f,1.f)*(.94f+.06f*grain[i]);
            }
            float a=std::clamp(v*color.a,0.f,1.f);
            pixels[i]={a*color.r,a*color.g,a*color.b,a};
        }
        return pixels;
    }
};
}
