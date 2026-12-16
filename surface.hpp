#pragma once
#include "phenomena.hpp"
#include <array>

namespace artifact {
// A depth-averaged surface layer. Surfactant lowers local tension.
// Velocity is stored on the right and lower faces of each cell.
class Surface {
    struct Mass {
        float soap, cyan, gold;
        Mass operator+(Mass b) const {
            return {soap+b.soap,cyan+b.cyan,gold+b.gold};
        }
        Mass operator-(Mass b) const {
            return {soap-b.soap,cyan-b.cyan,gold-b.gold};
        }
        Mass operator*(float f) const {
            return {soap*f,cyan*f,gold*f};
        }
    };
    struct Face { float u,v; };
    const int width,height,steps;
    const float strength;
    std::vector<Mass> initial,state,next;
    std::vector<Face> velocity;
    std::vector<float> depth,divergence,pressure,pressureNext;
    int frame=0;

    static float random(unsigned i){
        i^=i>>16; i*=0x7feb352d; i^=i>>15; i*=0x846ca68b; i^=i>>16;
        return (i>>8)/16777216.f;
    }
    void reset(){
        state=initial;
        std::fill(velocity.begin(),velocity.end(),Face{});
        std::fill(depth.begin(),depth.end(),1.f);
        frame=0;
    }
    void step(){
        // Damped response to the tension difference. Clamp face Courant
        // number to 0.22: four outgoing faces plus diffusion cost < 1.
        // A thinner film responds more strongly to the tension difference.
        auto accelerate=[&](float old,float delta,float response){
            return std::clamp(.955f*old+response*delta,-.22f,.22f);
        };
        tbb::parallel_for(0,height,[&](int y){
            for(int x=0;x<width;x++){
                int i=y*width+x;
                auto& f=velocity[i];
                float s=state[i].soap;
                float response=strength*(1.5f-.5f*std::min(1.f,depth[i]));
                if(x+1<width) f.u=accelerate(f.u,s-state[i+1].soap,response);
                if(y+1<height) f.v=accelerate(f.v,s-state[i+width].soap,response);
            }
        });
        // Liquid depth follows the convergent tension-driven flow, then a
        // Jacobi pressure projection removes the divergent part, so the
        // advecting velocity is divergence-free (the return flow closes it).
        tbb::parallel_for(0,height,[&](int y){
            for(int x=0;x<width;x++){
                int i=y*width+x;
                float div=(x+1<width ? velocity[i].u : 0.f)-(x>0 ? velocity[i-1].u : 0.f)
                         +(y+1<height ? velocity[i].v : 0.f)-(y>0 ? velocity[i-width].v : 0.f);
                divergence[i]=div;
                depth[i]=std::max(0.f,depth[i]-.5f*div);
            }
        });
        std::fill(pressure.begin(),pressure.end(),0.f);
        for(int it=0;it<12;it++){
            tbb::parallel_for(0,height,[&](int y){
                for(int x=0;x<width;x++){
                    int i=y*width+x;
                    float sum=0;
                    int n=0;
                    if(x>0){ sum+=pressure[i-1]; ++n; }
                    if(x+1<width){ sum+=pressure[i+1]; ++n; }
                    if(y>0){ sum+=pressure[i-width]; ++n; }
                    if(y+1<height){ sum+=pressure[i+width]; ++n; }
                    pressureNext[i]=n ? (sum-divergence[i])/n : 0.f;
                }
            });
            pressure.swap(pressureNext);
        }
        tbb::parallel_for(0,height,[&](int y){
            for(int x=0;x<width;x++){
                int i=y*width+x;
                if(x+1<width)
                    velocity[i].u=std::clamp(velocity[i].u-(pressure[i+1]-pressure[i]),-.22f,.22f);
                if(y+1<height)
                    velocity[i].v=std::clamp(velocity[i].v-(pressure[i+width]-pressure[i]),-.22f,.22f);
            }
        });
        // Equal and opposite transfers on internal faces. No flow at walls.
        auto flux=[](Mass a,Mass b,float v){
            return (v>=0 ? a : b)*v + (a-b)*.012f;
        };
        tbb::parallel_for(0,height,[&](int y){
            for(int x=0;x<width;x++){
                int i=y*width+x;
                auto m=state[i], updated=m;
                if(x>0) updated=updated+flux(state[i-1],m,velocity[i-1].u);
                if(x+1<width) updated=updated-flux(m,state[i+1],velocity[i].u);
                if(y>0) updated=updated+flux(state[i-width],m,velocity[i-width].v);
                if(y+1<height) updated=updated-flux(m,state[i+width],velocity[i].v);
                next[i]=updated;
            }
        });
        next.swap(state);
    }
public:
    Surface(int w,int h,unsigned seed=42,int substeps=4,float response=.46f):
        width(w),height(h),steps(substeps),strength(response){
        if(w<1 || h<1 || w>16384 || h>16384 || substeps<1 ||
           !(response>=0 && response<=2))
            throw std::invalid_argument("surface parameters");
        initial.resize(w*h);
        velocity.resize(w*h);
        next.resize(w*h);
        depth.resize(w*h);
        divergence.resize(w*h);
        pressure.resize(w*h);
        pressureNext.resize(w*h);
        // Stratified droplets with a mottled distribution of two passive dyes.
        int spacing=std::clamp(std::min(w,h)/4,12,180);
        tbb::parallel_for(0,h,[&](int y){
            for(int x=0;x<w;x++){
                int i=y*w+x;
                float a=.5f+.25f*std::sin(x*.14f+y*.067f+2*std::sin(y*.092f))
                          +.24f*std::cos(y*.12f-x*.08f);
                float dye=.10f+.17f*random(seed+i);
                initial[i]={0,dye*a,dye*(1-a)};
                for(int j=y/spacing-1;j<=y/spacing+1;j++)
                for(int k=x/spacing-1;k<=x/spacing+1;k++){
                    unsigned id=seed+7u*(k+4099u*j);
                    float dx=(x+.5f)/spacing-(k+.15f+.7f*random(id));
                    float dy=(y+.5f)/spacing-(j+.15f+.7f*random(id+1));
                    float d2=dx*dx+dy*dy;
                    if(d2>.24f) continue;
                    float concentration=std::exp(-d2*(24+48*random(id+2)));
                    initial[i].soap+=concentration*(.4f+random(id+3));
                }
            }
        });
        reset();
    }

    void seek(int target){
        if(target<0) throw std::invalid_argument("negative frame");
        if(target<frame) reset();
        while(frame<target){
            for(int n=0;n<steps;n++) step();
            ++frame;
        }
    }
    std::array<double,3> totals() const {
        std::array<double,3> sum{};
        for(auto m:state){
            sum[0]+=m.soap; sum[1]+=m.cyan; sum[2]+=m.gold;
        }
        return sum;
    }
    std::vector<RGBA> shade() const {
        std::vector<RGBA> result(state.size());
        tbb::parallel_for(0,height,[&](int y){
            for(int x=0;x<width;++x){
                int i=y*width+x;
                auto m=state[i];
                float sum=m.cyan+m.gold;
                float t=sum>0 ? m.cyan/sum : 0;
                float a=1-std::exp(-1.8f*sum);
                // Thicker liquid reads as denser colour.
                a=std::clamp(a*(.75f+.25f*depth[i]),0.f,1.f);
                result[i]={a*(1-.95f*t),a*(.52f+.34f*t),a*(.12f+.86f*t),a};
            }
        });
        return result;
    }
    std::vector<RGBA> render(int target){
        seek(target);
        return shade();
    }
};
}
