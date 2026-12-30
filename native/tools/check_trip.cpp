#include "../src/assets.hpp"
#include "../src/game.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>

int main(int argc,char** argv) {
    assert(argc==2);
    const Assets resources(argv[1]);
    const Map map(resources.read("novokuznetsk.nkz"));
    assert(map.routes.size()==3);
    {
        Trip manual(map.routes.front(),buses[0],false);
        manual.parked=false;
        manual.speed=7;
        const auto initial=manual.yaw;
        manual.update(.15f,{true,false,1});
        assert(angleDiff(initial,manual.yaw)>0);
        manual.assist=true;
        manual.update(.15f,{true,false,1});
        assert(manual.lane<0);
    }
    std::size_t served=0;
    for(const auto& route:map.routes)for(const auto& bus:buses) {
        Trip trip(route,bus,true);
        const float delta=1.0f/60;
        for(std::size_t stop=0;stop<route.stops.size();++stop) {
            assert(trip.atStop()&&trip.index==int(stop));
            assert(trip.toggleDoors().empty());
            const float position=trip.progress;
            assert(!trip.toggleDoors().empty());
            for(int i=0;i<4200&&trip.exchanging;i++)trip.update(delta,{true,false,0});
            assert(trip.ready&&trip.progress==position&&trip.passengers<=bus.capacity);
            assert(trip.toggleDoors().empty());
            ++served;
            if(trip.finished)break;
            for(int frame=0;frame<22000&&!trip.atStop();frame++) {
                const bool brake=trip.remaining()<std::max(3.0f,trip.speed*trip.speed/8.2f+5);
                trip.update(delta,{!brake,brake,0});
            }
            assert(trip.atStop());
        }
        assert(trip.finished&&trip.passengers==0&&trip.boarded==trip.transported);
        std::cout<<"Route "<<route.number<<": "<<route.stops.size()<<" stops, "
                 <<trip.transported<<" delivered, "<<bus.capacity<<" capacity\n";
    }
    assert(served==216);
}
