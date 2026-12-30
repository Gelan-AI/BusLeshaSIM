#include "traffic.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
constexpr float cellSize=80;
constexpr std::array<VehicleSpec,8> specs{{
    {3.94f,1.72f,1.46f,1150,14.7f}, {4.65f,1.81f,1.49f,1450,15.4f},
    {4.78f,1.97f,1.76f,1890,14.2f}, {5.41f,2.02f,2.49f,2530,12.4f},
    {8.10f,2.40f,3.55f,7400,10.5f}, {10.5f,2.52f,3.15f,11500,10.9f},
    {2.15f,.81f,1.18f,242,14.1f}, {4.72f,1.89f,1.54f,1700,18.1f},
}};
constexpr std::array<Color,16> paints{{
    {181,185,187,255},{39,72,104,255},{168,62,54,255},{209,211,198,255},
    {49,51,55,255},{97,109,90,255},{181,147,94,255},{96,78,115,255},
    {120,148,158,255},{196,132,49,255},{75,111,113,255},{210,204,173,255},
    {77,98,133,255},{86,94,83,255},{117,62,52,255},{207,212,214,255},
}};
Point heading(float yaw) {return {std::sin(yaw),std::cos(yaw)};}
float angle(Point direction) {return std::atan2(direction.x,direction.z);}
std::uint64_t key(int x,int z) { return (std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z); }
int grid(float v) {return int(std::floor(v/cellSize));}
float laneFor(const Vehicle& c) { return c.road?1.55f:(c.direction==1?1.79f:2.39f); }
Point segmentPoint(Point p,Point a,Point b) {
    Point ab=b-a;
    return a+ab*std::clamp(dot(p-a,ab)/std::max(.0001f,dot(ab,ab)),0.0f,1.0f);
}
Point along(const Route& route,float progress) {
    if(progress<0)return route.shape.front()+heading(route.heading(0))*progress;
    if(progress>route.distances.back())return route.shape.back()+heading(route.heading(route.distances.back()))*(progress-route.distances.back());
    return route.point(progress);
}
Body shape(const Vehicle& c) {
    const auto& spec=vehicleSpec(c.kind);
    return {c.position,c.yaw,spec.width*.5f,spec.length*.5f};
}
Body shape(const Trip& t) {return {t.position,t.yaw,t.bus.width*.485f,t.bus.cabLength()*.487f};}
Body trailerShape(const Trip& t) {return {t.trailerPosition(),t.trailerYaw,t.bus.width*.484f,t.bus.trailerLength()*.485f};}
float reach(Body b,Point axis) {
    const auto f=heading(b.yaw);
    return b.halfLength*std::abs(dot(f,axis))+b.halfWidth*std::abs(dot(rightOf(f),axis));
}
}

const VehicleSpec& vehicleSpec(VehicleKind kind) {return specs[static_cast<std::size_t>(kind)];}
Contact overlap(Body a,Body b) {
    const Point aF=heading(a.yaw), bF=heading(b.yaw), difference=a.position-b.position;
    Contact hit{{},std::numeric_limits<float>::max()};
    for(Point k:{aF,rightOf(aF),bF,rightOf(bF)}) {
        const float delta=dot(difference,k);
        const float penetration=reach(a,k)+reach(b,k)-std::abs(delta);
        if(penetration<=0)return {};
        if(penetration<hit.overlap)hit={k*(delta<0?-1.f:1.f),penetration};
    }
    return hit;
}

