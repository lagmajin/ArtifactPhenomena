#include "layer.hpp"
#include "mask.hpp"
#include <iostream>
#include <charconv>
#include <string>
#include <climits>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
using namespace artifact;

int number(std::string s){
    int value;
    auto end=s.data()+s.size();
    auto result=std::from_chars(s.data(),end,value);
    if(result.ec!=std::errc{} || result.ptr!=end || value<0)
        throw std::invalid_argument("expected nonnegative integer");
    return value;
}

int main(int argc,char** argv) try {
#ifdef _WIN32
    // PAM is a binary stream: no newline translation on stdout.
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    if(argc!=3 && argc!=7 && argc!=8){
        std::cerr<<"usage: render crystal|reaction|ink|film|arc|cracks|rust|coil|coffee|surface|phase|mycelium|peel|magnet|cavitation|leidenfrost|sinter|granular|paper|electromigration|dendrite|buckling|spiral|sandpile|liesegang|ferro3d|leidenfrost3d|cavitation3d|granular3d|peel3d|sinter3d|paper3d|dendrite3d|buckling3d|mycelium3d|electromigration3d|granulardem|bucklingmesh|peelsim|cavitationrp|leidenfrostsim|electromigrationsim|magnetdem|dendritehist|myceliumhist|sinterhist|inkhist FRAME [COUNT WIDTH HEIGHT FPS [MASK.pgm]]\n";
        return 1;
    }
    std::string name=argv[1];
    int first=number(argv[2]), count=1,w=480,h=270,fps=30;
    if(argc>=7){
        count=number(argv[3]); w=number(argv[4]); h=number(argv[5]); fps=number(argv[6]);
    }
    if(!count || !w || !h || !fps || count-1>INT_MAX-first || w>16384 || h>16384)
        throw std::invalid_argument("invalid sequence");
    std::vector<float> mask;
    if(argc==8) mask=readMask(argv[7],w,h);
    Layer layer(name,{w,h,double(fps)},mask);
    std::vector<unsigned char> buffer(w*h*4);
    for(int f=0;f<count;f++){
        int frame=first+f;
        auto pixels=layer.render(frame);
        size_t index=0;
        for(auto p:pixels){
            for(float v:{p.r,p.g,p.b})
                buffer[index++]=std::lround(255*std::clamp(p.a>0?v/p.a:0.f,0.f,1.f));
            buffer[index++]=std::lround(255*std::clamp(p.a,0.f,1.f));
        }
        std::cout<<"P7\nWIDTH "<<w<<"\nHEIGHT "<<h<<"\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
        std::cout.write(reinterpret_cast<char*>(buffer.data()),buffer.size());
        if(!std::cout) return 1;
    }
    return !std::cout.flush();
} catch(const std::exception& e){
    std::cerr<<e.what()<<'\n';
    return 1;
}
