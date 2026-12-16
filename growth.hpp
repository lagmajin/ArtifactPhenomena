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

    // Dielectric breakdown on a coarse lattice. The potential solves Laplace's
    // equation between the top electrode, the grounded boundary and the tree;
    // each empty neighbour of the tree grows with probability proportional to
    // the local field, so tips advance faster than screened side cells. The
    // tree is painted back into the reference-resolution fields.
    void arc(){
        constexpr int CW=128, CH=72;
        enum : unsigned char { Empty, Tree, Fixed };
        std::vector<unsigned char> cell(size_t(CW)*CH,Empty);
        std::vector<float> phi(size_t(CW)*CH,0.f);
        auto at=[&](int x,int y){ return y*CW+x; };
        // A narrow electrode at the top centre; the other walls are grounded.
        for(int x=CW/2-6;x<=CW/2+6;++x){ cell[at(x,0)]=Fixed; phi[at(x,0)]=1; }
        for(int x=0;x<CW;++x) cell[at(x,CH-1)]=Fixed;
        for(int y=0;y<CH;++y){ cell[at(0,y)]=Fixed; cell[at(CW-1,y)]=Fixed; }
        unsigned k=seed;
        auto rnd=[&](){ return hash(++k); };
        auto relax=[&](int sweeps){
            constexpr float omega=1.7f;
            for(int s=0;s<sweeps;++s)
                for(int y=1;y<CH-1;++y)
                    for(int x=1;x<CW-1;++x){
                        int i=y*CW+x;
                        if(cell[i]) continue;
                        float target=.25f*(phi[i-1]+phi[i+1]+phi[i-CW]+phi[i+CW]);
                        phi[i]+=omega*(target-phi[i]);
                    }
        };
        struct Reached { int x,y; float t; };
        // Project the coarse tree into the reference-resolution fields.
        auto paint=[&](const std::vector<Reached>& reached){
            float scale=float(W)/CW;
            int reach=int(std::ceil(scale*3.0f));
            for(auto& p:reached){
                float cx=(p.x+.5f)*scale, cy=(p.y+.5f)*float(H)/CH;
                for(int y=std::max(0,int(cy)-reach);y<std::min(H,int(cy)+reach+1);++y)
                for(int x=std::max(0,int(cx)-reach);x<std::min(W,int(cx)+reach+1);++x){
                    float d=std::hypot(x+.5f-cx,y+.5f-cy)/scale;
                    float value=std::exp(-d*d/3.5f);
                    int index=y*W+x;
                    if(value>density[index]){
                        density[index]=value;
                        arrival[index]=p.t;
                    }
                }
            }
        };
        std::vector<Reached> reached{{CW/2,2,0}};
        cell[at(CW/2,2)]=Tree; phi[at(CW/2,2)]=1;
        std::vector<int> candidates;
        std::vector<int> stamp(size_t(CW)*CH,-1);
        int tag=0;
        constexpr int steps=180;
        constexpr int picks=3;
        constexpr float eta=1.0f;
        auto weight=[&](int j){ return std::pow(std::max(phi[j],1e-4f),eta); };
        for(int step=0;step<steps;++step){
            relax(step ? 70 : 2500);
            for(int pick=0;pick<picks;++pick){
                candidates.clear();
                ++tag;
                for(auto& p:reached){
                    const int dx[4]={1,-1,0,0}, dy[4]={0,0,1,-1};
                    for(int n=0;n<4;++n){
                        int nx=p.x+dx[n], ny=p.y+dy[n];
                        if(nx<1 || nx>=CW-1 || ny<1 || ny>=CH-1) continue;
                        int j=at(nx,ny);
                        if(cell[j]!=Empty || stamp[j]==tag) continue;
                        stamp[j]=tag;
                        candidates.push_back(j);
                    }
                }
                if(candidates.empty()){ paint(reached); return; }
                int chosen=candidates.back();
                if(rnd()<.30f){
                    // Stochastic branching: start a side leader at the weakest
                    // field instead of following the main tip.
                    chosen=candidates[0];
                    for(int j:candidates) if(phi[j]<phi[chosen]) chosen=j;
                } else {
                    double total=0;
                    for(int j:candidates) total+=weight(j);
                    double r=rnd()*total;
                    for(int j:candidates){
                        r-=weight(j);
                        if(r<=0){ chosen=j; break; }
                    }
                }
                cell[chosen]=Tree; phi[chosen]=1;
                reached.push_back({chosen%CW,chosen/CW,float(step+1)/steps*2.8f});
            }
        }
        paint(reached);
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
            // A steep arrival-time gradient means a strongly stressed
            // boundary, so the crack opens faster there.
            float slope=std::abs(times[i+1]-times[i])+std::abs(times[i+W]-times[i]);
            for(int j=std::max(0,y-3);j<=std::min(H-1,y+3);j++)
            for(int k=std::max(0,x-3);k<=std::min(W-1,x+3);k++){
                float t=start+.48f*std::hypot(float(k-x),float(j-y))*(1.f+.6f*slope);
                arrival[j*W+k]=std::min(arrival[j*W+k],t);
            }
        }
        // The drying plate pulls on the intact material. Each crack line
        // releases the stress around it, so a second propagation crosses the
        // remaining intact regions faster and the network reconnects there.
        std::vector<float> stress(W*H,1.f);
        for(int i=0;i<W*H;++i){
            if(!std::isfinite(arrival[i])) continue;
            int cx=i%W, cy=i/W;
            for(int j=std::max(0,cy-5);j<=std::min(H-1,cy+5);j++)
            for(int k=std::max(0,cx-5);k<=std::min(W-1,cx+5);k++){
                float d2=float((k-cx)*(k-cx)+(j-cy)*(j-cy));
                stress[j*W+k]=std::min(stress[j*W+k],1.f-std::exp(-d2/8.f));
            }
        }
        std::fill(arrival.begin(),arrival.end(),std::numeric_limits<float>::infinity());
        std::fill(owner.begin(),owner.end(),-1);
        for(unsigned i=0;i<160u;++i){
            int pos=int(hash(seed+i)*W*H)%(W*H);
            arrival[pos]=0;
            owner[pos]=i;
            heap.push({0.f,pos});
        }
        while(!heap.empty()){
            auto [time,i]=heap.top(); heap.pop();
            if(time>arrival[i]) continue;
            for(int dy=-1;dy<=1;dy++)
            for(int dx=-1;dx<=1;dx++){
                int x=i%W+dx,y=i/W+dy;
                if(x<0 || x>=W || y<0 || y>=H || (!dx&&!dy)) continue;
                int j=y*W+x;
                float resistance=(.15f+2.8f*density[j]*density[j])*(1.f-.55f*stress[j]);
                float next=time+resistance*(dx && dy ?1.414214f:1.f)/32.f;
                if(next<arrival[j]){
                    arrival[j]=next;
                    owner[j]=owner[i];
                    heap.push({next,j});
                }
            }
        }
        times=arrival;
        std::fill(arrival.begin(),arrival.end(),std::numeric_limits<float>::infinity());
        for(int y=0;y<H-1;y++)
        for(int x=0;x<W-1;x++){
            int i=y*W+x;
            if(owner[i]==owner[i+1] && owner[i]==owner[i+W]) continue;
            float start=times[i]*.28f+x*.0028f+.6f*noise(x/100.f,y/100.f);
            // A steep arrival-time gradient means a strongly stressed
            // boundary, so the crack opens faster there.
            float slope=std::abs(times[i+1]-times[i])+std::abs(times[i+W]-times[i]);
            for(int j=std::max(0,y-3);j<=std::min(H-1,y+3);j++)
            for(int k=std::max(0,x-3);k<=std::min(W-1,x+3);k++){
                float t=start+.48f*std::hypot(float(k-x),float(j-y))*(1.f+.6f*slope);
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
            // A steep front is strongly stressed, so its oxide reads brighter.
            int cl=std::clamp(i-1,0,W*H-1), cr=std::clamp(i+1,0,W*H-1);
            int cu=std::clamp(i-W,0,W*H-1), cd=std::clamp(i+W,0,W*H-1);
            float slope=std::abs(arrival[cr]-arrival[cl])+std::abs(arrival[cd]-arrival[cu]);
            a=std::min(1.f,a*(.85f+.45f*std::min(1.f,slope*2.f)));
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
