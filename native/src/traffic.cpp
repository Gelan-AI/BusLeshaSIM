#include "traffic.hpp"
#include "world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
constexpr float cellSize=80;
constexpr std::array<VehicleSpec,std::size_t(VehicleKind::Count)> specs{{
    {3.94f,1.72f,1.46f,1150,14.7f}, {4.65f,1.81f,1.49f,1450,15.4f},
    {4.78f,1.97f,1.76f,1890,14.2f}, {5.41f,2.02f,2.49f,2530,12.4f},
    {8.10f,2.40f,3.55f,7400,10.5f}, {10.5f,2.52f,3.15f,11500,10.9f},
    {2.15f,.81f,1.18f,242,14.1f}, {4.72f,1.89f,1.54f,1700,18.1f},
    {4.68f,1.84f,1.51f,1540,14.7f}, {4.28f,1.79f,1.31f,1320,16.3f},
    {5.37f,1.99f,1.85f,2100,13.4f}, {6.18f,2.13f,2.67f,3350,12.0f},
    {4.55f,1.78f,1.49f,1480,15.2f}, {5.65f,2.04f,2.73f,3160,13.1f},
    {7.74f,2.34f,2.95f,6100,10.8f},
}};
constexpr std::array<Color,16> paints{{
    {181,185,187,255},{39,72,104,255},{168,62,54,255},{209,211,198,255},
    {49,51,55,255},{97,109,90,255},{181,147,94,255},{96,78,115,255},
    {120,148,158,255},{196,132,49,255},{75,111,113,255},{210,204,173,255},
    {77,98,133,255},{86,94,83,255},{117,62,52,255},{207,212,214,255},
}};
float cross(Point a,Point b){return a.z*b.x-a.x*b.z;}
Point angular(float w,Point r){return {r.z*w,-r.x*w};}
float moment(float mass,float width,float length){return mass*(width*width+length*length)/12.f;}
constexpr float Pi=3.14159265359f;
Point heading(float yaw) {return {std::sin(yaw),std::cos(yaw)};}
float angle(Point direction) {return std::atan2(direction.x,direction.z);}
std::uint64_t key(int x,int z) { return (std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z); }
int grid(float v) {return int(std::floor(v/cellSize));}
float laneFor(const Vehicle& c) { return c.road?1.55f:(c.direction==1?1.79f:2.39f); }
Point segmentPoint(Point p,Point a,Point b) {
    Point ab=b-a;
    return a+ab*std::clamp(dot(p-a,ab)/std::max(.0001f,dot(ab,ab)),0.0f,1.0f);
}
bool insideFootprint(Point p,const Feature& item) {
    if(!item.bounds.contains(p)||item.points.size()<4)return false;
    bool inside=false;
    for(std::size_t i=1;i<item.points.size();++i) {
        const auto a=item.points[i-1],b=item.points[i];
        if((a.z>p.z)!=(b.z>p.z)&&p.x<a.x+(b.x-a.x)*(p.z-a.z)/(b.z-a.z))inside=!inside;
    }
    return inside;
}
Point along(const Route& route,float progress) {
    if(progress<0)return route.shape.front()+heading(route.heading(0))*progress;
    if(progress>route.distances.back())return route.shape.back()+heading(route.heading(route.distances.back()))*(progress-route.distances.back());
    return route.point(progress);
}
Body shape(const Vehicle& c) {
    const auto& spec=vehicleSpec(c.kind);
    return {c.position,c.yaw,(spec.width*std::abs(std::cos(c.roll))+spec.height*std::abs(std::sin(c.roll)))*.5f,spec.length*.5f};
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
    const auto tangent=rightOf(hit.normal);
    const auto center=(a.position+b.position)*.5f;
    const auto aSide=dot(a.position-center,tangent), bSide=dot(b.position-center,tangent);
    const auto tangentAt=.5f*(std::max(aSide-reach(a,tangent),bSide-reach(b,tangent))+
                              std::min(aSide+reach(a,tangent),bSide+reach(b,tangent)));
    hit.point=center+tangent*tangentAt+
              hit.normal*(.5f*(reach(b,hit.normal)-reach(a,hit.normal)));
    return hit;
}

void updateHorn(Vehicle& car,bool blocked,float dt) {
    car.hornTime=std::max(0.f,car.hornTime-dt);
    car.hornCooldown=std::max(0.f,car.hornCooldown-dt);
    car.waitBehind=blocked?car.waitBehind+dt:0;
    if(car.waitBehind>2.65f&&car.hornCooldown==0) {
        car.hornTime=.52f;
        car.hornCooldown=4.5f;
    }
}

