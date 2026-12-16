#pragma once
#include <tbb/parallel_for.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace artifact {
enum class Effect { Crystal, Reaction, Ink, Phase, Mycelium, Peel, Magnet, Cavitation,
                    Leidenfrost, Sintering, Granular, Paper, Electromigration,
                    Dendrite, Buckling, Spiral, Sandpile };
struct RGBA { float r,g,b,a; };
struct Config {
    Effect effect;
    int width, height;
    unsigned seed = 42;
    int stepsPerFrame = 4;
    RGBA color = {.42f,.83f,1,1};
};

class Simulation {
    struct Cell { float u=1, v=0; };
    const Config c;
    std::vector<Cell> initial, state, next;
    std::vector<float> grain;
    int frame = 0;

    static float noise(uint32_t x) {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        return (x ^ (x >> 16)) / 4294967296.f;
    }

    void step() {
        const int w=c.width, h=c.height;
        tbb::parallel_for(0,h,[&](int y){
            for(int x=0;x<w;++x){
                int i=y*w+x;
                int l=i-(x>0), r=i+(x+1<w);
                int up=y ? -w : 0, down=y+1<h ? w : 0;
                Cell p=state[i];
                float du=0,dv=0;
                int frozen=0;
                auto visit=[&](int j){
                    Cell q=state[j];
                    du+=q.u-p.u;
                    float k=c.effect==Effect::Ink ? .04f+.16f*std::min(grain[i],grain[j]) : 1.f;
                    dv+=k*(q.v-p.v);
                    frozen+=q.v>=1;
                };
                visit(l); visit(r); visit(i+up); visit(i+down);
                switch(c.effect){
                case Effect::Reaction: {
                    // Gray-Scott, five-point Laplacian, dt = 1
                    float uvv=p.u*p.v*p.v;
                    // The feed varies with the medium instead of being uniform.
                    p.u+=.16f*du-uvv+.035f*(.6f+.8f*grain[i])*(1-p.u);
                    p.v+=.08f*dv+uvv-.097f*p.v;
                    break;
                }
                case Effect::Ink: {
                    // Mobile pigment diffuses through the paper (k is the
                    // permeability). Capillary flow replaces water lost at the
                    // drying edge and drags pigment outward from the centre of
                    // the blot, which builds a darker rim.
                    // A negative overshoot is numerical error, not pigment:
                    // treat it as deposit so the total is conserved.
                    p.v+=dv;
                    if(p.v<0){ p.u-=p.v; p.v=0; }
                    const float w2=.5f*w, h2=.5f*h;
                    float ri=(x-w2)*(x-w2)+(y-h2)*(y-h2), net=0;
                    constexpr float outward=.02f;
                    auto pull=[&](int j,int dx,int dy){
                        float rj=(x+dx-w2)*(x+dx-w2)+(y+dy-h2)*(y+dy-h2);
                        if(rj>ri) net-=outward*p.v;
                        else if(rj<ri) net+=outward*state[j].v;
                    };
                    pull(l,-(x>0),0); pull(r,x+1<w,0);
                    pull(i+up,0,-(y>0)); pull(i+down,0,y+1<h);
                    // Fibres filter pigment out of the capillary inflow, so
                    // the outer edge of the blot collects it.
                    float filtered=net>0 ? .55f*net : 0.f;
                    p.v+=net-filtered;
                    p.u+=filtered;
                    // Drying deposits pigment. Thin edges dry fastest and
                    // fibres (grain) trap the deposit.
                    // Saturated paper stops absorbing.
                    float dry=.00012f*(1.f-std::min(1.f,p.v*1.6f))
                              *(1.f-std::min(1.f,p.u*1.2f));
                    float deposit=std::min(p.v,dry*(.35f+.65f*grain[i]));
                    p.v-=deposit;
                    p.u+=deposit;
                    break;
                }
                case Effect::Crystal: {
                    // Offset hex rows. The diagonal neighbours sit sqrt(2)
                    // pixels away, so they carry half the diffusive weight of
                    // the orthogonal ones: the lattice is metric-corrected
                    // instead of treating every neighbour as equidistant.
                    // Exposed tips receive more vapour.
                    int side=y%2 ? r : l;
                    for(int j:{side+up,side+down}){
                        du+=.5f*(state[j].u-p.u);
                        frozen+=state[j].v>=1;
                    }
                    if(p.v>=1) break;
                    p.u+=.18f*du;
                    if(frozen){
                        // Already-solid tips capture vapour more readily.
                        float deposit=p.u*(.42f+.22f*grain[i])*(1.f+.5f*p.v)
                                     /(frozen==2 ? 4.f : 1.f);
                        p.u-=deposit;
                        p.v=std::min(1.f,p.v+deposit);
                        if(p.v>=1) p.u=0;
                    }
                    break;
                }
                case Effect::Phase: {
                    // u is temperature (melting point Tm), v is liquid fraction.
                    // Freezing releases latent heat that diffusion and substrate
                    // cooling remove. An exposed tip rejects heat faster and so
                    // grows faster, which makes a smooth front unstable and
                    // branches; the six-fold term matches the hex lattice.
                    // Phase change stays at the interface, so the metastable
                    // liquid ahead of the front remains liquid.
                    constexpr float Tm=.5f, half=.06f, latent=.40f, ambient=.33f;
                    int side=y%2 ? r : l;
                    visit(side+up); visit(side+down);
                    float T=p.u+du*.11f*(.6f+.9f*grain[i]);
                    T+=.025f*(ambient-T);
                    float phi=p.v;
                    int solid=0;
                    float nx=0, ny=0;
                    auto inspect=[&](int j,int dx,int dy){
                        if(state[j].v<.5f){ ++solid; nx+=dx; ny+=dy; }
                    };
                    inspect(l,-1,0); inspect(r,1,0);
                    inspect(i+up,0,-1); inspect(i+down,0,1);
                    inspect(side+up,y%2?1:-1,-1); inspect(side+down,y%2?1:-1,1);
                    bool interface=(phi>1e-4f && phi<.9999f) || (solid>0 && solid<6);
                    if(interface){
                        float aniso=solid ? 1+.35f*std::cos(6*std::atan2(ny,nx)) : 1.f;
                        float tip=std::clamp((3.f-solid)/3.f,-.7f,1.f);
                        // Gibbs-Thomson: a convex tip (few solid neighbours)
                        // melts at a lower temperature and so grows faster.
                        float gt=.06f*std::clamp((3.f-solid)/3.f,0.f,1.f);
                        float local=Tm-gt;
                        float eq=T<=local-half ? 0.f : T>=local+half ? 1.f :
                                 (T-(local-half))/(2*half);
                        float rate=.05f*(.45f+.55f*aniso)*(.55f+.95f*tip)
                                   *(.6f+.8f*grain[i]);
                        float d=std::clamp(eq-phi,-rate,rate);
                        phi+=d;
                        T-=latent*d;
                    }
                    p.u=std::clamp(T,0.f,1.f);
                    p.v=std::clamp(phi,0.f,1.f);
                    break;
                }
                case Effect::Mycelium: {
                    // u is nutrient, v is hypha. Only tips (exactly one hypha
                    // neighbour) extend, into nutrient-rich cells; a tip with
                    // several free neighbours splits, so the network branches
                    // as it consumes the nutrient.
                    int side=y%2 ? r : l;
                    visit(side+up); visit(side+down);
                    // Nutrient spreads more easily along the horizontal
                    // fibres, which orients the colony.
                    du+=.4f*((state[l].u-p.u)+(state[r].u-p.u));
                    int neighbours[6]={l,r,i+up,i+down,side+up,side+down};
                    int tips=0;
                    for(int j:neighbours) tips+=state[j].v>.05f;
                    float nutrient=std::max(0.f,p.u+du*.03f);
                    float biomass=p.v;
                    if(biomass>.05f){
                        nutrient-=.09f*std::min(1.f,biomass);
                    } else if(tips && nutrient>.15f){
                        // Isolated tips grow fastest; a seed disc still sprouts.
                        float focus=tips==1 ? 1.f : tips==2 ? .15f : .02f;
                        float grow=.22f*nutrient*focus*(.35f+.65f*grain[i]);
                        biomass=std::min(1.f,grow);
                        nutrient-=grow*.5f;
                    }
                    p.u=std::clamp(nutrient,0.f,1.f);
                    p.v=biomass;
                    break;
                }
                case Effect::Peel: {
                    // u is the film height, v is the film coverage. Bending
                    // smooths the height while adhesion sites pull the film
                    // up; the lifted edge spreads the film outward. Grain
                    // gives the adhesion map its heterogeneity.
                    float h=p.u;
                    // A lifted flap bends less stiffly than a flat film.
                    h+=.20f*(1.f-.5f*h)*du;
                    h+=.07f*p.v*(1.f-h)*(.4f+.6f*grain[i]);
                    h*=.9995f;
                    int filmNeighbours=0;
                    float neighbourHeight=0;
                    auto probe=[&](int j){
                        if(state[j].v>.5f){
                            ++filmNeighbours;
                            neighbourHeight=std::max(neighbourHeight,state[j].u);
                        }
                    };
                    probe(l); probe(r); probe(i+up); probe(i+down);
                    float coverage=p.v;
                    if(coverage<.5f && filmNeighbours && neighbourHeight>.12f)
                        coverage=std::min(1.f,(neighbourHeight-.12f)*(.6f+.8f*grain[i]));
                    p.u=std::clamp(h,0.f,1.f);
                    p.v=std::clamp(coverage,0.f,1.f);
                    break;
                }
                case Effect::Magnet: {
                    // u is the surface height, v its vertical velocity. The
                    // magnetic pressure grows with the height, gravity pulls
                    // down and surface tension smooths curvature. Between the
                    // unstable long waves and the smoothed short waves an
                    // intermediate wavelength wins, so spikes self-organise on
                    // the hex lattice.
                    int side=y%2 ? r : l;
                    visit(side+up); visit(side+down);
                    float h=p.u, vel=p.v;
                    // Grain perturbs the surface so the unstable wavelength
                    // has something to amplify.
                    // Competing spikes: growth is suppressed where the
                    // neighbourhood is already high, so peaks separate.
                    float around=.25f*(state[l].u+state[r].u+state[i+up].u+state[i+down].u);
                    float accel=.30f*h*(1.f-h)-.25f*h*around+.50f*du
                               +.04f*(grain[i]-.5f)*h;
                    vel=(vel+accel*.35f)*.965f;
                    h=std::clamp(h+vel*.35f,0.f,1.f);
                    p.u=h;
                    p.v=vel;
                    break;
                }
                case Effect::Cavitation: {
                    // u is the liquid pressure, v the bubble radius. A
                    // standing acoustic field decides where the liquid is
                    // stretched: bubbles grow in the low-pressure antinodes
                    // (surface tension resists small radii), collapse in the
                    // nodes, and pop at the maximum.
                    float target=.5f+.38f*std::sin(x*.045f)*std::cos(y*.055f);
                    float pressure=std::clamp(p.u+du*.05f+.05f*(target-p.u),0.f,1.f);
                    float radius=p.v;
                    if(radius>0.f){
                        float surface=.018f/std::max(radius,.06f);
                        float drive=(.58f-pressure)-surface;
                        radius=std::clamp(radius+.03f*drive,0.f,1.f);
                        // A bursting bubble returns a pressure pulse.
                        if(radius>=1.f){ radius=0.f; pressure=std::min(1.f,pressure+.05f); }
                    } else if(pressure<.25f && grain[i]>.45f){
                        radius=.12f;
                    }
                    p.u=pressure;
                    p.v=radius;
                    break;
                }
                case Effect::Leidenfrost: {
                    // Top view. u is the vapour film, v the droplet. The hot
                    // plate evaporates liquid under the droplet, the vapour
                    // pressure levitates and deforms it, and escapes at the
                    // rim, so the droplet wanders and oscillates instead of
                    // settling.
                    // Evaporation happens at the droplet edge, where the film
                    // meets the hot plate, not uniformly under it.
                    float film=p.u+.032f*p.v*(1.f-p.v)+.20f*du;
                    film*=.996f;
                    float net=0;
                    auto push=[&](int j){
                        float d=state[j].u-film;
                        net+=d>0 ? .04f*d*state[j].v : .04f*d*p.v;
                    };
                    push(l); push(r); push(i+up); push(i+down);
                    float drop=std::clamp(p.v+net+.01f*dv,0.f,1.f);
                    p.u=std::clamp(film,0.f,1.f);
                    p.v=drop;
                    break;
                }
                case Effect::Sintering: {
                    // Allen-Cahn ordering: u is the solid fraction. The
                    // interface energy fills small pores quickly (high
                    // curvature), coarsens large ones and rounds the compact,
                    // so the powder densifies without any external load.
                    float phi=p.u;
                    // A small condensation bias keeps the compact from
                    // evaporating while the pores still fill.
                    // The interface energy varies with the medium, so pores
                    // grow at different rates across the compact.
                    float drive=phi*(phi-.5f)*(phi-1.f)*(.6f+.8f*grain[i])
                                -.12f*phi*(1.f-phi);
                    p.u=std::clamp(phi+.15f*(.5f*du-drive),0.f,1.f);
                    p.v=0;
                    break;
                }
                case Effect::Granular: {
                    // u counts large grains, v the fine matrix. Under shaking
                    // fines percolate down through the voids and the large
                    // grains they leave behind are squeezed upward: the
                    // Brazil-nut effect. A little mixing keeps the bed fluid.
                    int down=y+1<h ? i+w : i;
                    int above=y ? i-w : i;
                    // Compacted grains leave less void.
                    float around=.25f*(state[l].u+state[r].u+state[above].u+state[down].u);
                    float voidSelf=std::max(0.f,1.f-p.u-p.v)
                                   *(1.f-.3f*std::min(1.f,around));
                    float voidBelow=y+1<h ? std::max(0.f,1.f-state[down].u-state[down].v) : 0.f;
                    float voidAbove=y ? std::max(0.f,1.f-state[above].u-state[above].v) : 0.f;
                    float fineDown=.25f*std::min(p.v,voidBelow);
                    float fineIn=.25f*std::min(state[above].v,voidSelf);
                    float riseUp=y+1<h ? .8f*std::min({fineDown,state[down].u,voidSelf}) : 0.f;
                    float riseIn=y ? .8f*std::min({.25f*std::min(state[above].v,voidSelf),
                                                  p.u,voidAbove}) : 0.f;
                    p.u=std::clamp(p.u+riseUp-riseIn+.04f*du,0.f,1.f);
                    p.v=std::clamp(p.v-fineDown+fineIn+.04f*dv,0.f,1.f);
                    break;
                }
                case Effect::Sandpile: {
                    // Abelian sandpile: a cell holding more than four grains
                    // topples one grain to each neighbour. Driven from the
                    // centre, the avalanches carve scars into the pile.
                    float g=p.u*8.f;
                    auto topple=[&](float value){
                        return std::floor(std::max(0.f,value-4.f)/4.f);
                    };
                    float received=0;
                    for(int j:{l,r,i+up,i+down}) received+=topple(state[j].u*8.f);
                    float updated=g-4.f*topple(g)+received;
                    if(x==w/2 && y==h/2) updated+=.8f;
                    p.u=std::clamp(updated/8.f,0.f,1.f);
                    p.v=0;
                    break;
                }
                case Effect::Spiral: {
                    // Excitable medium (Barkley model): a fast activator u and
                    // a slow inhibitor v. A broken wavefront cannot advance
                    // straight, so its open end curls into a rotating spiral.
                    float u=p.u, v=p.v;
                    float reaction=20.f*u*(1.f-u)*(u-(v+.02f)/.75f);
                    u=std::clamp(u+.12f*du+.015f*reaction,0.f,1.f);
                    v=std::clamp(v+.015f*(u-v),0.f,1.f);
                    p.u=u;
                    p.v=v;
                    break;
                }
                case Effect::Paper:
                case Effect::Buckling: {
                    // u is the sheet height, v its velocity. Bending resists
                    // short waves, in-plane compression destabilises long ones,
                    // so an intermediate wavelength becomes the wrinkle
                    // spacing. The biharmonic is the 13-point stencil. A thin
                    // film on a substrate uses stronger compression and an
                    // adhesion restoring force, which fragments the pattern
                    // into blisters instead of continuous wrinkles.
                    bool buckling=c.effect == Effect::Buckling;
                    float height=p.u, vel=p.v;
                    auto H=[&](int xx,int yy){
                        return state[std::clamp(yy,0,h-1)*w+
                                     std::clamp(xx,0,w-1)].u;
                    };
                    float bi=20.f*H(x,y)
                        -8.f*(H(x-1,y)+H(x+1,y)+H(x,y-1)+H(x,y+1))
                        +2.f*(H(x-1,y-1)+H(x+1,y-1)+H(x-1,y+1)+H(x+1,y+1))
                        +(H(x-2,y)+H(x+2,y)+H(x,y-2)+H(x,y+2));
                    float accel=buckling
                        ? -.20f*bi+.80f*(1.f-.5f*height)*du-.14f*vel
                           -.10f*height*grain[i]
                           +.04f*(grain[i]-.5f)
                        // A lifted region is less constrained in plane.
                        : -.16f*bi+.55f*(1.f-.5f*height)*du
                          -.10f*vel+.03f*(grain[i]-.5f);
                    vel+=accel*.5f;
                    height=std::clamp(height+vel*.5f,0.f,1.f);
                    p.u=height;
                    p.v=vel;
                    break;
                }
                case Effect::Electromigration: {
                    // u is the electric potential, v the material density.
                    // The potential relaxes to Laplace's equation with the
                    // wire ends fixed, so current concentrates where the
                    // material is dense. The electron wind carries atoms
                    // along the current: voids open where material leaves
                    // and hillocks grow where it piles up.
                    float phi=p.u, density=p.v;
                    if(x==0) phi=1.f;
                    else if(x+1==w) phi=0.f;
                    else {
                        int up=y ? -w : 0, down=y+1<h ? w : 0;
                        float target=.25f*(state[i-1].u+state[i+1].u+
                                            state[i+up].u+state[i+down].u);
                        phi+=1.6f*(target-phi);
                    }
                    auto conducted=[&](int j){
                        return .5f*(density+state[j].v)
                              *(.6f+.8f*.5f*(grain[i]+grain[j]));
                    };
                    auto flux=[&](int j){
                        float avg=.5f*(density+state[j].v);
                        float current=-conducted(j)*(state[j].u-phi);
                        // Dense material carries more current, so its
                        // electron wind is stronger.
                        return -2.f*current*avg*(1.f+.5f*avg);
                    };
                    float fr=x+1<w ? flux(i+1) : 0.f;
                    float fl=x>0 ? flux(i-1) : 0.f;
                    float fd=y+1<h ? flux(i+w) : 0.f;
                    float fu=y>0 ? flux(i-w) : 0.f;
                    p.u=phi;
                    p.v=std::clamp(density+fl-fr+fu-fd+.08f*dv,0.f,1.f);
                    break;
                }
                case Effect::Dendrite: {
                    // u is temperature, v the solid fraction. Growth is
                    // confined to the interface and strongly four-fold
                    // anisotropic, so a tip outruns its neighbours, splits
                    // and sheds side branches while latent heat slows it.
                    constexpr float Tm=.5f, half=.05f, latent=.50f, ambient=.30f;
                    float T=p.u+du*.12f*(.7f+.6f*grain[i]);
                    T+=.015f*(ambient-T);
                    float phi=p.v;
                    int solid=0;
                    float nx=0, ny=0;
                    auto inspect=[&](int j,int dx,int dy){
                        if(state[j].v<.5f){ ++solid; nx+=dx; ny+=dy; }
                    };
                    inspect(l,-1,0); inspect(r,1,0);
                    inspect(i+up,0,-1); inspect(i+down,0,1);
                    bool interface=(phi>1e-4f && phi<.9999f) || (solid>0 && solid<4);
                    if(interface){
                        float aniso=solid ? 1.f+.55f*std::cos(4*std::atan2(ny,nx)) : 1.f;
                        float tip=std::clamp((2.f-solid)/2.f,-.5f,1.f);
                        float eq=T<=Tm-half ? 0.f : T>=Tm+half ? 1.f :
                                 (T-(Tm-half))/(2*half);
                        // Solidifying interfaces keep growing more readily.
                        float rate=.05f*aniso*(.55f+.9f*tip)*(.6f+.8f*grain[i])
                                   *(1.f+.5f*phi);
                        float d=std::clamp(eq-phi,-rate,rate);
                        phi+=d;
                        T-=latent*d;
                    }
                    p.u=std::clamp(T,0.f,1.f);
                    p.v=std::clamp(phi,0.f,1.f);
                    break;
                }
                }
                next[i]=p;
            }
        });
        state.swap(next);
    }
public:
    // Optional row-major alpha mask sets the initial nuclei.
    explicit Simulation(Config config, const std::vector<float>& mask={}):c(config){
        if(c.width<1 || c.height<1 || c.width>16384 || c.height>16384 || c.stepsPerFrame<1)
            throw std::invalid_argument("invalid dimensions or steps");
        int n=c.width*c.height;
        if(!mask.empty() && mask.size()!=size_t(n)) throw std::invalid_argument("mask size");
        initial.resize(n);
        grain.resize(n);
        for(int i=0;i<n;++i){
            int x=i%c.width, y=i/c.width;
            grain[i]=noise(i+c.seed);
            if(c.effect==Effect::Phase || c.effect==Effect::Dendrite){
                // Smooth heterogeneity so the front grows lobes, not white noise.
                float s1=float((c.seed%628u))/100.f, s2=float((c.seed/7u%628u))/100.f;
                grain[i]=std::clamp(.5f+.26f*std::sin(x*.021f+s1)*std::cos(y*.019f+s2)
                                    +.18f*std::sin((x*.8f+y)*.043f+s1*1.7f)
                                    +.12f*std::sin(y*.11f-x*.05f+s2)
                                    +.10f*std::sin(x*.33f+s1*3.f)*std::sin(y*.29f+s2*2.f),0.f,1.f);
            }
            int dx=x-c.width/2, dy=y-c.height/2;
            int radius=c.effect==Effect::Crystal ? 0 :
                       c.effect==Effect::Ink ? std::clamp(std::min(c.width,c.height)/20,4,96) :
                       c.effect==Effect::Mycelium ? std::clamp(std::min(c.width,c.height)/30,3,64) :
                       c.effect==Effect::Peel ? std::clamp(std::min(c.width,c.height)/24,3,64) :
                       c.effect==Effect::Magnet ? std::clamp(std::min(c.width,c.height)/16,4,128) :
                       c.effect==Effect::Cavitation ? std::clamp(std::min(c.width,c.height)/24,3,64) :
                       c.effect==Effect::Leidenfrost ? std::clamp(std::min(c.width,c.height)/18,4,96) :
                       c.effect==Effect::Sintering ? std::clamp(std::min(c.width,c.height)/24,3,64) :
                       c.effect==Effect::Dendrite ? 2 :
                       c.effect==Effect::Paper ? std::clamp(std::min(c.width,c.height)/6,6,160) :
                       c.effect==Effect::Buckling ? std::clamp(std::min(c.width,c.height)/5,6,180) :
                       c.effect==Effect::Phase ? std::clamp(std::min(c.width,c.height)/24,3,48) : 9;
            bool spot=dx*dx+dy*dy<=radius*radius;
            if(c.effect==Effect::Phase){
                float ang=std::atan2(float(dy),float(dx));
                float rr=radius*(1+.18f*std::sin(3*ang+float(c.seed))+.10f*std::sin(8*ang));
                spot=dx*dx+dy*dy<=rr*rr;
            }
            if(c.effect==Effect::Spiral && mask.empty() && dy<0) spot=false;
            if(c.effect==Effect::Reaction){
                unsigned id=(y/24)*1024+x/24+c.seed;
                int sx=x%24-5-int(14*noise(id+1000000));
                int sy=y%24-5-int(14*noise(id+2000000));
                spot |= noise(id)<.55f && sx*sx+sy*sy<25;
            }
            float a=mask.empty() ? float(spot) : std::clamp(mask[i],0.f,1.f);
            if(c.effect==Effect::Crystal) a=float(a>=.5f);
            if(c.effect==Effect::Phase || c.effect==Effect::Dendrite){
                // a is the initial solid fraction: cold solid in supercooled liquid.
                float T=(c.effect==Effect::Dendrite ? .30f : .36f)-.09f*a
                        +(grain[i]-.5f)*.05f;
                initial[i]={std::clamp(T,0.f,1.f),1-a};
            } else if(c.effect==Effect::Ink){
                // u starts empty: all pigment is mobile until it dries.
                initial[i]={0,a};
            } else if(c.effect==Effect::Mycelium){
                // Full nutrient field with a hypha seed.
                initial[i]={1,a};
            } else if(c.effect==Effect::Peel){
                // A flat film patch; the height builds as it peels.
                initial[i]={0,a};
            } else if(c.effect==Effect::Magnet){
                // Raised pool with no initial velocity.
                initial[i]={a,0};
            } else if(c.effect==Effect::Cavitation){
                // Standing acoustic pressure field with a vapour seed.
                initial[i]={.5f+.38f*std::sin(x*.045f)*std::cos(y*.055f),a};
            } else if(c.effect==Effect::Leidenfrost){
                // A droplet on a dry hot plate: the film builds from zero.
                initial[i]={0,a};
            } else if(c.effect==Effect::Electromigration){
                // A metal pad under a field applied across the frame.
                initial[i]={1.f-float(x)/float(std::max(1,c.width-1)),a};
            } else if(c.effect==Effect::Spiral || c.effect==Effect::Sandpile){
                // u is the activator (or the pile height); v starts empty.
                initial[i]={a,0};
            } else if(c.effect==Effect::Paper || c.effect==Effect::Buckling){
                // A flat sheet patch with a little initial relief.
                initial[i]={a,0};
            } else if(c.effect==Effect::Granular){
                // Large grains in a loosely packed fine bed.
                initial[i]={a,.6f*(1-a)};
            } else if(c.effect==Effect::Sintering){
                // Porous powder compact: solid disc with a pore lattice.
                float solid=a;
                if(mask.empty() && a>0){
                    float period=std::max(4.f,radius*.9f);
                    float px=std::fmod(x,period)-period*.5f;
                    float py=std::fmod(y,period)-period*.5f;
                    if(px*px+py*py<period*period*.078f) solid=0;
                }
                initial[i]={solid,0};
            } else initial[i]={1-a,a};
        }
        state=next=initial;
    }

