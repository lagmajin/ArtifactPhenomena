#pragma once
#include "surface.hpp"
#include "coffee.hpp"
#include "coil.hpp"
#include "film.hpp"
#include "growth.hpp"
#include "liesegang.hpp"
#include "ferro3d.hpp"
#include "leidenfrost3d.hpp"
#include "cavitation3d.hpp"
#include "granular3d.hpp"
#include "peel3d.hpp"
#include "sinter3d.hpp"
#include "dendrite3d.hpp"
#include "paper3d.hpp"
#include "buckling3d.hpp"
#include "mycelium3d.hpp"
#include "electromigration3d.hpp"
#include "granular_dem.hpp"
#include "buckling_mesh.hpp"
#include "peel_sim.hpp"
#include "cavitation_rp.hpp"
#include "leidenfrost_sim.hpp"
#include "electromigration_sim.hpp"
#include "magnet_dem.hpp"
#include "mycelium_hist.hpp"
#include "dendrite_hist.hpp"
#include "sinter_hist.hpp"
#include "ink_hist.hpp"
#include <optional>
#include <string_view>

namespace artifact {
// One instance per layer. Call render sequentially. Frame numbers begin at 0.
struct LayerSettings {
    int width,height;
    double fps=30;
    unsigned seed=42;
    int stepsPerFrame=4;
};
inline constexpr std::string_view effects[]={
    "crystal","reaction","ink","film","arc","cracks","rust","coil","coffee","surface","phase","mycelium","peel","magnet","cavitation","leidenfrost","sinter","granular","paper","electromigration","dendrite","buckling","spiral","sandpile","liesegang","ferro3d","leidenfrost3d","cavitation3d","granular3d","peel3d","sinter3d","paper3d","dendrite3d","buckling3d","mycelium3d","electromigration3d","granulardem","bucklingmesh","peelsim","cavitationrp","leidenfrostsim","electromigrationsim","magnetdem","myceliumhist","dendritehist","sinterhist","inkhist"
};
enum class Alpha { Premultiplied, Straight };

class Layer {
    enum class Model { Grid, Surface, Growth, Film, Coil, Coffee, Liesegang, Ferro3D, Leidenfrost3D, Cavitation3D, Granular3D, Peel3D, Sinter3D, Paper3D, Dendrite3D, Buckling3D, Mycelium3D, Electromigration3D, GranularDEM, BucklingMesh, PeelSim, CavitationRP, LeidenfrostSim, ElectromigrationSim, MagnetDEM, MyceliumHist, DendriteHist, SinterHist, InkHist };
    Model model;
    const LayerSettings c;
    std::optional<Simulation> grid;
    std::optional<Surface> surface;
    std::optional<Growth> growth;
public:
    Layer(std::string_view name,LayerSettings settings,const std::vector<float>& mask={}):c(settings){
        if(c.width<1 || c.width>16384 || c.height<1 || c.height>16384 ||
           !(c.fps>0 && c.fps<=10000) || c.stepsPerFrame<1)
            throw std::invalid_argument("invalid layer settings");
        if(name=="crystal" || name=="ink" || name=="reaction" || name=="phase" ||
           name=="mycelium" || name=="peel" || name=="magnet" || name=="cavitation" ||
           name=="leidenfrost" || name=="sinter" || name=="granular" ||
           name=="paper" || name=="electromigration" || name=="dendrite" ||
           name=="buckling" || name=="spiral" || name=="sandpile"){
            model=Model::Grid;
            auto effect=name=="crystal" ? Effect::Crystal :
                        name=="ink" ? Effect::Ink :
                        name=="phase" ? Effect::Phase :
                        name=="mycelium" ? Effect::Mycelium :
                        name=="peel" ? Effect::Peel :
                        name=="magnet" ? Effect::Magnet :
                        name=="leidenfrost" ? Effect::Leidenfrost :
                        name=="sinter" ? Effect::Sintering :
                        name=="granular" ? Effect::Granular :
                        name=="paper" ? Effect::Paper :
                        name=="electromigration" ? Effect::Electromigration :
                        name=="dendrite" ? Effect::Dendrite :
                        name=="buckling" ? Effect::Buckling :
                        name=="spiral" ? Effect::Spiral :
                        name=="sandpile" ? Effect::Sandpile :
                        name=="cavitation" ? Effect::Cavitation : Effect::Reaction;
            grid.emplace(Config{effect,c.width,c.height,c.seed,c.stepsPerFrame},mask);
            return;
        }
        if(!mask.empty()) throw std::invalid_argument("mask requires a grid effect");
        if(name=="arc" || name=="rust" || name=="cracks"){
            model=Model::Growth;
            auto kind=name=="arc" ? Growth::Kind::Arc :
                      name=="rust" ? Growth::Kind::Rust : Growth::Kind::Cracks;
            growth.emplace(kind,c.seed);
        } else if(name=="surface"){
            model=Model::Surface;
            surface.emplace(c.width,c.height,c.seed,c.stepsPerFrame);
        } else if(name=="film") model=Model::Film;
        else if(name=="coil") model=Model::Coil;
        else if(name=="coffee") model=Model::Coffee;
        else if(name=="liesegang") model=Model::Liesegang;
        else if(name=="ferro3d") model=Model::Ferro3D;
        else if(name=="leidenfrost3d") model=Model::Leidenfrost3D;
        else if(name=="cavitation3d") model=Model::Cavitation3D;
        else if(name=="granular3d") model=Model::Granular3D;
        else if(name=="peel3d") model=Model::Peel3D;
        else if(name=="sinter3d") model=Model::Sinter3D;
        else if(name=="dendrite3d") model=Model::Dendrite3D;
        else if(name=="paper3d") model=Model::Paper3D;
        else if(name=="buckling3d") model=Model::Buckling3D;
        else if(name=="mycelium3d") model=Model::Mycelium3D;
        else if(name=="electromigration3d") model=Model::Electromigration3D;
        else if(name=="granulardem") model=Model::GranularDEM;
        else if(name=="bucklingmesh") model=Model::BucklingMesh;
        else if(name=="peelsim") model=Model::PeelSim;
        else if(name=="cavitationrp") model=Model::CavitationRP;
        else if(name=="leidenfrostsim") model=Model::LeidenfrostSim;
        else if(name=="electromigrationsim") model=Model::ElectromigrationSim;
        else if(name=="magnetdem") model=Model::MagnetDEM;
        else if(name=="myceliumhist") model=Model::MyceliumHist;
        else if(name=="dendritehist") model=Model::DendriteHist;
        else if(name=="sinterhist") model=Model::SinterHist;
        else if(name=="inkhist") model=Model::InkHist;
        else throw std::invalid_argument("unknown effect");
    }