void vehicleImpact(Vehicle& car,Point impulse,Point point) {
    const auto& spec=vehicleSpec(car.kind);
    const auto f=heading(car.yaw), side=rightOf(f), offset=point-car.position;
    if(!car.detached) car.momentum=f*car.speed;
    car.momentum=car.momentum+impulse*(1/spec.mass);
    car.spinVelocity=std::clamp(car.spinVelocity+cross(offset,impulse)/moment(spec.mass,spec.width,spec.length),-7.f,7.f);
    const float intensity=length(impulse)/spec.mass;
    const auto from=Point{dot(offset,side)/spec.width,dot(offset,f)/spec.length};
    const int panel=std::abs(from.x)>std::abs(from.z)?(from.x>0?1:0):(from.z>0?2:3);
    const float crush=std::clamp((intensity-.38f)*.124f,0.f,1.f);
    car.dents[panel]=std::min(1.f,car.dents[panel]+crush);
    car.damage=std::min(1.f,car.damage+crush*.76f);
    const float lateral=dot(impulse,side)/spec.mass;
    const float lever=std::min(.68f,spec.height*.39f);
    const float inertia=(spec.height*spec.height+spec.width*spec.width)/12.f;
    car.rollSpeed=std::clamp(car.rollSpeed+lateral*lever/(inertia+.24f)*.79f,-13.f,13.f);
    const bool wasDetached=car.detached;
    car.detached=wasDetached||intensity>1.0f;
    if(car.detached&&(!wasDetached||!car.patrol()))car.detachedTime=0;
    if(intensity>.7f) {car.hornTime=.47f+std::min(.37f,intensity*.034f);car.hornCooldown=3.6f;}
}

void updateWreck(Vehicle& car,float dt) {
    car.detachedTime+=dt;
    const float velocity=length(car.momentum);
    const float grip=std::abs(std::cos(car.roll))>.72f?3.3f:5.7f;
    if(velocity>0)car.momentum=car.momentum*std::max(0.f,1.f-grip*dt/velocity);
    car.position=car.position+car.momentum*dt;
    car.yaw=std::remainder(car.yaw+car.spinVelocity*dt,2*Pi);
    car.spinVelocity*=std::exp(-dt*(.85f+std::abs(std::sin(car.roll))*1.65f));
    const auto pivot=std::round(car.roll/(Pi*.5f))*(Pi*.5f);
    const float edge=car.roll-pivot;
    const float restoring=-15.f*std::sin(edge*2.f);
    car.rollSpeed=(car.rollSpeed+restoring*dt)*std::exp(-dt*(.72f+std::abs(std::sin(car.roll))*.62f));
    car.roll=std::remainder(car.roll+car.rollSpeed*dt,2*Pi);
    if(std::abs(edge)<.014f&&std::abs(car.rollSpeed)<.065f){car.roll=pivot;car.rollSpeed=0;}
    car.speed=length(car.momentum);
}


