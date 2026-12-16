#pragma once
#include "phenomena.hpp"
#include <array>

namespace artifact {
// Radial finite volumes in a pinned droplet. Each bin stores pigment mass.
struct Coffee {
    static constexpr int bins=160;
    using Profile=std::array<double,bins>;
    float drySeconds=4.5f;
    // Normalized outline radius: the contact line stays pinned for most of
    // the drying and recedes at the end.
    static double outlineAt(double s){
        double recede=s>.6 ? (s-.6)/.4 : 0.;
        return 1.-.40*recede;
    }
    Profile pigment(float seconds) const {
        if(!(drySeconds>0) || !std::isfinite(drySeconds) || seconds<0 || !std::isfinite(seconds))
            throw std::invalid_argument("coffee time");
        Profile mobile{},fixed{};
        // r^2 is the normalized area. Integrate a parabolic cap.
        auto mass=[](double area){ return area*(2-area); };
        for(int i=0;i<bins;i++){
            double a=double(i)/bins,b=double(i+1)/bins;
            mobile[i]=mass(b*b)-mass(a*a);
        }
        constexpr int steps=bins*4;
        double progress=std::min(1.f,seconds/drySeconds)*steps;
        for(int n=0;n<progress;n++){
            double dt=std::min(1.,progress-n);
            // The outline recedes as the droplet dries; bins it has passed
            // are cut off from transport and their pigment is deposited.
            double edge=outlineAt(double(n)/steps);
            // Descending order prevents re-transporting incoming mass.
            for(int i=bins-1;i>=0;i--){
                double r=(i+1.)/bins;
                if(r>edge){ fixed[i]+=mobile[i]; mobile[i]=0; continue; }
                double settle=mobile[i]*dt*(.00055+.3*std::pow(r,48));
                fixed[i]+=settle;
                mobile[i]-=settle;
                if(i+1<bins){
                    double transfer=mobile[i]*dt*.62*r;
                    mobile[i]-=transfer;
                    mobile[i+1]+=transfer;
                }
                // Capillary backflow replaces the liquid lost at the rim, so
                // pigment circulates instead of only moving outward.
                if(i>0 && r>.5){
                    double back=mobile[i]*dt*.5*(r-.5);
                    mobile[i]-=back;
                    mobile[i-1]+=back;
                }
            }
        }
        for(int i=0;i<bins;i++) fixed[i]+=mobile[i];
        return fixed;
    }

    std::vector<RGBA> render(int w,int h,float seconds) const {
        if(w<1 || h<1 || w>16384 || h>16384) throw std::invalid_argument("coffee resolution");
        auto p=pigment(seconds);
        float dry=std::min(1.f,seconds/drySeconds);
        for(int i=0;i<bins;i++) p[i]*=bins*bins/(2.*i+1);
        std::vector<RGBA> out(w*h);
        // The outline follows the same recession as the transport.
        float radius=.4f*std::min(w,h)*float(outlineAt(dry));
        tbb::parallel_for(0,h,[&](int y){
            for(int x=0;x<w;x++){
                float u=(x+.5f-w*.5f)/radius,v=(y+.5f-h*.5f)/radius;
                float theta=std::atan2(v,u);
                float r=std::sqrt(u*u+v*v)/(1+.024f*std::sin(5*theta)+.009f*std::sin(13*theta));
                if(r>=1) continue;
                float index=std::max(0.f,r*bins-.5f);
                int i=int(index);
                float density=p[i]+(p[std::min(i+1,bins-1)]-p[i])*(index-i);
                float a=(1-std::exp(-.58f*density-.17f*(1-dry)))*
                        std::min(1.f,(1-r)*radius);
                out[y*w+x]={.36f*a,.145f*a,.052f*a,a};
            }
        });
        return out;
    }
};
}
