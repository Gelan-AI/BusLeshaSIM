#include "../src/assets.hpp"
#include "../src/game.hpp"
#include "../src/terrain_surface.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main(int argc,char** argv) {
    assert(argc==2);
    const Assets resources(argv[1]);
    const Map map(resources.read("novokuznetsk.nkz"));
    assert(map.routes.size()==41&&buses.size()==26&&map.cityStops.size()>400);
    for (const char* number : {"2","8","18","24","23","25*","51*","59","66","67","82","91","345"})
        assert(std::any_of(map.routes.begin(),map.routes.end(),[number](const Route& route){return route.number==number;}));
    for(const auto& route:map.routes) {
        const auto back=route.reversed();
        assert(back.start==route.end&&back.end==route.start);
        assert(back.stops.front().name==route.stops.back().name);
        assert(std::is_sorted(back.distances.begin(),back.distances.end()));
        assert(std::is_sorted(back.stops.begin(),back.stops.end(),
                              [](const Stop& a,const Stop& b){return a.at<b.at;}));
        const float total=route.distances.back();
        for(float fraction:{.13f,.29f,.61f,.88f})
            assert(length(back.point(total*fraction)-route.point(total*(1.f-fraction)))<.03f);
        Trip reverseTrip(back,buses[0]);
        assert(reverseTrip.atStop()&&reverseTrip.stop().name==route.stops.back().name);
        assert(reverseTrip.skipTo(int(back.stops.size())-1)&&reverseTrip.atStop());
    }
    std::cout<<"Both terminals, route geometry and stop order passed for all 41 routes\n";
    {
        Trip manual(map.routes.front(),buses[0]);
        const float initial=manual.yaw;
        for(int i=0;i<12;i++)manual.update(.02f,{false,false,1});
        assert(manual.steering>.57f&&manual.yaw==initial);
        for(int i=0;i<110;i++)manual.update(.02f,{true,false,1});
        assert(angleDiff(initial,manual.yaw)>.2f);
        assert(!manual.reverse);
        manual.update(.02f,{false,false,0,true});
        assert(!manual.reverse);

        assert(manual.recover());
        const auto start=manual.position;
        manual.yaw+=1.570796327f;
        const Point direction{std::sin(manual.yaw),std::cos(manual.yaw)};
        for(int i=0;i<1150;i++)manual.update(.02f,{true,false,0});
        assert(dot(manual.position-start,direction)>195&&manual.routeOffset>60);
        assert(manual.speed*3.6f<=buses[0].topSpeed+.015f);
        for(int i=0;i<320;i++)manual.update(.02f,{false,true,0});
        const Point before=manual.position;
        for(int i=0;i<580;i++)manual.update(.02f,{false,false,0,true});
        assert(manual.reverse);
        assert(dot(manual.position-before,direction)<-16);
        assert(manual.signedSpeed()<-.3f&&manual.speed*3.6f<=manual.limit()+.01f);
        assert(manual.recover()&&!manual.reverse&&manual.atStop());

        Trip articulated(map.routes[0],buses[6]);
        for(int i=0;i<180;i++)articulated.update(.02f,{true,false,1});
        assert(std::abs(angleDiff(articulated.yaw,articulated.trailerYaw))>.08f);
        assert(std::abs(angleDiff(articulated.yaw,articulated.trailerYaw))<=.931f);
        assert(length(articulated.trailerPosition()-articulated.position)>6);
        for(auto& spec:buses) {
            Trip speedLimited(map.routes[0],spec);
            for(int i=0;i<200;i++)speedLimited.update(.02f,{true,false,0});
            const float previousSpeed=(spec.engine-.175f)*(1.f-std::pow(1.f-.033f*.02f,200))/.033f;
            assert(speedLimited.speed>previousSpeed*1.25f);
            for(int i=200;i<2800;i++)speedLimited.update(.02f,{true,false,0});
            assert(std::abs(speedLimited.speed*3.6f-spec.topSpeed)<.035f);
            speedLimited.damage=1.f;
            assert(speedLimited.limit()>spec.topSpeed*.8f);
        }
        std::cout<<"Free driving, stationary steering, reverse and model-specific limits passed\n";
    }

    {
        Trip dry(map.routes.front(),buses[0]),wet(map.routes.front(),buses[0]);
        dry.speed=wet.speed=buses[0].topSpeed/3.6f;
        dry.position=wet.position={0,0};
        dry.yaw=wet.yaw=0.f;
        float drySlide=0,wetSlide=0,maxLean=0;
        for(int i=0;i<500;++i) {
            const float steer=i<140?1.f:-1.f;
            dry.update(.01f,{true,false,steer,false,0.f});
            wet.update(.01f,{true,false,steer,false,1.f});
            drySlide=std::max(drySlide,std::abs(dry.lateralSpeed));
            wetSlide=std::max(wetSlide,std::abs(wet.lateralSpeed));
            maxLean=std::max(maxLean,std::abs(dry.roll));
            if(wet.tipped)break;
        }
        assert(wetSlide>drySlide&&maxLean>.10f&&!dry.tipped&&wet.tipped);
        assert(!wet.atStop()&&!wet.doors&&wet.damage>.10f);
        for(int i=0;i<500;++i)wet.update(.01f,{true,false,1.f,false,1.f});
        assert(wet.tipped&&std::abs(wet.roll)>1.3f);
        const auto location=wet.position;
        assert(wet.rightBus()&&wet.righting()&&wet.tipped);
        const float initialRoll=std::abs(wet.roll);
        wet.update(.44f,{true,false,1.f});
        assert(std::abs(wet.roll)<initialRoll&&std::abs(wet.roll)>.2f&&wet.tipped);
        wet.update(1.05f,{true,false,1.f});
        assert(!wet.righting()&&!wet.tipped&&wet.roll==0.f&&length(wet.position-location)<.001f);
        std::cout<<"Dry and wet grip, side lift, rollover and on-site recovery passed\n";
    }

    {
        Trip city(map.routes.front(),buses[0]);
        for(int i=0;i<120;++i) {
            city.speed=49.99f/3.6f;
            city.update(.012f,{false,false,1.f});
        }
        assert(std::abs(city.roll)<.00001f);
        for(int i=0;i<120;++i) {
            city.speed=58.f/3.6f;
            city.update(.012f,{false,false,1.f});
        }
        assert(std::abs(city.roll)>.045f);
        std::cout<<"Turns lean only above 50 km/h\n";
    }

    {
        Trip jumping(map.routes.front(),buses[0]);
        jumping.passengers=4;
        jumping.damage=.32f;
        assert(jumping.skipTo(2)&&jumping.index==2&&jumping.atStop());
        assert(jumping.passengers==4&&jumping.damage==.32f&&!jumping.skipTo(1));
        assert(jumping.toggleDoors().empty()&&!jumping.skipTo(3));
        std::cout<<"Forward stop selection preserves trip state and requires closed doors\n";
    }

    {
        Trip multiDoor(map.routes.front(),buses[6]);
        assert(multiDoor.toggleDoors().empty());
        std::vector<Point> usedDoors;
        for(const auto& rider:multiDoor.riders) {
            if(std::none_of(usedDoors.begin(),usedDoors.end(),[&](Point door){
                return length(door-rider.door)<.25f;
            }))usedDoors.push_back(rider.door);
        }
        assert(usedDoors.size()==3);
        Trip crawling(map.routes.front(),buses[0]);
        for(int i=0;i<200;++i){
            crawling.speed=5.f;
            crawling.update(.015f,{false,false,1.f,false,1.35f});
        }
        assert(std::abs(crawling.roll)<.01f);
        std::cout<<"Multiple doors and level body in slow turns passed\n";
    }

    std::size_t served=0,stops=0;
    for(const auto& route:map.routes) {
        const auto& terrain=map.terrain;
        assert(route.bounds.left>=terrain.x&&route.bounds.right<=terrain.x+(terrain.width-1)*terrain.step);
        assert(route.bounds.top>=terrain.z&&route.bounds.bottom<=terrain.z+(terrain.height-1)*terrain.step);
        stops+=route.stops.size();
        for(const auto& bus:buses) {
            Trip trip(route,bus);
            const float delta=1.0f/60;
            for(std::size_t stop=0;stop<route.stops.size();++stop) {
                if(stop>0)assert(trip.recover());
                assert(trip.atStop()&&trip.index==int(stop));
                const auto parked=trip.position;
                trip.position=parked+Point{25.f,0.f};
                assert(!trip.toggleDoors().empty()&&!trip.doors);
                trip.position=parked;
                assert(trip.toggleDoors().empty());
                const Point position=trip.position;
                assert(!trip.toggleDoors().empty());
                for(int i=0;i<7200&&trip.exchanging;i++)trip.update(delta,{true,false,0});
                assert(trip.ready&&length(trip.position-position)<.001f&&trip.passengers<=bus.capacity);
                assert(trip.toggleDoors().empty());
                ++served;
            }
            assert(trip.finished&&trip.passengers==0&&trip.boarded==trip.transported);
        }
        std::cout<<"Route "<<route.number<<": "<<route.stops.size()<<" stops on all "<<buses.size()<<" buses\n";
    }
    assert(served==stops*buses.size());
    std::cout<<"Boarding and completion verified at "<<stops<<" stops\n";

    const std::array<Point,4> river{{{75,30},{75,190},{250,190},{250,30}}};
    GroundMask pavement({0,0,252,252});
    pavement.polygon(river,Ground::Water);
    pavement.road({-25,126},{300,126},8,Ground::Sidewalk);
    pavement.road({-25,126},{300,126},6,Ground::Asphalt);
    auto at=[&](Point point) {
        return Ground(pavement.bytes()[std::size_t(point.z/252*GroundMask::resolution)*GroundMask::resolution+
                                       std::size_t(point.x/252*GroundMask::resolution)]);
    };
    assert(at({120,126})==Ground::Asphalt);
    assert(at({120,130})==Ground::Asphalt);
    assert(at({120,133})==Ground::Sidewalk);
    assert(at({120,155})==Ground::Water);
    assert(at({20,20})==Ground::Grass);
    std::cout<<"Ground materials verified at road, sidewalk and river intersections\n";
}