Traffic::Traffic(const Map& map,const Route& route):map_(map),route_(route),pattern(46027u+unsigned(route.shape.size())) {
    vehicles.reserve(23);
    for(const auto& item:map_.buildings) {
        const auto bounds=item.bounds;
        for(int x=grid(bounds.left-4);x<=grid(bounds.right+4);x++)for(int z=grid(bounds.top-4);z<=grid(bounds.bottom+4);z++)
            staticCells[key(x,z)].push_back(&item);
    }
    for(const auto& item:map_.props) {
        if(item.kind==2||item.kind==3)continue; // Painted pedestrian crossings
        for(int x=grid(item.bounds.left-1);x<=grid(item.bounds.right+1);++x)
            for(int z=grid(item.bounds.top-1);z<=grid(item.bounds.bottom+1);++z)
                staticCells[key(x,z)].push_back(&item);
    }
    const auto indexSpans=[&](Point a,Point b,float radius,bool carriageway) {
        for(int x=grid(std::min(a.x,b.x)-radius);x<=grid(std::max(a.x,b.x)+radius);++x)
            for(int z=grid(std::min(a.z,b.z)-radius);z<=grid(std::max(a.z,b.z)+radius);++z) {
                auto& cell=pedestrianCells[key(x,z)];
                (carriageway?cell.roads:cell.paths).push_back({a,b,radius});
            }
    };
    for(const auto* layer:{&map_.roads,&map_.localRoads,&map_.extraRoads})for(const auto& way:*layer) {
        if(way.kind<1||way.kind>5||way.points.size()<2||way.detail)continue;
        if(layer!=&map_.roads&&way.kind>1)crossingRoads.push_back(&way);
        for(std::size_t i=1;i<way.points.size();++i) {
            const auto a=way.points[i-1],b=way.points[i];
            if(length(b-a)<.5f)continue;
            const float edge=roadWidths[way.kind]*.5f;
            indexSpans(a,b,edge+.28f,true);
            if(layer==&map_.roads)continue;
            const auto side=rightOf(unit(b-a))*(edge+.86f);
            indexSpans(a+side,b+side,0.f,false);
            indexSpans(a-side,b-side,0.f,false);
        }
    }
    for(const auto& path:map_.walkways) {
        if(path.kind==2)continue;
        for(std::size_t i=1;i<path.points.size();++i)indexSpans(path.points[i-1],path.points[i],0.f,false);
    }
    for(const auto& prop:map_.props) {
        if(prop.kind!=2&&prop.kind!=3)continue;
        const auto point=prop.points.front();
        float nearest=5.f;
        Crossing best{};
        for(const auto* layer:{&map_.localRoads,&map_.extraRoads,&map_.roads})for(const auto& roadRef:*layer) {
            const auto* road=&roadRef;
            if(road->kind<1||road->kind>5||road->detail||
               !road->bounds.touches({point.x-5,point.z-5,point.x+5,point.z+5}))continue;
            for(std::size_t i=1;i<road->points.size();++i) {
                const auto a=road->points[i-1],b=road->points[i];
                const auto close=segmentPoint(point,a,b);
                const auto distance=length(close-point);
                if(distance>=nearest)continue;
                nearest=distance;
                best={close,unit(b-a),roadWidths[road->kind]*.5f,random()*41.f,prop.kind==3};
            }
        }
        if(best.halfWidth>0)crosswalks.push_back(best);
    }
    crossingOccupied.resize(crosswalks.size());
    seedTraffic(0);
}
float Traffic::random() {
    pattern^=pattern<<13;pattern^=pattern>>17;pattern^=pattern<<5;
    return float(pattern&0xFFFFFFu)/16777216.0f;
}
void Traffic::seedTraffic(float progress) {
    vehicles.clear();
    for(int i=0;i<22;i++) {
        const int direction=i%2==0?1:-1;
        const float offset=i==0?42.f:i<16?46.f+(i/2)*42.f+random()*15:-42.f-38.f*((i-16)/2)-14.f*(i%2);
        spawn(progress+offset,direction);
    }
}
void Traffic::spawn(float progress,int direction) {
    Vehicle car;
    static constexpr VehicleKind fleet[]={VehicleKind::Sedan,VehicleKind::Hatchback,VehicleKind::Crossover,
        VehicleKind::Taxi,VehicleKind::Wagon,VehicleKind::Sedan,VehicleKind::Minibus,VehicleKind::Pickup,
        VehicleKind::Coupe,VehicleKind::Van,VehicleKind::Motorcycle,VehicleKind::CityBus,
        VehicleKind::Sedan,VehicleKind::Flatbed,VehicleKind::Hatchback,VehicleKind::Ambulance,VehicleKind::Truck};
    car.kind=fleet[std::size_t(random()*std::size(fleet))];
    car.paint=car.kind==VehicleKind::Taxi?Color{236,183,45,255}:
              car.kind==VehicleKind::Ambulance?Color{234,232,218,255}:paints[std::size_t(random()*paints.size())];
    car.direction=direction;car.progress=progress;
    car.audioId=++nextVehicleId;
    const auto kind=car.kind;
    const float top=kind==VehicleKind::Coupe||kind==VehicleKind::Motorcycle||kind==VehicleKind::Sedan?150.f:
        vehicleSpec(kind).mass>3500.f?74.f:110.f;
    car.wanted=(50.f+random()*(top-50.f))/3.6f;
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
        if(feature->kind==0)continue;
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
    car.audioId=++nextVehicleId;
    car.speed=car.wanted=(50.f+random()*35.f)/3.6f;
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
    if(c.detached){updateHorn(c,false,dt);updateWreck(c,dt);return;}
    if(c.patrol()){
        updateHorn(c,false,dt);
        if(c.departure>0.f) {
            c.departure+=dt;
            const auto delta=c.departureTarget-c.position;
            if(length(delta)>4.f)c.yaw+=std::clamp(angleDiff(c.yaw,angle(delta)),-1.7f*dt,1.7f*dt);
            c.speed=std::min(16.f,c.speed+2.7f*dt);
            c.position=c.position+heading(c.yaw)*(c.speed*dt);
            c.braking=false;
        }
        return;
    }
    float target=c.wanted*(1-.15f*c.damage);
    const auto& spec=vehicleSpec(c.kind);
    const Point front=heading(c.yaw);
    const float lookAhead=16.f+c.speed*(.9f+c.speed/9.f);
    if(!c.road) {
        const float reach=9.f+c.speed*.92f;
        const float nearby=c.progress+c.direction*reach*.42f;
        const float farther=c.progress+c.direction*reach;
        const float bend=std::abs(angleDiff(route_.heading(nearby),route_.heading(farther)));
        target=std::min(target,std::sqrt(3.9f*reach*.58f/std::max(.03f,bend)));
    }
    const auto followingSpeed=[](float gap,float leader) {
        return std::max(0.f,std::sqrt(leader*leader+7.6f*std::max(0.f,gap-3.1f))-.8f);
    };
    bool queued=false;
    auto consider=[&](Body bus) {
        const auto side=rightOf(front);
        const float gap=dot(bus.position-c.position,front)-reach(bus,front)-spec.length*.5f;
        queued=queued||(gap>=-.12f&&gap<7.5f&&std::abs(dot(bus.position-c.position,side))<reach(bus,side)+.18f&&
                        trip.speed<.4f&&c.speed<.7f&&!trip.doors);
        const float sideGap=std::abs(dot(bus.position-c.position,side));
        if(gap>-.3f&&gap<lookAhead&&sideGap<reach(bus,side)+spec.width*.47f)
            target=std::min(target,followingSpeed(gap,std::max(0.f,trip.signedSpeed()*dot(heading(bus.yaw),front))));
    };
    consider(shape(trip));
    if(trip.bus.articulated())consider(trailerShape(trip));
    for(const auto& car:vehicles) {
        if(&car==&c||car.patrol()||car.detached||car.direction!=c.direction||car.road!=c.road)continue;
        float gap=(car.progress-c.progress)*c.direction-(spec.length+vehicleSpec(car.kind).length)*.5f;
        if(gap<-.2f||gap>lookAhead)continue;
        target=std::min(target,followingSpeed(gap,car.speed));
    }
    if(!c.road&&c.progress<0 && c.direction<0) target=std::min(5.5f,target);
    for(const auto& crossing:crosswalks) {
        if(!crossing.red(trip.elapsed))continue;
        const auto relative=crossing.center-c.position;
        const auto ahead=dot(relative,front);
        if(ahead>0.f&&ahead<lookAhead&&
           std::abs(dot(relative,rightOf(front))) < crossing.halfWidth+.2f &&
           std::abs(dot(crossing.along,front))>.70f)
            target=std::min(target,followingSpeed(ahead-spec.length*.5f,0.f));
    }
    updateHorn(c,queued,dt);
    const float change=std::clamp(target-c.speed,-5.7f*dt,2.1f*dt);
    c.braking=change<-.009f;
    c.speed=std::clamp(c.speed+change,0.f,c.wanted*1.25f);
    const float previousProgress=c.progress;
    c.progress+=c.speed*c.direction*dt;
    c.slide=c.slide*std::exp(-dt*(.7f+c.speed*.12f));
    c.spinVelocity*=std::exp(-dt*3.4f);
    c.spin=std::clamp(c.spin+c.spinVelocity*dt,-1.34f,1.34f)*std::exp(-dt*(.8f+c.speed*.16f));
    position(c);
    if(!trip.falling&&trip.speed<.55f&&length(c.position-trip.position)<trip.bus.length+spec.length+2.f) {
        auto footprint=shape(c);
        footprint.halfLength+=.4f;
        if(overlap(footprint,shape(trip)).overlap>0||
           (trip.bus.articulated()&&overlap(footprint,trailerShape(trip)).overlap>0)) {
            c.speed=0.f;
            c.braking=true;
            c.progress=previousProgress;
            position(c);
        }
    }
}
std::optional<Point> Traffic::roadside(const Trip& trip) const {
    if(trip.speed>.46f||trip.falling||trip.elevated)return {};
    const auto position=trip.position;
    const auto forward=heading(trip.yaw);
    float best=18.f;
    const WalkSpan* road=nullptr;
    for(int x=grid(position.x)-1;x<=grid(position.x)+1;++x)
        for(int z=grid(position.z)-1;z<=grid(position.z)+1;++z) {
            const auto cell=pedestrianCells.find(key(x,z));
            if(cell==pedestrianCells.end())continue;
            for(const auto& lane:cell->second.roads) {
                if(std::abs(dot(unit(lane.b-lane.a),forward))<.57f)continue;
                const float distance=length(position-segmentPoint(position,lane.a,lane.b));
                if(distance<best){best=distance;road=&lane;}
            }
        }
    if(!road||best<std::max(1.7f,road->halfWidth-2.8f)||best>road->halfWidth+8.f)return {};
    const auto along=unit(road->b-road->a);
    return dot(along,forward)>=0.f?along:along*-1.f;
}

