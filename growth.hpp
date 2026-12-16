#pragma once
#include "phenomena.hpp"
#include <queue>
#include <limits>

namespace artifact {
// Precompute arrival times in reference pixels, independent of output size.
class Growth {
public:
    enum class Kind { Arc, Cracks, Rust };
private:
    static constexpr int W=960,H=540;
    Kind kind;
    unsigned seed;
    std::vector<float> arrival, density;
    static float hash(uint32_t x){
        x^=x>>16; x*=0x7feb352d; x^=x>>15; x*=0x846ca68b; x^=x>>16;
        return (x>>8)/16777216.f;
    }
    float noise(float x,float y) const {
        int i=std::floor(x), j=std::floor(y);
        float u=x-i,v=y-j;
        u*=u*(3-2*u); v*=v*(3-2*v);
        unsigned k=seed+i+4099*j;
        return (1-v)*((1-u)*hash(k)+u*hash(k+1))+
               v*((1-u)*hash(k+4099)+u*hash(k+4100));
    }

    // Directed branching leaders. Lateral branches have a finite energy budget.
    void arc(){
        unsigned k=seed;
        struct Tip { float x,y,angle,life,time,power; };
        std::vector<Tip> tips{{W*.5f,0,0,H*1.6f,0,1}};
        while(!tips.empty()){
            auto [x,y,a,life,t,p]=tips.back();
            tips.pop_back();
            while(life>0 && x>=0 && x<W && y>=0 && y<H){
                a=.89f*a+(hash(++k)-.5f)*.95f;
                if(p>.95f) a=std::clamp(a,-1.18f,1.18f);
                if(p>.22f && hash(++k)<.066f){
                    float side=hash(++k)<.5f ? -1.f : 1.f;
                    float length=(20+170*hash(++k))*p;
                    tips.push_back({x,y,a+side*1.35f,length,t,p*.58f});
                }
                for(int s=0;s<6;++s){
                    for(int j=std::max(0,int(y)-4);j<=std::min(H-1,int(y)+4);++j)
                    for(int i=std::max(0,int(x)-4);i<=std::min(W-1,int(x)+4);++i){
                        float d=(x-i)*(x-i)+(y-j)*(y-j);
                        float value=p*(.8f*std::exp(-d/(.25f+p))+.2f*std::exp(-d/8));
                        int index=j*W+i;
                        if(value>density[index]){
                            density[index]=value;
                            arrival[index]=t;
                        }
                    }
                    x+=.5f*std::sin(a); y+=.5f*std::cos(a);
                    life-=.5f; t+=.5f/(180*p);
                }
            }
        }
    }

    // Shortest travel times through a spatially varying medium.
    // Colliding fronts define the boundaries of shrinking clay domains.
    void fronts(){
        using Entry=std::pair<float,int>;
        std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> heap;
        std::vector<int> owner(W*H,-1);
        bool rust=kind==Kind::Rust;
        for(unsigned i=0;i<(rust?22u:160u);++i){
            int pos=int(hash(seed+i)*W*H)%(W*H);
            arrival[pos]=rust?hash(seed+500+i)*1.8f:0;
            owner[pos]=i;
            heap.push({arrival[pos],pos});
        }
        for(int y=0;y<H;++y)
        for(int x=0;x<W;++x){
            density[y*W+x]=.46f*noise(x/32.f,y/32.f)+.28f*noise(x/8.f,y/8.f)
                          +.26f*hash(seed+y*W+x);
        }
        while(!heap.empty()){
            auto [time,i]=heap.top(); heap.pop();
            if(time>arrival[i]) continue;
            for(int dy=-1;dy<=1;dy++)
            for(int dx=-1;dx<=1;dx++){
                int x=i%W+dx,y=i/W+dy;
                if(x<0 || x>=W || y<0 || y>=H || (!dx&&!dy)) continue;
                int j=y*W+x;
                float resistance=.15f+2.8f*density[j]*density[j];
                float next=time+resistance*(dx && dy ?1.414214f:1.f)/(rust?42:32);
                if(next<arrival[j]){
                    arrival[j]=next;
                    owner[j]=owner[i];
                    heap.push({next,j});
                }
            }
        }
        if(rust) return;
        auto times=arrival;
        std::fill(arrival.begin(),arrival.end(),std::numeric_limits<float>::infinity());
        for(int y=0;y<H-1;y++)
        for(int x=0;x<W-1;x++){
            int i=y*W+x;
            if(owner[i]==owner[i+1] && owner[i]==owner[i+W]) continue;
            float start=times[i]*.28f+x*.0028f+.6f*noise(x/100.f,y/100.f);
            for(int j=std::max(0,y-3);j<=std::min(H-1,y+3);j++)
            for(int k=std::max(0,x-3);k<=std::min(W-1,x+3);k++){
                float t=start+.48f*std::hypot(float(k-x),float(j-y));
                arrival[j*W+k]=std::min(arrival[j*W+k],t);
            }
        }
    }
public:
    explicit Growth(Kind type,unsigned seed=42):kind(type),seed(seed),
        arrival(W*H,std::numeric_limits<float>::infinity()),density(W*H){
        if(kind==Kind::Arc) arc(); else fronts();
    }
    std::vector<RGBA> render(int w,int h,float seconds) const {
        if(w<1 || h<1 || w>16384 || h>16384 || !std::isfinite(seconds) || seconds<0)
            throw std::invalid_argument("growth parameters");
        std::vector<RGBA> out(w*h);
        auto sample=[&](int i){
            float age=seconds-arrival[i], d=density[i];
            float a=std::clamp(age*6.f,0.f,1.f);
            if(kind==Kind::Arc){
                a*=d*(.54f+.46f*std::exp(-std::max(0.f,age)*4));
                return RGBA{.60f*a,.83f*a,a,a};
            }
            if(kind==Kind::Cracks)
                return RGBA{.18f*a*d,.10f*a*d,.065f*a*d,a};
            float fresh=std::exp(-std::max(0.f,age)*1.6f);
            a*=.7f+.3f*d;
            return RGBA{a*(.25f+.38f*fresh+.34f*d),a*(.065f+.24f*fresh+.13f*d),.055f*a,a};
        };
        auto mix=[](RGBA a,RGBA b,float u){
            return RGBA{a.r+(b.r-a.r)*u,a.g+(b.g-a.g)*u,
                        a.b+(b.b-a.b)*u,a.a+(b.a-a.a)*u};
        };
        tbb::parallel_for(0,h,[&](int y){
            float v=std::max(0.f,(y+.5f)*H/h-.5f);
            int top=int(v)*W, bottom=std::min(top+W,(H-1)*W);
            for(int x=0;x<w;++x){
                float u=std::max(0.f,(x+.5f)*W/w-.5f);
                int l=int(u),r=std::min(W-1,l+1);
                out[y*w+x]=mix(mix(sample(top+l),sample(top+r),u-l),
                               mix(sample(bottom+l),sample(bottom+r),u-l),v-int(v));
            }
        });
        return out;
    }
};
}
