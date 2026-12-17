#include "layer.hpp"
#include <cassert>
#include <iostream>
using namespace artifact;
void testGrowth(Growth::Kind kind){
    Growth growth(kind);
    auto start=growth.render(480,270,0);
    auto end=growth.render(480,270,4);
    auto middle=growth.render(480,270,1);
    auto replay=growth.render(480,270,4);
    int changed=0, visible=0, transparent=0;
    for(size_t i=0;i<end.size();i++){
        auto a=end[i], b=replay[i];
        assert(start[i].a==0);
        assert(a.r==b.r && a.g==b.g && a.b==b.b && a.a==b.a);
        assert(a.a>=0 && a.a<=1);
        for(float v:{a.r,a.g,a.b}) assert(v>=0 && v<=a.a);
        changed+=std::abs(a.a-middle[i].a)>.01f;
        visible+=a.a>.05f;
        transparent+=middle[i].a==0;
    }
    std::cout<<"growth: "<<visible<<" visible, "<<changed<<" changed"<<std::endl;
    assert(visible>100 && transparent>100 && changed>100);
}

void testLayer(){
    for(auto name:effects){
        Layer layer(name,{40,32,30000./1001});
        auto rgba=layer.render(6);
        std::vector<RGBA> host(45*32,RGBA{-1,-1,-1,-1});
        layer.renderInto(2,host.data(),host.size(),45);
        layer.renderInto(6,host.data(),host.size(),45,Alpha::Straight);
        for(int y=0;y<32;y++){
            for(int x=0;x<40;x++){
                auto p=rgba[y*40+x],q=host[y*45+x];
                assert(q.a==p.a);
                assert(std::abs(q.r*q.a-p.r)<1e-6f);
                assert(std::abs(q.g*q.a-p.g)<1e-6f);
                assert(std::abs(q.b*q.a-p.b)<1e-6f);
            }
            for(int x=40;x<45;x++) assert(host[y*45+x].a==-1);
        }
        bool rejected=false;
        try { layer.renderInto(0,host.data(),45*31+39,45); }
        catch(const std::invalid_argument&){ rejected=true; }
        assert(rejected);
    }
}