void Traffic::startInspection(const Trip& trip,const Vehicle& car) {
    Inspection visit;
    const auto forward=heading(trip.yaw),right=rightOf(forward);
    const auto driver=trip.position+forward*(trip.bus.cabLength()*.5f-1.10f)-right*(trip.bus.width*.5f+.58f);
    const auto door=car.position-rightOf(heading(car.yaw))*1.12f+heading(car.yaw)*.52f;
    visit.walk[0]=door;
    visit.last=1;
    if(dot(door-trip.position,right)>-.75f) {
        const float local=dot(door-trip.position,forward);
        const float clearance=local>0.f?trip.bus.cabLength()*.5f+1.25f:
            -trip.bus.cabLength()*.5f-1.25f-(trip.bus.articulated()?trip.bus.trailerLength()+.8f:0.f);
        const auto end=trip.position+forward*clearance;
        visit.walk[1]=end+right*std::max(1.8f,dot(door-trip.position,right));
        visit.walk[2]=end-right*(trip.bus.width*.5f+.78f);
        visit.last=3;
    }
    visit.walk[visit.last]=driver;
    visit.patrol=car.audioId;
    visit.busPosition=trip.position;
    visit.officer={door,angle(visit.walk[1]-door),0.f,false};
    visit.next=1;
    inspection=visit;
    policeState=Police::Checking;
    stopTime=0.f;
}

void Traffic::updateInspection(const Trip& trip,float dt) {
    auto& visit=*inspection;
    const auto car=std::find_if(vehicles.begin(),vehicles.end(),[&](const Vehicle& v) {
        return v.audioId==visit.patrol&&!v.detached;
    });
    if(car==vehicles.end()||(!visit.returning&&(trip.speed>1.3f||length(trip.position-visit.busPosition)>2.7f))) {
        inspection.reset();
        policeState=Police::Following;
        return;
    }
    for(auto& unit:vehicles)if(unit.patrol()&&!unit.detached&&unit.departure<=0.f) {
        unit.speed=std::max(0.f,unit.speed-8.f*dt);
        unit.position=unit.position+heading(unit.yaw)*unit.speed*dt;
        unit.braking=true;
    }
    auto& officer=visit.officer;
    const auto delta=visit.walk[visit.next]-officer.position;
    const auto distance=length(delta);
    if(distance>.065f) {
        officer.yaw=angle(delta);
        officer.position=officer.position+unit(delta)*std::min(distance,1.8f*dt);
        officer.step+=dt*8.6f;
        return;
    }
    if(visit.returning&&visit.next==0) {
        const auto forward=roadside(trip).value_or(heading(trip.yaw));
        const auto side=rightOf(forward);
        for(auto& unit:vehicles)if(unit.patrol()&&!unit.detached&&unit.departure<=0.f) {
            const float direction=dot(heading(unit.yaw),forward)<-.32f?-1.f:1.f;
            const auto along=forward*direction;
            const float lane=dot(unit.position-trip.position,side);
            unit.departureTarget=unit.position+along*118.f+side*(lane>.3f?-1.4f:1.4f);
            unit.departure=.001f;
            unit.hornTime=0.f;
        }
        citationCount=0;citation=Violation::None;
        policeState=Police::None;
        pursuit.clear();
        inspection.reset();
        return;
    }
    if(visit.next!=visit.last||visit.returning) {
        visit.next+=visit.returning?-1:1;
        return;
    }
    officer.yaw=angle(trip.position-officer.position);
    officer.step=0.f;
    officer.writing=true;
    visit.paperwork+=dt;
    if(visit.paperwork>=3.2f) {
        fine=std::min(citationCount,40u)*500u;
        ++ticketCount;
        officer.writing=false;
        visit.returning=true;
        --visit.next;
    }
}