    std::vector<RGBA> render(int frame){
        if(frame<0) throw std::invalid_argument("negative frame");
        float seconds=float(frame)/float(c.fps);
        switch(model){
        case Model::Grid: return grid->render(frame);
        case Model::Surface: return surface->render(frame);
        case Model::Growth: return growth->render(c.width,c.height,seconds);
        case Model::Film: return Film{c.width,c.height,float(c.fps)}.render(frame);
        case Model::Coil: return Coil{}.render(c.width,c.height,seconds);
        case Model::Coffee: return Coffee{}.render(c.width,c.height,seconds);
        case Model::Liesegang: return Liesegang{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Ferro3D: return Ferro3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Leidenfrost3D: return Leidenfrost3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Cavitation3D: return Cavitation3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Granular3D: return Granular3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Peel3D: return Peel3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Sinter3D: return Sinter3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Dendrite3D: return Dendrite3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Paper3D: return Paper3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Buckling3D: return Buckling3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Mycelium3D: return Mycelium3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::Electromigration3D: return Electromigration3D{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::GranularDEM: return GranularDEM{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::BucklingMesh: return BucklingMesh{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::PeelSim: return PeelSim{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::CavitationRP: return CavitationRP{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::LeidenfrostSim: return LeidenfrostSim{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::ElectromigrationSim: return ElectromigrationSim{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::MagnetDEM: return MagnetDEM{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::MyceliumHist: return MyceliumHist{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::DendriteHist: return DendriteHist{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::SinterHist: return SinterHist{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        case Model::InkHist: return InkHist{c.width,c.height,c.seed,float(c.fps)}.render(frame);
        }
        throw std::logic_error("invalid layer model");
    }

    // Destination size and stride are measured in RGBA pixels, not bytes.
    void renderInto(int frame,RGBA* dst,size_t capacity,size_t stride,
                    Alpha mode=Alpha::Premultiplied){
        size_t w=c.width,h=c.height;
        if(!dst || stride<w || capacity<w || (capacity-w)/stride<h-1)
            throw std::invalid_argument("invalid output buffer");
        if(frame<0) throw std::invalid_argument("negative frame");
        if(model==Model::Grid){
            // Shade straight into the host buffer; no full-frame temporary.
            grid->seek(frame);
            grid->shadeInto(dst,stride,mode==Alpha::Straight);
            return;
        }
        auto pixels=render(frame);
        for(size_t y=0;y<h;y++){
            auto src=pixels.data()+y*w;
            auto row=dst+y*stride;
            if(mode==Alpha::Premultiplied) std::copy_n(src,w,row);
            else for(size_t x=0;x<w;x++){
                auto p=src[x];
                row[x]=p.a>0 ? RGBA{p.r/p.a,p.g/p.a,p.b/p.a,p.a} : RGBA{};
            }
        }
    }
};
}
