#pragma once
#include "phenomena.hpp"

namespace artifact {
// Air / water / air. Sum internal reflections for each polarization.
inline float filmReflectance(float cosine, float nm, float wavelength) {
    constexpr float n=1.33f;
    float t=std::sqrt(1-(1-cosine*cosine)/(n*n));
    float s=std::sin(6.2831853f*n*nm*t/wavelength);
    auto airy=[s](float amplitude){
        float r=amplitude*amplitude;
        float a=4*r*s*s;
        return a==0 ? 0.f : a/((1-r)*(1-r)+a);
    };
    return .5f*(airy((cosine-n*t)/(cosine+n*t))+
                airy((n*cosine-t)/(n*cosine+t)));
}

struct Film {
    int width, height;
    float fps=30, thicknessNm=620, drainage=.12f, exposure=6;

    std::vector<RGBA> render(int frame) const {
        if(width<1 || height<1 || width>16384 || height>16384 ||
           frame<0 || !(fps>0) || !(thicknessNm>=0) || !(drainage>=0) || !(exposure>=0))
            throw std::invalid_argument("film parameters");
        std::vector<RGBA> out(width*height);
        float time=frame/fps, radius=.44f*std::min(width,height);
        float base=thicknessNm*std::exp(-drainage*time);
        tbb::parallel_for(0,height,[&](int y){
            float v=(y+.5f-height*.5f)/radius;
            for(int x=0;x<width;++x){
                float u=(x+.5f-width*.5f)/radius;
                float r2=u*u+v*v;
                if(r2>=1) continue;
                float z=std::sqrt(1-r2);
                // Procedural drainage bands advected down the sphere.
                float flow=v-.18f*time+.09f*std::sin(5*u+3*v+time);
                float nm=base*(1+.55f*v+.09f*std::sin(11*flow)
                               +.035f*std::sin(21*flow+6*u));
                float coverage=std::min(1.f,(1-r2)*radius*.5f);
                auto channel=[&](float wavelength){
                    return coverage*(1-std::exp(-exposure*filmReflectance(z,nm,wavelength)));
                };
                float red=channel(650), green=channel(530), blue=channel(460);
                out[y*width+x]={red,green,blue,std::max({red,green,blue})};
            }
        });
        return out;
    }
};
}