void Traffic::patrol(const Trip& trip,float dt) {
    if(policeState==Police::None)return;
    if(inspection){updateInspection(trip,dt);return;}
    const auto count=activePatrols();
    const auto wanted=std::min(patrolLimit,(citationCount+1u)/2u);
    responseTime-=dt;
    if(count<wanted&&responseTime<=0.f) {
        Vehicle car;
        car.kind=VehicleKind::Patrol;car.paint={218,224,225,255};
        car.speed=8.5f;car.wanted=39.0f;
        car.progress=trip.progress-64-count*14;
        car.direction=1;car.audioId=++nextVehicleId;
        position(car);
        if(count==0&&history.size()>10) {
            const auto first=history.size()>14?history.size()-14:0;
            pursuit.assign(history.begin()+static_cast<std::ptrdiff_t>(first),history.end());
            car.position=pursuit.front();
            pursuit.pop_front();
            car.yaw=angle(pursuit.front()-car.position);
        }
        vehicles.push_back(car);
        policeState=Police::Following;
        responseTime=4.5f;
    }
    if(policeState!=Police::Following)return;
    const auto shoulder=roadside(trip);
    const Vehicle* parked=nullptr;
    float nearest=22.f;
    unsigned order=0;
    for(auto& police:vehicles) {
        if(!police.patrol()||police.detached||police.departure>0.f)continue;
        const auto rank=order++;
        const auto forward=heading(trip.yaw);
        const auto side=rightOf(forward);
        const auto distance=length(trip.position-police.position);
        if(shoulder&&distance<nearest&&police.speed<.9f){nearest=distance;parked=&police;}
        Point waypoint=trip.position;
        if(rank==0) {
            while(!pursuit.empty()&&length(pursuit.front()-police.position)<3.7f)pursuit.pop_front();
            if(!pursuit.empty())waypoint=pursuit.front();
        } else if(citationCount>=4&&distance<75.f&&trip.speed>2.f) {
            const float flank=rank%2?1.f:-1.f;
            const auto relative=police.position-trip.position;
            const bool ahead=dot(relative,forward)>trip.bus.cabLength()*.58f;
            waypoint=trip.position+forward*(rank%3==0?18.f:6.f)
                     +side*(flank*(ahead?.25f:rank%3==0?4.7f:2.55f));
            police.hornTime=std::max(police.hornTime,.15f);
        } else waypoint=trip.position+side*(rank%2?2.3f:-2.3f);
        const float gap=length(waypoint-police.position);
        const float steering=angleDiff(police.yaw,angle(waypoint-police.position));
        police.yaw+=std::clamp(steering,-2.7f*dt,2.7f*dt);
        const float target=(trip.speed<.46f&&distance<(shoulder?14.f:23.f))?0.f:
            std::min(std::clamp(trip.speed+(gap-(rank?4.f:13.f))*.78f,0.f,39.f),
                      39.f-27.f*std::min(1.f,std::abs(steering)));
        police.braking=police.speed>target+.3f;
        police.speed+=std::clamp(target-police.speed,-8.f*dt,5.2f*dt);
        police.position=police.position+heading(police.yaw)*(police.speed*dt);
    }
    stopTime=parked?stopTime+dt:0.f;
    if(parked&&stopTime>1.1f)startInspection(trip,*parked);
}
unsigned Traffic::activePatrols() const {
    return unsigned(std::count_if(vehicles.begin(),vehicles.end(),[](const Vehicle& car) {
        return car.patrol()&&!car.detached&&car.departure<=0.f;
    }));
}
std::size_t Traffic::audible(Point ear,std::span<TrafficNoise> output,float listenerHeading) const {
    std::size_t count=0;
    const Point right=rightOf(heading(listenerHeading));
    for(const auto& car:vehicles) {
        if(count==output.size())break;
        const float distance=length(car.position-ear);
        const float gain=std::max(0.f,1.f-distance/96.f);
        const float horn=gain*std::min(1.f,car.hornTime*15.f)*.83f;
        const float siren=car.patrol()&&!car.detached&&car.departure<=0.f&&policeState!=Police::Checking?
            std::clamp(1.0f-distance/180.f,0.f,.85f):0.f;
        if(horn<=0&&siren<=0)continue;
        const float mass=vehicleSpec(car.kind).mass;
        const float pitch=(mass>3800?276.f:mass<700?592.f:426.f)+float(car.audioId%17)*3.1f;
        const float pan=dot(car.position-ear,right)/std::max(3.f,distance);
        output[count++]={horn,siren,pitch,float(car.audioId%19)*.36f,car.audioId,pan};
    }
    return count;
}
bool Crossing::red(float time) const {return controlled&&std::fmod(time+phase,41.f)>=22.f;}
bool Crossing::walk(float time) const {
    const float cycle=std::fmod(time+phase,41.f);
    const float clearance=(2.f*halfWidth+3.2f)/1.56f+.6f;
    return !controlled||(cycle>=22.f&&cycle<41.f-clearance);
}
void Traffic::cite(Violation reason) {
    citation=reason;
    ++citationCount;
    if(policeState==Police::None) {
        policeState=Police::EnRoute;
        responseTime=9.f;
    }
}
bool Traffic::onCarriageway(Point point) const {
    const auto cell=pedestrianCells.find(key(grid(point.x),grid(point.z)));
    if(cell==pedestrianCells.end())return false;
    return std::any_of(cell->second.roads.begin(),cell->second.roads.end(),[&](const WalkSpan& road) {
        return length(point-segmentPoint(point,road.a,road.b))<road.halfWidth;
    });
}

