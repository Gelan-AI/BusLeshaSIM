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
    {
        Vehicle waiting;
        for(int i=0;i<100;i++)updateHorn(waiting,true,.02f);
        assert(waiting.hornTime==0);
        for(int i=0;i<40;i++)updateHorn(waiting,true,.02f);
        assert(waiting.hornTime>0&&waiting.hornCooldown>3.f);
        for(int i=0;i<90;i++)updateHorn(waiting,false,.02f);
        assert(waiting.hornTime==0&&waiting.waitBehind==0);
        Vehicle scrape; scrape.kind=VehicleKind::Sedan;
        const auto mass=vehicleSpec(scrape).mass;
        vehicleImpact(scrape,{mass*2.f,0},{-.9f,0});
        for(int i=0;i<240;i++)updateWreck(scrape,.01f);
        assert(std::abs(scrape.roll)<.2f&&scrape.dents[1]>.05f);
        Vehicle side; side.kind=VehicleKind::Sedan;side.speed=6.f;
        vehicleImpact(side,{mass*16.f,0},{-.9f,.8f});
        assert(side.detached&&side.hornTime>0&&side.dents[1]>.8f&&std::abs(side.spinVelocity)>.1f);
        bool tipped=false;
        for(int i=0;i<900;i++){
            updateWreck(side,.01f);
            tipped=tipped||std::abs(side.roll)>1.30f;
        }
        assert(tipped&&side.position.x>5.f&&side.speed<.05f);
        std::cout<<"Timed queue horn, impact horn, shallow scrape and rollover passed\n";
    }
    std::size_t pedestrianFrames=0,largestCrowd=0;
    bool foundBreakdance=false;
    for(const auto& line:map.routes) {
        Trip waiting(line,buses[0]);
        Traffic passing(map,line);
        for(int i=0;i<1400;i++) {
            waiting.update(.025f,{});
            passing.update(waiting,.025f);
            largestCrowd=std::max(largestCrowd,passing.people().size());
            for(const auto& person:passing.people()) {
                foundBreakdance=foundBreakdance||person.activity==StreetActivity::Breakdance;
                if(person.down>0||person.phase==WalkPhase::Cross)continue;
                assert(!passing.onCarriageway(person.position));
                ++pedestrianFrames;
            }
        }
        assert(passing.latestCrash().id==0&&waiting.atStop());
    }
    assert(pedestrianFrames>500&&largestCrowd>=35&&foundBreakdance);
    std::cout<<"Ambient pedestrians stayed outside traffic lanes between crossings\n";
    Trip trip(route,buses[0]);
    Traffic traffic(map,route);
    assert(traffic.all().size()>=12);
    const auto other=traffic.all()[0];
    const Point forward{std::sin(other.yaw),std::cos(other.yaw)};
    trip.parked=false;
    trip.position=other.position-forward*(vehicleSpec(other).length*.5f+trip.bus.length*.43f);
    trip.progress=route.nearest(trip.position,other.progress,40);
    trip.yaw=other.yaw;
    trip.speed=other.speed+7;
    const auto old=trip.speed;
    traffic.update(trip,.013f);
    assert(traffic.latestCrash().id==1&&traffic.latestCrash().traffic);
    assert(trip.damage>.05f&&trip.shake>=.1f&&trip.speed<old);
    assert(traffic.violations()==1&&traffic.police()==Traffic::Police::None);
    for(unsigned count=0;count<=16;++count)
        assert(Traffic::patrolsFor(count)==(count<3?0:std::min(7u,count-2)));
    assert(trafficModels().size()>=45);
    std::cout<<"Oriented collision, impulse, damage and patrol thresholds passed\n";

    Map checkpoint(resources.read("novokuznetsk.nkz"));
    checkpoint.roads.clear();
    checkpoint.extraRoads.clear();
    checkpoint.buildings.clear();
    checkpoint.walkways.clear();
    checkpoint.localRoads={{3,0,0,{{0,-340},{0,1600}},{0,-340,0,1600}}};
    checkpoint.props={{3,0,0,{{0,100}},{0,100,0,100}}};
    std::fill(checkpoint.terrain.samples.begin(),checkpoint.terrain.samples.end(),0);
    Route straight;
    straight.number="66";straight.shape={{0,-340},{0,1600}};straight.distances={0.f,1940.f};
    straight.stops={{"A",0,{0,-340},{-6,-340}},{"B",1940,{0,1600},{-6,1600}}};
    {
        checkpoint.localRoads[0].kind=4;
        Traffic multiLane(checkpoint,straight);
        for(int direction:{-1,1}) {
            std::array<int,2> counts{};
            for(const auto& car:multiLane.all())if(car.direction==direction) {
                assert(car.position.x*direction<0.f);
                const int lane=int(std::abs(car.position.x)/laneWidth(4));
                assert(lane>=0&&lane<2);
                ++counts[lane];
            }
            assert(counts[0]>0&&counts[1]>0);
        }
        checkpoint.localRoads[0].kind=3;
        Traffic test(checkpoint,straight);
        Trip waiting(straight,buses[0]);
        auto& trailing=const_cast<Vehicle&>(test.all()[0]);
        trailing.speed=trailing.wanted=39.f;
        waiting.position=trailing.position+Point{0.f,75.f};
        waiting.progress=trailing.progress+75.f;
        for(int i=0;i<360;++i)test.update(waiting,.02f);
        assert(test.latestCrash().id==0&&test.violations()==0);
        assert(std::any_of(test.all().begin(),test.all().end(),[&](const Vehicle& v) {
            return v.audioId==1&&v.speed<.3f&&length(v.position-waiting.position)>8.f;
        }));
        Traffic incoming(checkpoint,straight);
        Trip parked(straight,buses[0]);
        const auto approaching=incoming.all().front();
        const auto front=Point{std::sin(approaching.yaw),std::cos(approaching.yaw)};
        parked.position=approaching.position+front*(parked.bus.cabLength()*.46f+vehicleSpec(approaching).length*.5f);
        parked.yaw=approaching.yaw;
        parked.progress=approaching.progress+8.f;
        incoming.update(parked,.015f);
        assert(incoming.violations()==0);
        Traffic wreck(checkpoint,straight);
        Trip hitting(straight,buses[0]);
        auto& stopped=const_cast<Vehicle&>(wreck.all()[0]);
        stopped.detached=true;
        stopped.speed=0.f;
        hitting.speed=11.f;
        hitting.position=stopped.position-Point{0.f,vehicleSpec(stopped).length*.5f+hitting.bus.length*.43f};
        hitting.progress=stopped.progress-8.f;
        wreck.update(hitting,.015f);
        assert(wreck.latestCrash().id==1&&hitting.damage>0.f&&wreck.violations()==0);
        std::cout<<"Two lanes in both directions, emergency braking and wrecks without citations passed\n";
    }
    {
        checkpoint.props.clear();
        const auto passes=[&](VehicleKind kind,bool occupied) {
            Traffic test(checkpoint,straight);
            Trip observer(straight,buses[0]);
            observer.position={40,-140};
            observer.progress=200.f;
            const auto ambient=test.all();
            for(std::size_t i=0;i<ambient.size();++i) {
                auto& car=const_cast<Vehicle&>(ambient[i]);
                car.progress=580.f+float(i)*7.f;
                car.position={(i%2==0?-1.f:1.f)*2.325f,car.progress-340.f};
                car.speed=car.wanted=0.f;
                car.detached=i>3;
                car.model=-1;
                car.kind=VehicleKind::Sedan;
            }
            auto& first=const_cast<Vehicle&>(ambient[0]);
            first.kind=kind;first.audioId=5;first.progress=200.f;first.position={-2.325f,-140.f};
            first.speed=4.f;first.wanted=22.f;
            auto& lead=const_cast<Vehicle&>(ambient[2]);
            lead.progress=221.f;lead.position={-2.325f,-119.f};
            auto& queue=const_cast<Vehicle&>(ambient[1]);
            queue.direction=1;queue.yaw=0.f;queue.laneOffset=2.325f;
            queue.progress=237.f;queue.position={-2.325f,-103.f};
            auto& opposing=const_cast<Vehicle&>(ambient[3]);
            if(occupied) {
                opposing.progress=268.f;
                opposing.position={2.325f,-72.f};
                opposing.speed=opposing.wanted=kind==VehicleKind::FireEngine?7.f:0.f;
            }
            if(kind==VehicleKind::FireEngine) {
                observer.position={-2.325f,-119.f};
                observer.progress=221.f;
                lead.detached=true;
                lead.progress=650.f;
                lead.position={-2.325f,310.f};
            }
            bool usedOncoming=false,usedShoulder=false,yielded=false;
            float lastProgress=0.f;
            for(int frame=0;frame<460;++frame) {
                test.update(observer,.02f);
                const auto cars=test.all();
                const auto driver=std::find_if(cars.begin(),cars.end(),[&](const Vehicle& car){return car.kind==kind&&car.audioId==5;});
                assert(driver!=cars.end());
                usedOncoming=usedOncoming||driver->position.x>1.f;
                usedShoulder=usedShoulder||driver->position.x<-roadWidths[3]*.5f;
                yielded=yielded||std::any_of(cars.begin(),cars.end(),[](const Vehicle& car){return car.yielding;});
                lastProgress=driver->progress;
            }
            assert(usedOncoming!=occupied);
            if(!occupied||kind==VehicleKind::FireEngine)assert(lastProgress>260.f);
            assert(usedShoulder==(kind==VehicleKind::FireEngine));
            if(kind==VehicleKind::Ambulance||kind==VehicleKind::FireEngine)assert(yielded);
        };
        passes(VehicleKind::Ambulance,false);
        passes(VehicleKind::FireEngine,true);
        passes(VehicleKind::Sedan,false);
        passes(VehicleKind::Sedan,true);
        const auto payload=resources.read("electric-lines.txt");
        assert(!payload.empty());
        checkpoint.loadElectric(payload);
        assert(checkpoint.rails.size()>=180&&checkpoint.trolleyWires.size()>=250);
        Traffic electric(checkpoint,straight);
        assert(std::any_of(electric.electric().begin(),electric.electric().end(),[](const auto& car){return car.tram();}));
        assert(std::any_of(electric.electric().begin(),electric.electric().end(),[](const auto& car){return !car.tram();}));
        const auto start=*(electric.electric().begin());
        Trip observer(straight,buses[0]);
        electric.update(observer,.04f);
        assert(electric.electric().front().progress>start.progress);
        checkpoint.props={{3,0,0,{{0,100}},{0,100,0,100}}};
        checkpoint.electricServices.clear();
        std::cout<<"Emergency yielding, clear-lane overtaking and electric transport passed\n";
    }
    {
        const auto mapped=resources.read("traffic-signals.txt");
        assert(!mapped.empty());
        auto sample=checkpoint;
        sample.loadSignals(mapped);
        assert(sample.signals.size()>=200);
        sample.signals={{Point{0,80},Point{0,1},4.65f,0.f,5.f},
                        {Point{0,80},Point{1,0},4.65f,20.5f,5.f}};
        sample.props.clear();
        Traffic lights(sample,straight);
        Trip driver(straight,buses[0]);
        driver.position={3.5f,30.f};
        driver.yaw=.26f;
        const auto* north=lights.approachingSignal(driver);
        assert(north&&!north->pedestrian&&!north->red(4.f)&&north->red(21.f));
        driver.position={-34.f,79.f};
        driver.yaw=1.5707963f;
        const auto* east=lights.approachingSignal(driver);
        assert(east&&east!=north&&east->red(4.f)&&!east->red(23.f));
        driver.position={0,150.f};
        driver.yaw=0.f;
        assert(!lights.approachingSignal(driver));
        std::cout<<"Mapped vehicle signals and approach-specific HUD phases passed\n";
    }
    {
        const auto impactSpeed=[&](VehicleKind kind) {
            Traffic collision(checkpoint,straight);
            Trip driver(straight,buses[0]);
            auto& target=const_cast<Vehicle&>(collision.all().front());
            target.kind=kind;
            target.model=1;
            target.speed=target.wanted=0.f;
            driver.position=target.position-Point{0.f,vehicleSpec(target).length*.5f+driver.bus.length*.43f};
            driver.yaw=target.yaw;
            driver.progress=target.progress-8.f;
            driver.speed=12.f;
            collision.update(driver,.015f);
            assert(collision.latestCrash().id==1);
            return driver.speed;
        };
        assert(impactSpeed(VehicleKind::Patrol)<impactSpeed(VehicleKind::Sedan)-.15f);
        std::cout<<"Patrol contact slows the bus more at equal impact speed and vehicle dimensions\n";
    }
    Traffic patrol(checkpoint,straight);
    Trip driver(straight,buses[0]);
    assert(patrol.crossings().size()==1&&patrol.crossings().front().controlled);
    driver.elapsed=65.f-patrol.crossings().front().phase;
    const float stopLine=100.f-patrol.crossings().front().stopOffset-driver.bus.cabLength()*.487f;
    driver.position={0,stopLine+.05f};
    driver.yaw=0.f;driver.speed=4.f;driver.progress=435.f;
    patrol.update(driver,.02f);
    assert(patrol.violations()==0); // A bus already past the line gets no retroactive citation.
    driver.position={0,stopLine-.05f};
    patrol.update(driver,.02f);
    assert(patrol.violations()==0);
    driver.position={0,stopLine+.05f};
    patrol.update(driver,.02f);
    assert(patrol.violations()==1&&patrol.latestViolation()==Violation::RedLight);
    patrol.update(driver,.02f);
    assert(patrol.violations()==1);
    assert(patrol.police()==Traffic::Police::None);
    driver.position={0,stopLine-.05f};
    patrol.update(driver,.02f);
    driver.position={0,stopLine+.05f};
    patrol.update(driver,.02f);
    assert(patrol.violations()==2&&patrol.police()==Traffic::Police::None);
    driver.position={0,stopLine-.05f};
    patrol.update(driver,.02f);
    driver.position={0,stopLine+.05f};
    patrol.update(driver,.02f);
    assert(patrol.violations()==3&&patrol.police()==Traffic::Police::EnRoute);
    driver.position={-1.6f,134.f};driver.progress=474.f;driver.speed=0.f;
    for(int i=0;i<1100;++i){driver.speed=0.f;patrol.update(driver,.03f);}
    assert(patrol.police()==Traffic::Police::Following&&patrol.officer()==nullptr&&patrol.tickets()==0);
    assert(patrol.latestCrash().id==0);
    driver.position={-6.1f,139.f};driver.progress=479.f;
    bool walking=false,writing=false,returning=false;
    for(int i=0;i<1800&&patrol.police()!=Traffic::Police::None;++i) {
        driver.speed=0.f;
        patrol.update(driver,.03f);
        if(const auto* officer=patrol.officer()) {
            walking=walking||officer->step>0.f;
            writing=writing||officer->writing;
            returning=returning||(patrol.tickets()>0&&officer->step>0.f);
        }
    }
    assert(walking&&writing&&returning&&patrol.tickets()==1&&patrol.lastFine()>=500);
    assert(patrol.violations()==0&&patrol.police()==Traffic::Police::None&&patrol.activePatrols()==0);
    const auto leaving=std::find_if(patrol.all().begin(),patrol.all().end(),[](const Vehicle& v){return v.departure>0.f;});
    assert(leaving!=patrol.all().end());
    const Point departure=leaving->position;
    const unsigned carId=leaving->audioId;
    for(int i=0;i<100;++i)patrol.update(driver,.03f);
    assert(std::any_of(patrol.all().begin(),patrol.all().end(),[&](const Vehicle& v){
        return v.audioId==carId&&length(v.position-departure)>6.f;
    }));
    std::cout<<"Roadside inspection, officer walk, fine, patrol departure and violation reset passed\n";

    checkpoint.props={{1,0,8,{{0,70}},{0,70,0,70}}};
    Traffic street(checkpoint,straight);
    Trip impact(straight,buses[0]);
    impact.position={0,65.f};impact.yaw=0.f;impact.speed=7.f;impact.progress=405.f;
    street.update(impact,.018f);
    street.update(impact,.018f);
    const auto* displaced=street.propMotion(&checkpoint.props.front());
    assert(displaced&&displaced->tilt>0.f&&length(displaced->displacement)>0.f);
    assert(street.violations()==0);
    std::cout<<"Mapped street furniture tips and moves on contact\n";

    auto obstacle=std::find_if(map.props.begin(),map.props.end(),[](auto& feature){return feature.kind==0;});
    if(obstacle!=map.props.end()) {
        Trip obstacleTrip(route,buses[0]);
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
