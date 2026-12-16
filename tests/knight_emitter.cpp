#include "../companion/knight_emitter.h"
#include <cstdio>

#define CHECK(test) do { if (!(test)) { std::printf("Failed at line %d: %s\n",__LINE__,#test); return 1; } } while (0)

int main() {
    using namespace knight;
    Playback state;
    CHECK(state.update(1,7,0,5.50547f,0)==0); // frozen copy in the trace
    CHECK(state.update(1,7,0,5.50547f,10)==0);
    CHECK(state.update(1,7,358,3.48485f,20)==0);
    CHECK(state.update(1,7,359,5.55556f,40)==1);
    CHECK(state.update(1,7,359,5.55556f,134)==1);
    CHECK(state.update(1,7,359,5.55556f,290)==0);
    CHECK(state.update(1,7,360,curve.at(360),300)>.99f);
    CHECK(state.update(1,7,489,0,400)==0);
    CHECK(state.update(1,7,0,1.41414f,410)>.25f);
    CHECK(state.update(1,8,359,5.55556f,420)==0);
    CHECK(state.update(1,8,360,curve.at(360),430)>.99f);
    CHECK(state.update(1,8,0,1.41414f,440)==0);
    CHECK(state.update(2,8,359,5.55556f,450)==0);
    CHECK(state.update(2,8,360,NAN,460)==0);
    CHECK(state.update(2,8,NAN,1,470)==0);
    const Curve curves[]={curve,{{0,349,359,478,489,524},{5.91515f,5.91515f,15,15,0,0}}};
    Key keys[2][6]{};
    const Key* pointers[2][6]{};
    Timeline timelines[2]{};
    Emitter layers[2]{};
    Effect effects[2]{};
    Link<Emitter> emitters[2]{};
    Link<Effect> entries[2]{};
    Group groups[2]{};
    groups[0].right=&groups[1];
    for (int i=0;i<2;++i) {
        for (int j=0;j<6;++j) {
            keys[i][j].frame=curves[i].frames[j];
            keys[i][j].rate=curves[i].rates[j];
            pointers[i][j]=&keys[i][j];
        }
        timelines[i]={{},0x7ff00,60,6,pointers[i]};
        layers[i].flags=0x10;
        layers[i].timeline=&timelines[i];
        layers[i].frame=i?489.f:358.f;
        effects[i].id=100+i;
        emitters[i]={&effects[i].emitters,&effects[i].emitters,&layers[i]};
        effects[i].emitters.next=&emitters[i];
        entries[i]={&groups[i].effects,&groups[i].effects,&effects[i]};
        groups[i].effects.next=&entries[i];
    }
    int hits=0;
    auto record=[&](const Effect& effect,const Emitter& e) {
        if (!primary(e)) return;
        if (effect.id!=100) hits=-100;
        ++hits;
    };
    unsigned budget=32;
    CHECK(!primary(layers[1]));
    CHECK(walk(groups,0,budget,record) && hits==1);
    layers[0].flags|=2;
    CHECK(!primary(layers[0]));
    layers[0].flags=0x10;
    keys[0][1].frame=356;
    CHECK(walk(groups,0,budget,record) && hits==1);
    keys[0][1].frame=357;
    keys[0][2].rate=15;
    CHECK(!primary(layers[0]));
    layers[0].timeline=nullptr;
    CHECK(!primary(layers[0]));
    emitters[0].next=&emitters[0];
    CHECK(!walk(groups,0,budget,record) && budget==0);
    emitters[0].next=nullptr;
    budget=32;
    CHECK(!walk(groups,0,budget,record));
    CHECK(curve.at(359)==5.55556f && curves[1].at(359)==15.f);
    CHECK(std::abs(curve.at(484)-2.752525f)<.0001f);
    return 0;
}