bool Traffic::clearFootpath(Point a,Point b) const {
    const int steps=std::max(1,int(std::ceil(length(b-a)/.45f)));
    for(int i=0;i<=steps;++i) {
        const auto point=a+(b-a)*(float(i)/steps);
        if(onCarriageway(point))return false;
        const auto cell=staticCells.find(key(grid(point.x),grid(point.z)));
        if(cell==staticCells.end())continue;
        for(const auto* item:cell->second) {
            if(item->kind==15&&item->points.size()>1) {
                for(std::size_t edge=1;edge<item->points.size();++edge)
                    if(length(point-segmentPoint(point,item->points[edge-1],item->points[edge]))<.31f)return false;
            } else if(insideFootprint(point,*item))return false;
        }
    }
    return true;
}
Point Traffic::stopFootway(const Trip& trip,Point desired) const {
    const auto anchor=trip.stop().shelter(heading(trip.route.heading(trip.stop().at)));
    if(clearFootpath(anchor,desired))return desired;
    // Keep the walk on the platform side of any junction, driveway or fence.
    const auto delta=desired-anchor;
    const float span=length(delta);
    if(span<.2f||!clearFootpath(anchor,anchor))return anchor;
    float lower=0.f,upper=1.f;
    for(int i=0;i<5;++i) {
        const float estimate=(lower+upper)*.5f;
        if(clearFootpath(anchor,anchor+delta*estimate))lower=estimate;
        else upper=estimate;
    }
    return anchor+delta*lower;
}

void Traffic::spawnPedestrians(const Trip& trip) {
    constexpr std::size_t population=30;
    for(std::size_t i=0;i<crosswalks.size()&&pedestrians.size()<population;++i) {
        const auto& crossing=crosswalks[i];
        if(length(crossing.center-trip.position)>105||std::any_of(pedestrians.begin(),pedestrians.end(),
            [i](const StreetPerson& person){return person.phase!=WalkPhase::AlongPath&&person.crossing==i;}))continue;
        const auto side=rightOf(crossing.along)*(random()<.5f?-1.f:1.f);
        const auto curb=crossing.center+side*(crossing.halfWidth+1.18f);
        const auto farCurb=crossing.center-side*(crossing.halfWidth+1.18f);
        if(!clearFootpath(curb,curb)||!clearFootpath(farCurb,farCurb))continue;
        auto from=curb+crossing.along*(2.f+random()*5.f);
        auto exit=farCurb-crossing.along*(4.f+random()*7.f);
        if(!clearFootpath(from,curb))from=curb;
        if(!clearFootpath(farCurb,exit))exit=farCurb;
        pedestrians.push_back({from,curb,farCurb,exit,{},angle(farCurb-curb),0,0,unsigned(random()*1000),i,WalkPhase::Approach});
    }
    if(pedestrians.size()>=population)return;
    for(const auto& stop:route_.stops) {
        if(length(stop.road-trip.position)>90.f)continue;
        const auto axis=heading(route_.heading(stop.at));
        const auto curb=stop.shelter(axis);
        const auto from=curb+axis*(random()<.5f?-1.f:1.f)*(8.f+random()*10.f);
        if(!clearFootpath(from,curb))continue;
        pedestrians.push_back({from,{},curb,{},{},angle(curb-from),0,0,unsigned(random()*1000),0,WalkPhase::AlongPath});
        break;
    }
    for(int attempt=0;attempt<24&&pedestrians.size()<population;++attempt) {
        const auto p=trip.position;
        const float angleAround=random()*2.f*Pi;
        const auto search=p+heading(angleAround)*(20.f+random()*80.f);
        const auto cell=pedestrianCells.find(key(grid(search.x),grid(search.z)));
        if(cell==pedestrianCells.end()||cell->second.paths.empty())continue;
        const auto& paths=cell->second.paths;
        const auto& path=paths[std::size_t(random()*paths.size())];
        const float span=length(path.b-path.a);
        if(span<4.2f)continue;
        const auto direction=(path.b-path.a)*(1.f/span);
        const float journey=std::min(span-.4f,11.f+random()*21.f);
        Point from=path.a+direction*(.2f+random()*(span-.4f-journey)),to=from+direction*journey;
        if(random()<.5f)std::swap(from,to);
        if(length(from-p)>108.f||length(from-p)<11.f||!clearFootpath(from,to))continue;
        if(std::any_of(pedestrians.begin(),pedestrians.end(),
                       [&](const StreetPerson& person){return length(person.position-from)<4.f;}))continue;
        pedestrians.push_back({from,{},to,{},{},angle(to-from),0,0,unsigned(random()*1000),0,WalkPhase::AlongPath});
        return;
    }
}

