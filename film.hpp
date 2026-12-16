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

// A small foam. Two bubbles share a film: their centres drift, the film
// drains, the wall between them thins out and ruptures (the bubbles merge
// into one thicker film), and each bubble finally bursts. Everything is a
// function of time, so a frame can be rendered on its own. A single bubble
// is assumed to be spherical; the fluid equations of motion and background
// refraction are not solved.
struct Film {
    int width, height;
    float fps=30, thicknessNm=620, drainage=.12f, exposure=6;

    std::vector<RGBA> render(int frame) const {
        if(width<1 || height<1 || width>16384 || height>16384 ||
           frame<0 || !(fps>0) || !(thicknessNm>=0) || !(drainage>=0) || !(exposure>=0))
            throw std::invalid_argument("film parameters");
        struct Cell { float x,y,radius,burst,phase; };
        const Cell cells[2]={{-.10f,.04f,.80f,9.f,0.f},{.26f,-.06f,.55f,13.f,1.7f}};
        float time=frame/fps, radius=.44f*std::min(width,height);
        // The wall between the bubbles ruptures once per cycle.
        float wallAge=std::fmod(time,6.f);
        bool wallIntact=wallAge<4.f;
        std::vector<RGBA> out(width*height);
        tbb::parallel_for(0,height,[&](int y){
            float v=(y+.5f-height*.5f)/radius;
            for(int x=0;x<width;++x){
                float u=(x+.5f-width*.5f)/radius;
                float d[2];
                for(int k=0;k<2;++k)
                    d[k]=std::hypot(u-cells[k].x,v-cells[k].y)/cells[k].radius;
                int owner=-1;
                float best=2;
                for(int k=0;k<2;++k){
                    if(d[k]>=1) continue;
                    float remain=1-std::fmod(time+cells[k].phase,cells[k].burst)
                                     /cells[k].burst;
                    if(remain<=.02f) continue; // burst
                    if(d[k]<best){ best=d[k]; owner=k; }
                }
                if(owner<0) continue;
                float z=std::sqrt(std::max(0.f,1-best*best));
                // Procedural drainage bands advected down the sphere.
                float flow=v-.18f*time+.09f*std::sin(5*u+3*v+time);
                auto thickness=[&](int k){
                    float age=std::fmod(time+cells[k].phase,cells[k].burst);
                    // The rim is thinner, so it drains faster than the centre.
                    float base=thicknessNm*std::exp(-drainage*age*(1.f+.5f*best));
                    return base*(1+.55f*v+.09f*std::sin(11*flow)
                                 +.035f*std::sin(21*flow+6*u));
                };
                float nm=thickness(owner);
                if(d[0]<1 && d[1]<1){
                    // Shared wall: both films stack until the wall bursts,
                    // after which the merged bubble carries the thicker film.
                    float gap=std::abs(d[0]-d[1]);
                    if(wallIntact && gap<.05f) nm+=.5f*thickness(owner==0 ? 1 : 0);
                    if(!wallIntact) nm=std::max(thickness(0),thickness(1));
                }
                float coverage=std::min(1.f,(1-best*best)*radius*.5f);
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
