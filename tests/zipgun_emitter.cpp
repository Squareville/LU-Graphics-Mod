#include "../companion/zipgun_emitter.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::printf("Failed at %d\n",__LINE__); return 1; } } while (0)

int main() {
    knight::Key keys[5]{};
    const knight::Key* refs[5]{};
    unsigned frames[]={0,1,8,9,119};
    for (int i=0;i<5;++i) {
        keys[i].frame=frames[i];
        keys[i].rate=173.73869f;
        refs[i]=&keys[i];
    }
    knight::Timeline timeline{{},0,60,5,refs};
    knight::Emitter e{};
    e.flags=144;
    e.frame=.5f;
    e.timeline=&timeline;
    zipgun::Shield shield{&keys[0]};
    knight::Effect fx{};
    fx.id=1;
    fx.node=&keys[1];
    knight::Emitter layer{};
    layer.rate=5;
    shield.observe(fx,layer);
    fx.node=shield.node;
    shield.observe(fx,e);
    shield.observe(fx,layer);
    CHECK(!shield.active());
    fx.id=2;
    shield.observe(fx,layer);
    fx.id=1;
    layer.flags=1;
    shield.observe(fx,layer);
    CHECK(!shield.active());
    layer.flags=0;
    shield.observe(fx,layer);
    CHECK(shield.active());
    zipgun::Events events;
    std::vector<zipgun::Actor> actors={{nullptr,432,0,0,1},{nullptr,432,0,0,2},{nullptr,.407f,0,0,3}};
    CHECK(events.trigger(1,e,actors)==3);
    CHECK(!events.trigger(1,e,actors));
    events.begin();
    e.frame=1;
    CHECK(!events.trigger(1,e,actors));
    actors.push_back({nullptr,0,0,0});
    CHECK(!events.trigger(2,e,actors));
    actors.pop_back();
    CHECK(!events.trigger(2,e,actors));
    CHECK(events.trigger(3,e,actors)==3);
    keys[2].frame=11;
    keys[3].frame=12;
    CHECK(!events.trigger(4,e,actors));
    keys[2].frame=8;
    keys[3].frame=9;
    e.flags=145;
    CHECK(!events.trigger(5,e,actors));
    e.flags=144;
    e.frame=2;
    CHECK(!events.trigger(6,e,actors));
    e.frame=0;
    actors.back().x=.51f;
    CHECK(!events.trigger(7,e,actors));
    actors.back().x=0;
    actors.back().attach(4);
    CHECK(!events.trigger(8,e,actors));
}