Traffic::Traffic(const Map& map,const Route& route):map_(map),route_(route),pattern(46027u+unsigned(route.shape.size())) {
    vehicles.reserve(23);
    for(const auto& item:map_.buildings) {
        const auto bounds=item.bounds;
        for(int x=grid(bounds.left-4);x<=grid(bounds.right+4);x++)for(int z=grid(bounds.top-4);z<=grid(bounds.bottom+4);z++)
            staticCells[key(x,z)].push_back(&item);
    }
    for(const auto& item:map_.props)staticCells[key(grid(item.points.front().x),grid(item.points.front().z))].push_back(&item);
    for(const auto& way:map_.localRoads) {
        if(way.kind<2||way.kind>5||way.points.size()<2||way.detail)continue;
        if(!way.bounds.touches({route_.bounds.left-160,route_.bounds.top-160,route_.bounds.right+160,route_.bounds.bottom+160}))continue;
        crossingRoads.push_back(&way);
    }
    seedTraffic(0);
}
float Traffic::random() {
    pattern^=pattern<<13;pattern^=pattern>>17;pattern^=pattern<<5;
    return float(pattern&0xFFFFFFu)/16777216.0f;
}
void Traffic::seedTraffic(float progress) {
    vehicles.clear();
    for(int i=0;i<16;i++) {
        const int direction=i%2==0?1:-1;
        const float offset=i==0?42.f:i<12?48.f+(i/2)*58.f+random()*24:i%2==0?-62.f:-140.f;
        spawn(progress+offset,direction);
    }
}
void Traffic::spawn(float progress,int direction) {
    Vehicle car;
    const float pick=random();
    car.kind=pick<.28f?VehicleKind::Sedan:pick<.50f?VehicleKind::Hatchback:pick<.69f?VehicleKind::Crossover:
             pick<.81f?VehicleKind::Van:pick<.89f?VehicleKind::Truck:pick<.95f?VehicleKind::CityBus:VehicleKind::Motorcycle;
    car.paint=paints[std::size_t(random()*paints.size())];
    car.direction=direction;car.progress=progress;
    car.wanted=vehicleSpec(car.kind).speed*(.82f+random()*.23f);
    car.speed=car.wanted*(.67f+random()*.28f);
    position(car);vehicles.push_back(car);
}
void Traffic::spawnCrossing(const Trip& trip) {
    if(std::count_if(vehicles.begin(),vehicles.end(),[](auto& v){return v.road!=nullptr;})>=4)return;
    const Point pos=trip.position;
    const Point f=heading(trip.yaw);
    const Feature* best=nullptr;
    float start=0, end=0, score=1e5f;
    for(const auto* feature:crossingRoads) {
        Bounds region{pos.x-230,pos.z-230,pos.x+230,pos.z+230};
        if(!feature->bounds.touches(region))continue;
        const auto& points=feature->points;
        const float lengthOf=length(points.back()-points.front());
        if(lengthOf<31)continue;
        auto at=segmentPoint(pos,points.front(),points.back());
        const float d=length(at-pos);
        if(d<13||d>152||std::abs(dot(unit(points.back()-points.front()),f))>.80f)continue;
        const float candidate=d+std::abs(dot(at-pos,f)-35.f)*.35f;
        if(candidate<score) {score=candidate;best=feature;start=dot(at-points.front(),unit(points.back()-points.front()));end=lengthOf;}
    }
    if(!best)return;
    if(std::any_of(vehicles.begin(),vehicles.end(),[&](const Vehicle& other){return other.road==best;}))return;
    Vehicle car;
    car.kind=random()<.22f?VehicleKind::Van:random()<.58f?VehicleKind::Sedan:VehicleKind::Crossover;
    car.paint=paints[std::size_t(random()*paints.size())];
    car.road=best;car.roadLength=end;car.roadStart=start;
    car.direction=start>end*.5f?1:-1;
    car.progress=car.direction==1?0:end;
    car.speed=car.wanted=vehicleSpec(car.kind).speed*.77f;
    position(car);vehicles.push_back(car);
}
void Traffic::position(Vehicle& car) const {
    Point p,tangent;
    if(car.road) {
        const auto& coords=car.road->points;
        float offset=std::clamp(car.progress,0.f,car.roadLength), total=0;
        for(std::size_t i=1;i<coords.size();i++)total+=length(coords[i]-coords[i-1]);
        offset*=total/std::max(.01f,car.roadLength);
        p=coords.back();tangent=unit(p-coords[coords.size()-2]);
        for(std::size_t i=1;i<coords.size();++i) {
            const Point edge=coords[i]-coords[i-1];
            float len=length(edge);
            if(offset<=len&&len>.0001f){tangent=edge*(1/len);p=coords[i-1]+tangent*offset;break;}
            offset-=len;
        }
    } else {
        p=along(route_,car.progress);
        tangent=unit(along(route_,car.progress+4)-along(route_,car.progress-4));
    }
    tangent=tangent*float(car.direction);
    car.position=p+rightOf(tangent)*laneFor(car)+car.slide;
    car.yaw=angle(tangent)+car.spin;
}
void Traffic::move(Vehicle& c,const Trip& trip,float dt) {
    if(c.patrol())return;
    float target=c.wanted*(1-.37f*c.damage);
    const auto& spec=vehicleSpec(c.kind);
    const Point front=heading(c.yaw);
    auto consider=[&](Body bus) {
        const auto side=rightOf(front);
        const float gap=dot(bus.position-c.position,front)-reach(bus,front)-spec.length*.5f;
        if(gap>-.3f&&gap<27&&std::abs(dot(bus.position-c.position,side))<reach(bus,side)+spec.width*.47f)
            target=std::min(target,std::max(0.f,(gap-3.4f)*.83f)+std::max(0.f,trip.signedSpeed()*dot(heading(bus.yaw),front))*.82f);
    };
    consider(shape(trip));
    if(trip.bus.articulated())consider(trailerShape(trip));
    for(const auto& car:vehicles) {
        if(&car==&c||car.direction!=c.direction||car.road!=c.road)continue;
        float gap=(car.progress-c.progress)*c.direction-(spec.length+vehicleSpec(car.kind).length)*.5f;
        if(gap<-.2f||gap>25.0f)continue;
        target=std::min(target,std::max(0.f,(gap-3.7f)*.85f)+car.speed*.79f);
    }
    if(!c.road&&c.progress<0 && c.direction<0) target=std::min(5.5f,target);
    const float change=std::clamp(target-c.speed,-5.7f*dt,2.1f*dt);
    c.braking=change<-.009f;
    c.speed=std::clamp(c.speed+change,0.f,c.wanted*1.25f);
    c.progress+=c.speed*c.direction*dt;
    c.slide=c.slide*std::exp(-dt*(.7f+c.speed*.12f));
    c.spinVelocity*=std::exp(-dt*3.4f);
    c.spin=std::clamp(c.spin+c.spinVelocity*dt,-1.34f,1.34f)*std::exp(-dt*(.8f+c.speed*.16f));
    position(c);
}
void Traffic::patrol(const Trip& trip,float dt) {
    if(policeState==Police::None)return;
    if(policeState==Police::EnRoute) {
        responseTime=std::max(0.f,responseTime-dt);
        if(responseTime>0)return;
        Vehicle car;
        car.kind=VehicleKind::Patrol;car.paint={218,224,225,255};
        car.speed=8.5f;car.wanted=vehicleSpec(car.kind).speed;
        car.progress=trip.progress-64;car.direction=1;
        const auto start=history.size()>14?history.size()-14:0;
        pursuit.assign(history.begin()+static_cast<std::ptrdiff_t>(start),history.end());
        position(car);
        if(history.size()>10) {
            car.position=pursuit.front();
            pursuit.pop_front();
            car.yaw=angle(pursuit.front()-car.position);
        }
        vehicles.push_back(car);
        policeState=Police::Following;stopTime=0;
        return;
    }
    auto police=std::find_if(vehicles.begin(),vehicles.end(),[](const auto& c){return c.patrol();});
    if(police==vehicles.end()){policeState=Police::None;return;}
    while(!pursuit.empty()&&length(pursuit.front()-police->position)<3.7f)pursuit.pop_front();
    const Point waypoint=pursuit.empty()?trip.position:pursuit.front();
    const bool checking=trip.speed<.42f&&length(trip.position-police->position)<28.f;
    float gap=length(waypoint-police->position);
    for(std::size_t i=1;i<pursuit.size();++i)gap+=length(pursuit[i]-pursuit[i-1]);
    const float steering=angleDiff(police->yaw,angle(waypoint-police->position));
    const float turnCap=2.7f*dt;
    police->yaw+=std::clamp(steering,-turnCap,turnCap);
    const float target=checking?0.f:std::min(std::clamp(trip.speed+std::clamp((gap-17.f)*.85f,-9.f,9.f),0.f,21.f),
                                           22.f-15.f*std::min(1.f,std::abs(steering)));
    police->braking=police->speed>target+.3f;
    police->speed+=std::clamp(target-police->speed,-8.f*dt,5.2f*dt);
    if(gap<8.5f&&trip.speed<.8f)police->speed=0;
    police->position=police->position+heading(police->yaw)*(police->speed*dt);
    if(checking)stopTime+=dt;
    else stopTime=0;
    if(stopTime>8.f) {
        policeState=Police::None;
        vehicles.erase(police);
        pursuit.clear();
    }
}
float Traffic::siren(Point ear)const {
    for(const auto& v:vehicles)if(v.patrol())return std::clamp(1.0f-length(v.position-ear)/180.f,0.f,.85f);
    return 0;
}
bool Traffic::resolve(Trip& trip,Body other,Vehicle* car) {
    const Body front=shape(trip);
    Contact hit=overlap(front,other);
    bool rearHit=false;
    if(trip.bus.articulated()) {
        const auto trail=overlap(trailerShape(trip),other);
        if(trail.overlap>hit.overlap){hit=trail;rearHit=true;}
    }
    if(hit.overlap<=0)return false;
    const auto myHeading=heading(trip.yaw);
    const auto hisHeading=car?heading(car->yaw):Point{};
    const auto relative=heading(rearHit?trip.trailerYaw:trip.yaw)*trip.signedSpeed()-hisHeading*(car?car->speed:0);
    const float approach=-dot(relative,hit.normal);
    const float myMass=trip.bus.mass;
    const float hisMass=car?vehicleSpec(car->kind).mass:1e10f;
    const float share=hisMass/(myMass+hisMass);
    const float magnitude=std::max(0.f,approach)*(car?1.16f:1.04f);
    Point shift=hit.normal*(hit.overlap+.055f);
    trip.applyContact(shift*share,hit.normal*(magnitude*share),
                      std::min(1.45f,magnitude*.115f)*dot(hit.normal,rightOf(myHeading))*(rearHit?-.65f:1.f));
    if(car) {
        car->slide=car->slide-shift*(1-share)-hit.normal*std::min(1.75f,magnitude*(1-share)*.12f);
        car->speed=std::max(0.0f,car->speed-dot(hit.normal,hisHeading)*magnitude*(1-share));
        car->spinVelocity-=dot(hit.normal,rightOf(hisHeading))*std::min(4.5f,magnitude*(1-share)*.58f);
        car->damage=std::min(1.f,car->damage+std::max(0.f,approach-1.6f)*.038f);
        if(car->patrol())car->position=car->position-shift*(1-share);
        else position(*car);
    }
    if(approach>1.0f&&incidentCooldown<=0) {
        trip.damage=std::min(1.f,trip.damage+std::max(0.f,approach-.75f)*(car?.025f:.043f));
        trip.shake=std::clamp(approach*.072f,.12f,1.f);
        recent={++serial,approach,car!=nullptr};
        incidentCooldown=.64f;
        if(car&&!car->patrol()&&policeState==Police::None) {
            policeState=Police::EnRoute;
            responseTime=9.f;
        }
    }
    return true;
}
void Traffic::obstacles(Trip& trip) {
    if(length(trip.position-lastCheck)>11) {
        nearbyBuildings.clear();
        const auto p=trip.position;
        for(int x=grid(p.x-27);x<=grid(p.x+27);x++)for(int z=grid(p.z-27);z<=grid(p.z+27);z++) {
            const auto group=staticCells.find(key(x,z));
            if(group==staticCells.end())continue;
            for(auto* row:group->second)if(std::find(nearbyBuildings.begin(),nearbyBuildings.end(),row)==nearbyBuildings.end())nearbyBuildings.push_back(row);
        }
        lastCheck=p;
    }
    for(const auto* feature:nearbyBuildings) {
        const auto p=trip.position;
        const float range=trip.bus.articulated()?trip.bus.length*.83f:9.f;
        if(!Bounds{feature->bounds.left-range,feature->bounds.top-range,feature->bounds.right+range,feature->bounds.bottom+range}.contains(p))continue;
        const auto& pts=feature->points;
        if(pts.size()==1){ const auto radius=feature->kind?.15f:.27f;resolve(trip,{pts.front(),0,radius,radius},nullptr);continue;}
        for(std::size_t i=1;i<pts.size();i++) {
            const auto edge=pts[i]-pts[i-1];
            const float size=length(edge);
            if(size<.14f||length(p-segmentPoint(p,pts[i-1],pts[i]))>range)continue;
            const auto mid=pts[i-1]+edge*.5f;
            resolve(trip,{mid,angle(edge),.24f,size*.5f},nullptr);
        }
    }
    const auto& s=trip.stop();
    if(length(s.road-trip.position)<19) {
        auto forward=heading(trip.route.heading(s.at)), r=rightOf(forward);
        Point platform=s.road+r*std::clamp(std::abs(dot(s.platform-s.road,r)),5.9f,12.5f);
        resolve(trip,{platform+r*.24f,angle(forward),1.03f,2.65f},nullptr);
    }
}
void Traffic::update(Trip& trip,float dt) {
    incidentCooldown=std::max(0.0f,incidentCooldown-dt);
    crossingTimer-=dt;
    const bool relocated=lastCheck.x<1e5f&&length(trip.position-lastCheck)>92;
    if(relocated) {
        const float oldPolice=policeState==Police::Following?2.f:responseTime;
        if(policeState!=Police::None){policeState=Police::EnRoute;responseTime=oldPolice;}
        seedTraffic(trip.progress);
        history.clear();
        pursuit.clear();
    }
    if(history.empty()||length(history.back()-trip.position)>4.4f) {
        history.push_back(trip.position);
        if(history.size()>90)history.pop_front();
        if(policeState==Police::Following&&pursuit.size()<100)pursuit.push_back(trip.position);
    }
    if(crossingTimer<=0){spawnCrossing(trip);crossingTimer=5.1f;}
    for(auto& car:vehicles)move(car,trip,dt);
    patrol(trip,dt);
    for(auto& car:vehicles) {
        const float size=(vehicleSpec(car.kind).length+trip.bus.length)*.56f+(trip.bus.articulated()?5.4f:1.25f);
        if(length(car.position-trip.position)<size)
            resolve(trip,shape(car),&car);
    }
    if(trip.speed>.04f||length(trip.slideVelocity)>.05f)obstacles(trip);
    else if(lastCheck.x>1e5f)lastCheck=trip.position;
    std::erase_if(vehicles,[&](const Vehicle& car){
        if(car.patrol())return false;
        if(car.road)return car.progress<-.6f||car.progress>car.roadLength+.6f;
        return std::abs(car.progress-trip.progress)>510.f;
    });
    if(vehicles.size()<16) {
        const int direction=random()<.54f?1:-1;
        const auto offset=direction<0?355+random()*75:(random()<.60f?-170-random()*110:330+random()*55);
        const auto pos=trip.progress+offset;
        if(std::none_of(vehicles.begin(),vehicles.end(),[&](const auto& c){return !c.road&&std::abs(c.progress-pos)<19;}))
            spawn(pos,direction);
    }
}
