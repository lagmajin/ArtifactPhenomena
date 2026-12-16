// Exercise the host-facing API at production resolution without retaining media.
#include "layer.hpp"
#include <tbb/global_control.h>
#include <iostream>
#include <chrono>
#include <iomanip>
using namespace artifact;

int main(){
    constexpr int w=1920,h=1080,stride=w+16;
    std::vector<RGBA> target(stride*h,RGBA{-1,-1,-1,-1});
    for(auto effect:effects){
        auto start=std::chrono::steady_clock::now();
        Layer layer(effect,{w,h,60});
        double alpha=0;
        for(int frame=0;frame<300;frame++){
            layer.renderInto(frame,target.data(),target.size(),stride);
            double total=0;
            for(int y=0;y<h;y++){
                auto row=target.data()+y*stride;
                for(int x=0;x<w;x++){
                    auto p=row[x];
                    if(!(p.a>=0 && p.a<=1 && p.r>=0 && p.g>=0 && p.b>=0 &&
                         p.r<=p.a+1e-6f && p.g<=p.a+1e-6f && p.b<=p.a+1e-6f))
                        throw std::runtime_error("invalid premultiplied pixel");
                    total+=p.a;
                }
                for(int x=w;x<stride;x++)
                    if(row[x].a!=-1) throw std::runtime_error("padding overwritten");
            }
            if(frame==299) alpha=total;
        }
        if(!(alpha>0 && alpha<w*h)) throw std::runtime_error("invalid final frame");
        // A host may hand a scrubbed frame to another worker. Rebuild
        // independently on a single thread and compare the full RGBA field.
        {
            tbb::global_control limit(tbb::global_control::max_allowed_parallelism,1);
            Layer other(effect,{w,h,60});
            auto direct=other.render(299);
            for(int y=0;y<h;y++){
                for(int x=0;x<w;x++){
                    auto a=direct[y*w+x],b=target[y*stride+x];
                    if(a.r!=b.r || a.g!=b.g || a.b!=b.b || a.a!=b.a)
                        throw std::runtime_error("direct seek differs from sequential render");
                }
            }
        }
        auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::cout<<effect<<": final mean opacity "<<std::setprecision(6)<<alpha/(w*h)
                 <<", "<<elapsed<<" s"<<std::endl;
    }
}
