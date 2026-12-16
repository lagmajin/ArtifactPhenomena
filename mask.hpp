#pragma once
#include <fstream>
#include <string>
#include <stdexcept>
#include <vector>
#include <cctype>

namespace artifact {
// Binary PGM. Read exactly one separator after maxval, since a pixel can
// itself be whitespace or '#'.
inline std::vector<float> readMask(const std::string& path,int w,int h){
    std::ifstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("cannot open mask");
    auto token=[&](){
        std::string s;
        while(f>>std::ws && f.peek()=='#') std::getline(f,s);
        if(!(f>>s)) throw std::runtime_error("missing mask header");
        return s;
    };
    if(token()!="P5" || token()!=std::to_string(w) ||
       token()!=std::to_string(h) || token()!="255" || !std::isspace(f.get()))
        throw std::invalid_argument("expected matching P5 8-bit mask");
    std::vector<float> pixels(size_t(w)*h);
    for(auto& a:pixels){
        int value=f.get();
        if(value<0) throw std::runtime_error("short mask");
        a=value/255.f;
    }
    return pixels;
}
}