int main(){
    testLayer();
    Surface surface(127,89);
    auto before=surface.totals();
    auto base=surface.render(0);
    auto transported=surface.render(60);
    auto after=surface.totals();
    for(int i=0;i<3;i++) assert(std::abs(after[i]-before[i])<before[i]*1e-5);
    surface.seek(0);
    auto replay=surface.render(60);
    int changedPixels=0;
    Surface diffusion(127,89,42,4,0);
    auto control=diffusion.render(60);
    for(size_t i=0;i<replay.size();++i){
        auto p=replay[i];
        assert(p.a>=0 && p.a<=1 && p.r>=0 && p.g>=0 && p.b>=0);
        assert(p.r<=p.a && p.g<=p.a && p.b<=p.a);
        assert(p.a==transported[i].a && p.r==transported[i].r);
        changedPixels+=std::abs(p.a-base[i].a)>.05f && std::abs(p.a-control[i].a)>.05f;
    }
    assert(changedPixels>100);
    Surface single(1,1);
    auto fixed=single.totals();
    single.seek(20);
    assert(single.totals()==fixed);
    Coffee coffee;
    double previous=0;
    for(float t:{0.f,1.f,2.3f,4.5f}){
        auto p=coffee.pigment(t);
        double mass=0, edge=0;
        for(int i=0;i<Coffee::bins;i++){
            assert(p[i]>=0);
            mass+=p[i];
            if(i>145) edge+=p[i];
        }
        assert(std::abs(mass-1)<1e-10 && edge>previous);
        previous=edge;
    }
    assert(coffee.pigment(5)==coffee.pigment(6));
    Coil jet;
    float fall=jet.flight();
    for(float t:{0.f,fall*.5f,fall}){
        auto p=jet.point(t,0);
        float flux=Coil::pi*p.radius*p.radius*(jet.speed+jet.gravity*t);
        assert(std::abs(flux-jet.flow)<1e-7f);
    }
    assert(std::abs(jet.point(fall,0).y-.74f)<1e-5f);
    auto coil=jet.render(320,180,4);
    auto early=jet.render(320,180,.2f);
    auto repeat=jet.render(320,180,4);
    int trail=0;
    for(size_t i=0;i<coil.size();i++){
        assert(coil[i].a==repeat[i].a && coil[i].a>=0 && coil[i].a<=1);
        trail+=coil[i].a>early[i].a;
    }
    assert(trail>500);
    for(auto kind:{Growth::Kind::Arc,Growth::Kind::Cracks,Growth::Kind::Rust})
        testGrowth(kind);
    assert(filmReflectance(1,0,530)==0);
    assert(filmReflectance(1,530/(4*1.33f),530)>.07f);
    assert(filmReflectance(1,530/(2*1.33f),530)<1e-6f);
    Film film{96,64};
    auto first=film.render(0), second=film.render(60), again=film.render(0);
    assert(first.front().a==0);
    int animated=0;
    for(size_t i=0;i<first.size();++i){
        auto p=first[i], q=again[i];
        assert(p.a<=1 && p.a==std::max({p.r,p.g,p.b}));
        assert(p.r>=0 && p.g>=0 && p.b>=0);
        assert(p.r==q.r && p.g==q.g && p.b==q.b && p.a==q.a);
        animated+=std::abs(p.r-second[i].r)>.05f && std::abs(p.r-p.b)>.05f;
    }
    assert(animated>500);
    Liesegang rings{320,180,42,30};
    auto ringEarly=rings.render(0), ringGrown=rings.render(90), ringReplay=rings.render(90);
    int litEarly=0, litGrown=0;
    float reachEarly=0, reachGrown=0;
    for(size_t i=0;i<ringEarly.size();++i){
        auto p=ringEarly[i], q=ringGrown[i], r=ringReplay[i];
        assert(p.a>=0 && p.a<=1 && p.r<=p.a && p.g<=p.a && p.b<=p.a);
        assert(q.a==r.a && q.r==r.r && q.g==r.g && q.b==r.b);
        float dx=float(int(i)%320)-160.f, dy=float(int(i)/320)-90.f;
        float radius=std::sqrt(dx*dx+dy*dy);
        if(p.a>.02f){ ++litEarly; reachEarly=std::max(reachEarly,radius); }
        if(q.a>.02f){ ++litGrown; reachGrown=std::max(reachGrown,radius); }
    }
    assert(litGrown>litEarly);
    assert(reachGrown>reachEarly+20);
    // At the same frame number, a higher fps means less elapsed time.
    Liesegang slowRings{320,180,42,60};
    auto slowFrame=slowRings.render(90);
    float slowReach=0;
    for(size_t i=0;i<slowFrame.size();++i){
        if(slowFrame[i].a>.02f){
            float dx=float(int(i)%320)-160.f, dy=float(int(i)/320)-90.f;
            slowReach=std::max(slowReach,std::sqrt(dx*dx+dy*dy));
        }
    }
    assert(slowReach<reachGrown-20);
    // The spacing law: a wider spacing packs fewer bands into the same front.
    auto bands=[](float spacing){
        Liesegang model{320,180,42,30};
        model.spacing=spacing;
        model.secondary=0;
        auto pixels=model.render(90);
        std::vector<float> sum(90,0.f);
        std::vector<int> count(90,0);
        for(int y=0;y<180;++y) for(int x=0;x<320;++x){
            float dx=float(x)+.5f-160.f, dy=float(y)+.5f-90.f;
            int r=int(std::sqrt(dx*dx+dy*dy));
            if(r<90){ sum[r]+=pixels[size_t(y)*320+x].a; ++count[r]; }
        }
        int peaks=0;
        for(int r=2;r<88;++r){
            float v=count[r]?sum[r]/count[r]:0;
            float before=count[r-1]?sum[r-1]/count[r-1]:0;
            float after=count[r+1]?sum[r+1]/count[r+1]:0;
            if(v>.02f && v>before && v>=after) ++peaks;
        }
        return peaks;
    };
    int denseBands=bands(.09f), sparseBands=bands(.2f);
    std::cout<<"liesegang: "<<litGrown<<" lit, reach "<<reachGrown
             <<", slow reach "<<slowReach<<", bands "<<denseBands<<"/"<<sparseBands<<std::endl;
    assert(sparseBands<denseBands);
    for(auto effect:{Effect::Crystal,Effect::Reaction,Effect::Ink,Effect::Phase,
                     Effect::Mycelium,Effect::Peel,Effect::Magnet,
                     Effect::Cavitation,Effect::Leidenfrost,Effect::Sintering,
                     Effect::Granular,Effect::Paper,Effect::Electromigration,
                     Effect::Dendrite,Effect::Buckling,Effect::Spiral,
                     Effect::Sandpile}){
        Simulation sim({effect,96,64});
        auto zero=sim.render(0), later=sim.render(20);
        auto red=sim.shade({1,0,0,1});
        auto matte=sim.shade({1,1,1,1});
        for(size_t i=0;i<later.size();++i){
            assert(red[i].r==later[i].a && red[i].g==0 && red[i].b==0);
            assert(matte[i].r==later[i].a && matte[i].g==later[i].a && matte[i].b==later[i].a);
        }
        sim.render(3);
        auto replay=sim.render(20);
        int changed=0;
        for(size_t i=0;i<later.size();++i){
            auto p=later[i];
            assert(p.a>=0 && p.a<=1 && p.b==p.a && p.r<=p.a);
            assert(p.a==replay[i].a);
            changed+=std::abs(zero[i].a-p.a)>.01f;
        }
        std::cout<<"changed pixels: "<<changed<<std::endl;
        assert(changed>20);
        Simulation masked({effect,2,2},{0,1,0,0});
        // Phase and peel modulate alpha by their second field, so their seed
        // is not fully opaque.
        float solidMin=effect==Effect::Phase || effect==Effect::Dendrite ? .85f :
                       effect==Effect::Peel ? .80f : .99f;
        assert(masked.render(0)[1].a>solidMin && masked.render(0)[0].a==0);
    }
}