void Traffic::updatePeople(const Trip& trip,float dt) {
    const auto forward=heading(trip.yaw);
    const Point nose=trip.position+forward*(trip.bus.cabLength()*.48f);
    for(std::size_t i=0;i<crosswalks.size();++i) {
        const auto& crossing=crosswalks[i];
        const auto relative=nose-crossing.center;
        const bool atLine=!trip.elevated&&!trip.falling&&std::abs(dot(relative,crossing.along))<1.5f&&
            std::abs(dot(relative,rightOf(crossing.along)))<crossing.halfWidth&&std::abs(dot(crossing.along,forward))>.65f;
        if(atLine&&!crossingOccupied[i]&&trip.speed>2.f&&crossing.red(trip.elapsed))cite(Violation::RedLight);
        crossingOccupied[i]=atLine;
    }
    peopleTimer-=dt;
    if(peopleTimer<=0){spawnPedestrians(trip);peopleTimer=1.5f;}
    for(auto& person:pedestrians) {
        if(person.down>0) {
            person.position=person.position+person.velocity*dt;
            person.velocity=person.velocity*std::exp(-dt*3.f);
            person.down+=dt;
            continue;
        }
        if(person.phase==WalkPhase::Approach&&length(person.position-person.curb)<.12f&&
           crosswalks[person.crossing].walk(trip.elapsed))person.phase=WalkPhase::Cross;
        if(person.phase==WalkPhase::Cross&&length(person.position-person.finish)<.08f)person.phase=WalkPhase::Leave;
        const Point target=person.phase==WalkPhase::Approach?person.curb:
            person.phase==WalkPhase::Leave?person.exit:person.finish;
        const Point difference=target-person.position;
        const float distance=length(difference);
        if(distance>.06f) {
            person.yaw=angle(difference);
            person.position=person.position+unit(difference)*std::min(distance,1.56f*dt);
            person.step+=dt*8.f;
        } else person.step=0;
        if(trip.elevated||trip.falling||trip.speed<.75f)continue;
        const Body body{person.position,person.yaw,.24f,.24f};
        if(overlap(shape(trip),body).overlap<=0&&
           (!trip.bus.articulated()||overlap(trailerShape(trip),body).overlap<=0))continue;
        person.down=dt;
        person.velocity=forward*std::clamp(trip.signedSpeed()*.34f,-7.f,7.f);
        cite(Violation::Pedestrian);
    }
    std::erase_if(pedestrians,[&](const StreetPerson& person) {
        if(person.down>10.f||length(person.position-trip.position)>150.f)return true;
        if(person.down>0)return false;
        return (person.phase==WalkPhase::AlongPath&&length(person.finish-person.position)<.065f)||
               (person.phase==WalkPhase::Leave&&length(person.exit-person.position)<.065f);
    });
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
    const auto hisHeading=car?heading(car->yaw):Point{};
    const auto relative=heading(rearHit?trip.trailerYaw:trip.yaw)*trip.signedSpeed()+trip.slideVelocity
                         -(car?(car->detached?car->momentum:hisHeading*car->speed)+angular(car->spinVelocity,hit.point-car->position):Point{});
    const float approach=-dot(relative,hit.normal);
    const float myMass=trip.bus.mass;
    const float hisMass=car?vehicleSpec(car->kind).mass:1e10f;
    const float share=hisMass/(myMass+hisMass);
    const auto leverA=cross(hit.point-(rearHit?trip.trailerPosition():trip.position),hit.normal);
    const auto inertiaA=moment(myMass,trip.bus.width,trip.bus.cabLength());
    const auto leverB=car?cross(hit.point-car->position,hit.normal):0.f;
    const auto inertiaB=car?moment(hisMass,vehicleSpec(car->kind).width,vehicleSpec(car->kind).length):1e10f;
    const float inverseMass=1.f/myMass+1.f/hisMass+leverA*leverA/inertiaA+leverB*leverB/inertiaB;
    const float impulse=std::max(0.f,approach)*(car?1.19f:1.04f)/inverseMass;
    const Point shift=hit.normal*(hit.overlap+.025f);
    trip.applyContact(shift*share,hit.normal*(impulse/myMass),std::clamp(impulse*leverA/inertiaA,-1.7f,1.7f));
    if(car) {
        if(impulse>0.f)vehicleImpact(*car,hit.normal*(-impulse),hit.point);
        if(car->detached||car->patrol())car->position=car->position-shift*(1-share);
        else {car->slide=car->slide-shift*(1-share);position(*car);}
    }
    if(approach>.65f&&car){car->hornTime=std::max(.48f,car->hornTime);car->hornCooldown=3.8f;}
    if(approach>1.0f&&incidentCooldown<=0) {
        auto body=rearHit?trailerShape(trip):shape(trip);
        const auto offset=hit.point-body.position,f=heading(body.yaw);
        const float side=dot(offset,rightOf(f))/body.halfWidth, end=dot(offset,f)/body.halfLength;
        auto& dents=rearHit?trip.tailDents:trip.dents;
        auto& dent=dents[std::abs(side)>std::abs(end)?(side>0?1:0):(end>0?2:3)];
        dent=std::min(1.f,dent+approach*.074f);
        trip.damage=std::min(1.f,trip.damage+std::max(0.f,approach-.75f)*(car?.025f:.043f));
        trip.shake=std::clamp(approach*.072f,.12f,1.f);
        recent={++serial,approach,car!=nullptr};
        incidentCooldown=.64f;
        if(car&&!car->patrol())cite(Violation::Collision);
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
    for(const auto& s:trip.route.stops) {
        if(length(s.road-trip.position)>30.f)continue;
        auto forward=heading(trip.route.heading(s.at)), r=rightOf(forward);
        const Point platform=s.shelter(forward);
        resolve(trip,{platform+r*.24f,angle(forward),1.03f,2.65f},nullptr);
    }
}
void Traffic::wreckContacts() {
    for(std::size_t i=0;i<vehicles.size();++i)for(std::size_t j=i+1;j<vehicles.size();++j) {
        auto& a=vehicles[i];auto& b=vehicles[j];
        if((!a.detached&&!b.detached)||length(a.position-b.position)>12.f)continue;
        const auto hit=overlap(shape(a),shape(b));
        if(hit.overlap<=0)continue;
        const auto sa=vehicleSpec(a.kind),sb=vehicleSpec(b.kind);
        const auto ar=hit.point-a.position,br=hit.point-b.position;
        const auto v=(a.detached?a.momentum:heading(a.yaw)*a.speed)+angular(a.spinVelocity,ar)
                   -(b.detached?b.momentum:heading(b.yaw)*b.speed)-angular(b.spinVelocity,br);
        const float closing=-dot(v,hit.normal);
        const float inverseMass=1.f/sa.mass+1.f/sb.mass;
        const float ca=cross(ar,hit.normal),cb=cross(br,hit.normal);
        const float impulse=std::max(0.f,closing)*1.12f/(inverseMass+
            ca*ca/moment(sa.mass,sa.width,sa.length)+cb*cb/moment(sb.mass,sb.width,sb.length));
        if(closing>.26f) {
            vehicleImpact(a,hit.normal*impulse,hit.point);
            vehicleImpact(b,hit.normal*(-impulse),hit.point);
        }
        const float push=hit.overlap+.012f;
        const auto shiftA=hit.normal*(push*sb.mass/(sa.mass+sb.mass));
        const auto shiftB=hit.normal*(-push*sa.mass/(sa.mass+sb.mass));
        a.position=a.position+shiftA;b.position=b.position+shiftB;
        if(!a.detached)a.slide=a.slide+shiftA;
        if(!b.detached)b.slide=b.slide+shiftB;
    }
    for(auto& car:vehicles) {
        if(!car.detached||car.speed<.18f)continue;
        const auto center=car.position;
        const auto cell=staticCells.find(key(grid(center.x),grid(center.z)));
        if(cell==staticCells.end())continue;
        for(auto* item:cell->second) {
            const auto& pts=item->points;
            auto stop=[&](Body barrier){
                auto hit=overlap(shape(car),barrier);
                if(hit.overlap<=0)return;
                car.position=car.position+hit.normal*(hit.overlap+.013f);
                const auto closing=-dot(car.momentum,hit.normal);
                if(closing>.24f)vehicleImpact(car,hit.normal*(closing*vehicleSpec(car.kind).mass*1.13f),hit.point);
            };
            if(pts.size()==1){stop({pts.front(),0,.2f,.2f});continue;}
            for(std::size_t k=1;k<pts.size();++k) {
                const auto line=pts[k]-pts[k-1];
                if(length(line)>.15f&&length(center-segmentPoint(center,pts[k-1],pts[k]))<6.5f)
                    stop({pts[k-1]+line*.5f,angle(line),.17f,length(line)*.5f});
            }
        }
    }
}

void Traffic::update(Trip& trip,float dt,const World* world) {
    incidentCooldown=std::max(0.0f,incidentCooldown-dt);
    crossingTimer-=dt;
    const bool relocated=lastPlayer.x<1e5f&&length(trip.position-lastPlayer)>92;
    lastPlayer=trip.position;
    if(relocated) {
        const float oldPolice=policeState==Police::EnRoute?responseTime:2.f;
        if(policeState!=Police::None){policeState=Police::EnRoute;responseTime=oldPolice;}
        seedTraffic(trip.progress);
        inspection.reset();
        stopTime=0.f;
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
        if(trip.falling||length(car.position-trip.position)>=size)continue;
        if(world&&trip.heightKnown&&std::abs(trip.height-world->surfaceHeight(car.position,!car.road))>2.65f)continue;
        resolve(trip,shape(car),&car);
    }
    wreckContacts();
    updatePeople(trip,dt);
    if(!trip.elevated&&!trip.falling&&(trip.speed>.04f||length(trip.slideVelocity)>.05f))obstacles(trip);
    std::erase_if(vehicles,[&](const Vehicle& car){
        if(car.patrol()&&!car.detached)return car.departure>10.f;
        if(car.detached)return length(car.position-trip.position)>340.f||
            car.detachedTime>=(car.patrol()?patrolWreckLifetime:85.f);
        if(car.road)return car.progress<-.6f||car.progress>car.roadLength+.6f;
        return std::abs(car.progress-trip.progress)>510.f;
    });
    if(vehicles.size()<22) {
        const int direction=random()<.54f?1:-1;
        const auto offset=direction<0?355+random()*75:(random()<.60f?-170-random()*110:330+random()*55);
        const auto pos=trip.progress+offset;
        if(std::none_of(vehicles.begin(),vehicles.end(),[&](const auto& c){return !c.road&&std::abs(c.progress-pos)<19;}))
            spawn(pos,direction);
    }
}