    void seek(int target){
        if(target<0) throw std::invalid_argument("negative frame");
        if(target<frame){ state=initial; frame=0; }
        while(frame<target){
            for(int s=0;s<c.stepsPerFrame;++s) step();
            ++frame;
        }
    }

    std::vector<RGBA> render(int target){
        seek(target);
        return shade(c.color);
    }

    // Writes into a host buffer with its own row stride, so a caller that
    // already owns the destination does not need a full-frame temporary.
    // The unit of stride is RGBA pixels, not bytes.
    void shadeInto(RGBA* dst,size_t stride,bool straight,RGBA color) const {
        if(!dst || stride<size_t(c.width)) throw std::invalid_argument("invalid shade buffer");
        tbb::parallel_for(0,c.height,[&](int y){
            for(int x=0;x<c.width;++x){
                size_t i=size_t(y)*c.width+x;
                float v=state[i].v;
                if(c.effect==Effect::Ink) v=1-std::exp(-6*(v+1.1f*state[i].u));
                if(c.effect==Effect::Reaction) v*=2.6f;
                if(c.effect==Effect::Mycelium) v=std::min(1.f,v*1.35f);
                if(c.effect==Effect::Peel) v=std::clamp(v*(.82f+.18f*state[i].u),0.f,1.f);
                if(c.effect==Effect::Magnet) v=std::clamp(state[i].u*1.4f,0.f,1.f);
                if(c.effect==Effect::Sintering) v=std::clamp(state[i].u,0.f,1.f);
                if(c.effect==Effect::Granular) v=std::clamp(state[i].u,0.f,1.f);
                if(c.effect==Effect::Spiral) v=std::clamp(state[i].u,0.f,1.f);
                if(c.effect==Effect::Sandpile) v=std::clamp(state[i].u,0.f,1.f);
                if(c.effect==Effect::Paper || c.effect==Effect::Buckling)
                    v=std::clamp(state[i].u,0.f,1.f);
                if(c.effect==Effect::Electromigration) v=std::clamp(state[i].v,0.f,1.f);
                if(c.effect==Effect::Leidenfrost)
                    v=std::clamp(v+.60f*state[i].u*(1.f-v),0.f,1.f);
                float cold=0;
                if(c.effect==Effect::Phase || c.effect==Effect::Dendrite){
                    // Solid fraction. Freshly frozen ice near Tm is translucent;
                    // older solid that cooled toward the ambient is opaque. A
                    // fine frost speckle keeps flat interiors from looking empty.
                    cold=std::clamp((.5f-state[i].u)*3.2f,0.f,1.f);
                    float frost=.82f+.18f*grain[i];
                    v=(1-v)*std::clamp(.40f+cold*1.05f,.40f,1.f)*frost;
                }
                float a=std::clamp(v*color.a,0.f,1.f);
                RGBA p{a*color.r,a*color.g,a*color.b,a};
                if(straight && p.a>0) p={p.r/p.a,p.g/p.a,p.b/p.a,p.a};
                dst[y*stride+x]=p;
            }
        });
    }
    void shadeInto(RGBA* dst,size_t stride,bool straight) const {
        shadeInto(dst,stride,straight,c.color);
    }

    std::vector<RGBA> shade(RGBA color) const {
        std::vector<RGBA> pixels(state.size());
        shadeInto(pixels.data(),c.width,false,color);
        return pixels;
    }
};
}
