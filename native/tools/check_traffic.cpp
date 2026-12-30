#include "../src/assets.hpp"
#include "../src/traffic.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

int main(int argc,char** argv) {
    assert(argc==2);
    const Assets resources(argv[1]);
    const Map map(resources.read("novokuznetsk.nkz"));
    const auto& route=map.routes.front();
    assert(overlap({{0,0},0,1,3},{{1.65f,0},0,1,2}).overlap>.2f);
    assert(overlap({{0,0},0,1,3},{{2.4f,0},0,1,2}).overlap==0);
    assert(overlap({{0,0},.86f,1,3},{{0,1},2.3f,1,2}).overlap>0);
    for(const auto& line:map.routes) {
        Trip waiting(line,buses[0],true);
        Traffic passing(map,line);
        for(int i=0;i<1400;i++){waiting.update(.025f,{});passing.update(waiting,.025f);}
        assert(passing.latestCrash().id==0&&waiting.atStop());
    }
    Trip trip(route,buses[0],false);
    Traffic traffic(map,route);
    assert(traffic.all().size()>=12);
    const auto other=traffic.all()[0];
    const Point forward{std::sin(other.yaw),std::cos(other.yaw)};
    trip.parked=false;
    trip.position=other.position-forward*(vehicleSpec(other.kind).length*.5f+trip.bus.length*.43f);
    trip.progress=route.nearest(trip.position,other.progress,40);
    trip.yaw=other.yaw;
    trip.speed=other.speed+7;
    const auto old=trip.speed;
    traffic.update(trip,.013f);
    assert(traffic.latestCrash().id==1&&traffic.latestCrash().traffic);
    assert(trip.damage>.05f&&trip.shake>=.1f&&trip.speed<old);
    assert(traffic.police()==Traffic::Police::EnRoute&&traffic.eta()>=8.8f);
    trip.recover();
    for(int i=0;i<180;i++)traffic.update(trip,.031f);
    assert(traffic.police()==Traffic::Police::EnRoute);
    for(int i=0;i<250&&traffic.police()!=Traffic::Police::Following;i++)traffic.update(trip,.031f);
    assert(traffic.police()==Traffic::Police::Following);
    assert(traffic.siren(trip.position)>.23f);
    for(int i=0;i<700&&traffic.police()!=Traffic::Police::None;i++)traffic.update(trip,.031f);
    assert(traffic.police()==Traffic::Police::None);
    std::cout<<"Oriented collision, impulse, damage, dispatch delay, pursuit and pull-over passed\n";

    auto obstacle=std::find_if(map.props.begin(),map.props.end(),[](auto& feature){return feature.kind==0;});
    if(obstacle!=map.props.end()) {
        Trip obstacleTrip(route,buses[0],false);
        Traffic obstacles(map,route);
        obstacleTrip.parked=false;
        obstacleTrip.yaw=0;
        obstacleTrip.speed=5;
        obstacleTrip.position=obstacle->points[0]-Point{0,.465f*obstacleTrip.bus.length};
        obstacles.update(obstacleTrip,.014f);
        assert(obstacles.latestCrash().id==1&&!obstacles.latestCrash().traffic);
        assert(obstacles.police()==Traffic::Police::None);
        assert(obstacleTrip.damage>0&&obstacleTrip.speed<5);
        std::cout<<"Mapped roadside obstacle collision passed\n";
    }
}
