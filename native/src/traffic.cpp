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
    {7.74f,2.34f,2.95f,6100,10.8f}, {7.6f,2.5f,3.25f,7800,23.f},
}};
constexpr TrafficModel models[]{
    {"Lada Granta",VehicleKind::Sedan,{4.27f,1.70f,1.50f,1100,14.0f}},
    {"Lada Vesta",VehicleKind::Sedan,{4.44f,1.76f,1.50f,1260,14.0f}},
    {"Lada Priora",VehicleKind::Sedan,{4.35f,1.68f,1.42f,1120,14.0f}},
    {"Lada Kalina",VehicleKind::Hatchback,{3.89f,1.70f,1.50f,1080,14.0f}},
    {"Lada 4x4",VehicleKind::Crossover,{3.74f,1.68f,1.64f,1270,14.0f}},
    {"Chevrolet Niva",VehicleKind::Crossover,{4.06f,1.80f,1.69f,1410,14.0f}},
    {"Lada Largus",VehicleKind::Wagon,{4.47f,1.75f,1.64f,1330,14.0f}},
    {"Lada Samara 2114",VehicleKind::Hatchback,{4.12f,1.65f,1.40f,990,14.0f}},
    {"Lada 2107",VehicleKind::Sedan,{4.15f,1.62f,1.45f,1050,14.0f}},
    {"UAZ Patriot",VehicleKind::Crossover,{4.79f,1.90f,2.00f,2120,14.0f}},
    {"Toyota Camry",VehicleKind::Sedan,{4.89f,1.84f,1.46f,1570,14.0f}},
    {"Toyota Corolla",VehicleKind::Sedan,{4.63f,1.78f,1.46f,1370,14.0f}},
    {"Toyota RAV4",VehicleKind::Crossover,{4.60f,1.85f,1.69f,1670,14.0f}},
    {"Toyota Land Cruiser 200",VehicleKind::Crossover,{4.95f,1.98f,1.95f,2580,14.0f}},
    {"Toyota Hilux",VehicleKind::Pickup,{5.33f,1.86f,1.82f,2110,14.0f}},
    {"Toyota Celica",VehicleKind::Coupe,{4.34f,1.74f,1.32f,1180,14.0f}},
    {"Kia Rio",VehicleKind::Sedan,{4.40f,1.74f,1.47f,1220,14.0f}},
    {"Kia Sportage",VehicleKind::Crossover,{4.49f,1.85f,1.63f,1620,14.0f}},
    {"Hyundai Solaris",VehicleKind::Sedan,{4.41f,1.73f,1.48f,1190,14.0f}},
    {"Hyundai Creta",VehicleKind::Crossover,{4.30f,1.79f,1.63f,1370,14.0f}},
    {"Volkswagen Polo",VehicleKind::Sedan,{4.39f,1.70f,1.47f,1230,14.0f}},
    {"Skoda Octavia",VehicleKind::Wagon,{4.67f,1.81f,1.48f,1410,14.0f}},
    {"Renault Logan",VehicleKind::Sedan,{4.36f,1.73f,1.52f,1170,14.0f}},
    {"Renault Duster",VehicleKind::Crossover,{4.34f,1.80f,1.69f,1400,14.0f}},
    {"Nissan X-Trail",VehicleKind::Crossover,{4.64f,1.82f,1.71f,1550,14.0f}},
    {"Mitsubishi Outlander",VehicleKind::Crossover,{4.70f,1.81f,1.68f,1510,14.0f}},
    {"ЛиАЗ-5292",VehicleKind::CityBus,{11.99f,2.50f,2.88f,12800,14.0f}},
    {"Volgabus 5270",VehicleKind::CityBus,{11.96f,2.50f,3.05f,12450,14.0f}},
    {"КАвЗ-4270",VehicleKind::CityBus,{10.23f,2.50f,3.24f,9550,14.0f}},
    {"МАЗ-203",VehicleKind::CityBus,{11.98f,2.54f,3.19f,11900,14.0f}},
    {"НефАЗ-5299",VehicleKind::CityBus,{11.99f,2.50f,3.20f,12300,14.0f}},
    {"ЛиАЗ-5256",VehicleKind::CityBus,{11.40f,2.50f,3.06f,11100,14.0f}},
    {"ПАЗ-32054",VehicleKind::CityBus,{7.00f,2.50f,2.97f,5080,14.0f}},
    {"ПАЗ Вектор NEXT",VehicleKind::CityBus,{8.80f,2.41f,2.91f,7450,14.0f}},
    {"ПАЗ Citymax 9",VehicleKind::CityBus,{9.75f,2.52f,3.15f,9450,14.0f}},
    {"МАЗ-206",VehicleKind::CityBus,{8.65f,2.50f,2.93f,7900,14.0f}},
    {"ГАЗель NEXT",VehicleKind::Minibus,{6.42f,2.07f,2.74f,2920,14.0f}},
    {"Ford Transit",VehicleKind::Van,{5.98f,2.06f,2.55f,2470,14.0f}},
    {"Mercedes-Benz Sprinter",VehicleKind::Minibus,{6.97f,2.02f,2.76f,3210,14.0f}},
    {"УАЗ-452",VehicleKind::Van,{4.39f,1.94f,2.06f,1810,14.0f}},
    {"ГАЗон NEXT",VehicleKind::Flatbed,{7.90f,2.38f,2.75f,4810,14.0f}},
    {"КамАЗ-5490",VehicleKind::Truck,{8.10f,2.50f,3.65f,8900,14.0f}},
    {"ИЖ Планета-5",VehicleKind::Motorcycle,{2.20f,0.81f,1.19f,162,14.0f}},
    {"Урал Gear Up",VehicleKind::Motorcycle,{2.32f,1.55f,1.35f,320,14.0f}},
    {"Honda Dio",VehicleKind::Motorcycle,{1.67f,0.63f,1.02f,78,14.0f}},
    {"ГАЗель NEXT — скорая",VehicleKind::Ambulance,{5.60f,2.07f,2.75f,3200,21.0f}},
    {"АЦ-3,2 КамАЗ-43253",VehicleKind::FireEngine,{7.60f,2.50f,3.25f,7800,21.0f}},
};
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
    const auto& spec=vehicleSpec(c);
    return {c.position,c.yaw,(spec.width*std::abs(std::cos(c.roll))+spec.height*std::abs(std::sin(c.roll)))*.5f,spec.length*.5f};
}
float busHalfWidth(const Trip& t) {
    return (t.bus.width*std::abs(std::cos(t.roll))+t.bus.height*std::abs(std::sin(t.roll)))*.485f;
}
Body shape(const Trip& t) {return {t.position,t.yaw,busHalfWidth(t),t.bus.cabLength()*.487f};}
Body trailerShape(const Trip& t) {return {t.trailerPosition(),t.trailerYaw,busHalfWidth(t),t.bus.trailerLength()*.485f};}
float reach(Body b,Point axis) {
    const auto f=heading(b.yaw);
    return b.halfLength*std::abs(dot(f,axis))+b.halfWidth*std::abs(dot(rightOf(f),axis));
}
bool blockedByBus(Body before,Body after,const Trip& trip) {
    if(trip.falling)return false;
    auto newlyIntersects=[&](Body bus) {
        const auto initial=overlap(before,bus).overlap;
        if(initial>0.f)return overlap(after,bus).overlap>initial+.002f;
        bus.halfWidth+=.19f;
        bus.halfLength+=.29f;
        if(overlap(before,bus).overlap>0)
            return overlap(after,bus).overlap>overlap(before,bus).overlap+.002f;
        const auto by=after.position-before.position;
        const int steps=std::max(1,int(std::ceil(length(by)/.55f)));
        for(int i=1;i<=steps;++i) {
            const float fraction=float(i)/steps;
            Body candidate=after;
            candidate.position=before.position+by*fraction;
            candidate.yaw=before.yaw+angleDiff(before.yaw,after.yaw)*fraction;
            if(overlap(candidate,bus).overlap>0.f)return true;
        }
        return false;
    };
    return newlyIntersects(shape(trip))||(trip.bus.articulated()&&newlyIntersects(trailerShape(trip)));
}
float followingSpeed(float gap,float leader,float buffer=3.1f) {
    return std::max(0.f,std::sqrt(leader*leader+10.f*std::max(0.f,gap-buffer))-.8f);
}
void advancePatrol(Vehicle& vehicle,const Trip& trip,float yaw,float speed,float dt) {
    auto next=shape(vehicle);
    next.yaw=yaw;
    next.position=vehicle.position+heading(yaw)*(speed*dt);
    if(blockedByBus(shape(vehicle),next,trip)) {
        vehicle.speed=0.f;
        vehicle.braking=true;
        return;
    }
    vehicle.yaw=yaw;
    vehicle.speed=speed;
    vehicle.position=next.position;
}
}

const VehicleSpec& vehicleSpec(VehicleKind kind) {return specs[static_cast<std::size_t>(kind)];}
std::span<const TrafficModel> trafficModels() { return models; }
const VehicleSpec& vehicleSpec(const Vehicle& car) {
    return car.model<0?vehicleSpec(car.kind):models[std::size_t(car.model)].sizes;
}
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
    const auto& spec=vehicleSpec(car);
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


bool movableProp(const Feature& feature) {
    return feature.points.size()==1&&(feature.kind==1||feature.kind==4||feature.kind==5||
           feature.kind==17||feature.kind==20||feature.kind==21||feature.kind==22||feature.kind==27);
}

const PropMotion* Traffic::propMotion(const Feature* feature) const {
    const auto found=movedProps.find(feature);
    return found==movedProps.end()?nullptr:&found->second;
}

Traffic::Traffic(const Map& map,const Route& route):map_(map),route_(route),pattern(46027u+unsigned(route.shape.size())) {
    vehicles.reserve(32);
    pedestrians.reserve(140);
    peopleTimer=-2.f;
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
    const auto indexSpans=[&](Point a,Point b,float radius,int kind=0,bool elevated=false) {
        for(int x=grid(std::min(a.x,b.x)-radius);x<=grid(std::max(a.x,b.x)+radius);++x)
            for(int z=grid(std::min(a.z,b.z)-radius);z<=grid(std::max(a.z,b.z)+radius);++z) {
                auto& cell=pedestrianCells[key(x,z)];
                (kind?cell.roads:cell.paths).push_back({a,b,radius,kind,elevated});
            }
    };
    for(const auto* layer:{&map_.roads,&map_.localRoads,&map_.extraRoads})for(const auto& way:*layer) {
        if(way.kind<1||way.kind>5||way.points.size()<2)continue;
        if(layer!=&map_.roads&&way.kind>1&&!way.detail)crossingRoads.push_back(&way);
        for(std::size_t i=1;i<way.points.size();++i) {
            const auto a=way.points[i-1],b=way.points[i];
            if(length(b-a)<.5f)continue;
            const float edge=roadWidths[way.kind]*.5f;
            indexSpans(a,b,edge+.28f,way.kind,way.detail!=0);
            if(way.detail)continue;
            const auto side=rightOf(unit(b-a))*(edge+.86f);
            indexSpans(a+side,b+side,0.f);
            indexSpans(a-side,b-side,0.f);
        }
    }
    for(const auto& path:map_.walkways) {
        if(path.kind==2)continue;
        for(std::size_t i=1;i<path.points.size();++i)indexSpans(path.points[i-1],path.points[i],0.f);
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
        if(best.halfWidth<=0)continue;
        const auto duplicate=std::find_if(crosswalks.begin(),crosswalks.end(),[&](const Crossing& crossing) {
            return length(crossing.center-best.center)<1.9f&&std::abs(dot(crossing.along,best.along))>.92f;
        });
        if(duplicate==crosswalks.end())crosswalks.push_back(best);
        else if(best.controlled&&!duplicate->controlled)*duplicate=best;
    }
    for(const auto& mapped:map_.signals) {
        const auto duplicate=std::find_if(crosswalks.begin(),crosswalks.end(),[&](const Crossing& crossing) {
            return crossing.controlled&&length(crossing.center-mapped.center)<8.f&&
                   std::abs(dot(crossing.along,mapped.along))>.84f;
        });
        if(duplicate==crosswalks.end())
            crosswalks.push_back({mapped.center,mapped.along,mapped.halfWidth,mapped.phase,true,false,mapped.stopOffset});
    }
    seedTraffic(route.stops.empty()?0.f:route.stops.front().at);
    for(const auto& service:map_.electricServices) {
        const float total=service.path.distances.back();
        const int fleet=std::clamp(int(total/2200.f),1,6);
        for(int i=0;i<fleet;++i) {
            const float progress=total*(i+.22f+random()*.56f)/fleet;
            const float yaw=service.path.heading(progress,2.f);
            const Point point=service.path.point(progress)+rightOf(heading(yaw))*(service.tram?0.f:trolleyLane);
            electricVehicles.push_back({&service,{point,yaw,service.tram?1.26f:1.28f,service.tram?7.55f:5.95f},
                                        progress,service.tram?9.f:11.f});
        }
    }
}
void Traffic::updateElectric(const Trip& trip,float dt) {
    for(auto& electric:electricVehicles) {
        const auto& path=electric.service->path;
        const float total=path.distances.back();
        if(!electric.inService) {
            electric.layover-=dt;
            // Keep reappearing services outside the visible playing area.
            if(electric.layover>0.f||length(path.shape.front()-trip.position)<240.f)continue;
            electric.inService=true;
            electric.progress=0.f;
        }
        float target=std::min(electric.tram()?14.f:16.f,std::sqrt(6.f*(total-electric.progress)));
        const auto& body=electric.body;
        if(length(body.position-trip.position)<250.f) {
            const auto forward=heading(body.yaw),side=rightOf(forward);
            const auto watch=[&](Body other,float speed) {
                const Point position=other.position-body.position;
                const float advance=dot(position,forward);
                if(advance<=0.f||advance>52.f||
                   std::abs(dot(position,side))>body.halfWidth+reach(other,side)+.45f)return;
                target=std::min(target,followingSpeed(advance-body.halfLength-reach(other,forward),speed,4.2f));
            };
            for(const auto& car:vehicles)
                watch(shape(car),std::max(0.f,car.speed*dot(forward,heading(car.yaw))));
            for(const auto& other:electricVehicles)
                if(&other!=&electric&&other.inService)
                    watch(other.body,std::max(0.f,other.speed*dot(forward,heading(other.body.yaw))));
            if(!trip.falling) {
                watch(shape(trip),std::max(0.f,dot(forward,heading(trip.yaw))*trip.signedSpeed()));
                if(trip.bus.articulated())watch(trailerShape(trip),trip.speed);
            }
            for(const auto& crossing:crosswalks) {
                const auto relative=crossing.center-body.position;
                const float advance=dot(relative,forward);
                if(advance>0.f&&advance<50.f&&crossing.controlled&&crossing.red(trip.elapsed)&&
                   std::abs(dot(relative,side))<crossing.halfWidth&&std::abs(dot(forward,crossing.along))>.77f)
                    target=std::min(target,followingSpeed(advance-body.halfLength-crossing.stopOffset,0.f));
            }
        }
        const float bend=std::abs(angleDiff(path.heading(electric.progress,2.f),path.heading(electric.progress+13.f,2.f)));
        target=std::min(target,std::sqrt(24.f/std::max(bend,.1f)));
        electric.speed=std::clamp(electric.speed+std::clamp(target-electric.speed,-6.f*dt,1.9f*dt),0.f,18.f);
        if(total-electric.progress<.05f) {
            electric.progress=total;
            electric.speed=0.f;
        } else electric.progress=std::min(total,electric.progress+electric.speed*dt);
        const float yaw=path.heading(electric.progress,2.f);
        electric.body.yaw=yaw;
        electric.body.position=path.point(electric.progress)+rightOf(heading(yaw))*(electric.tram()?0.f:trolleyLane);
        if(electric.progress>=total&&length(electric.body.position-trip.position)>235.f) {
            electric.inService=false;
            electric.layover=15.f;
            electric.speed=0.f;
        }
    }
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
void Traffic::spawn(float progress,int direction,const Trip* avoid) {
    Vehicle car;
    car.model=int(random()*std::size(models));
    car.kind=models[std::size_t(car.model)].kind;
    car.paint=car.kind==VehicleKind::Ambulance?Color{234,232,218,255}:
              car.kind==VehicleKind::FireEngine?Color{191,40,37,255}:paints[std::size_t(random()*paints.size())];
    car.direction=direction;car.progress=progress;
    car.audioId=++nextVehicleId;
    const auto kind=car.kind;
    const float top=kind==VehicleKind::Coupe||kind==VehicleKind::Motorcycle||kind==VehicleKind::Sedan?150.f:
        vehicleSpec(kind).mass>3500.f?74.f:110.f;
    car.wanted=car.emergency()?28.f+random()*5.f:(50.f+random()*(top-50.f))/3.6f;
    car.speed=car.wanted*(.67f+random()*.28f);
    position(car);
    if(!avoid||length(car.position-avoid->position)>avoid->bus.length*.5f+14.f)vehicles.push_back(car);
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
    position(car);
    if(length(car.position-trip.position)>trip.bus.length*.5f+9.f)vehicles.push_back(car);
}
int Traffic::roadKind(Point p,Point tangent) const {
    const auto cell=pedestrianCells.find(key(grid(p.x),grid(p.z)));
    if(cell==pedestrianCells.end())return 2;
    int kind=2;
    float closest=5.f;
    for(const auto& road:cell->second.roads) {
        const float aligned=std::abs(dot(unit(road.b-road.a),tangent));
        if(aligned<.73f)continue;
        const float score=length(p-segmentPoint(p,road.a,road.b))+(1.f-aligned)*5.f-road.kind*.08f;
        if(score<closest){closest=score;kind=road.kind;}
    }
    return kind;
}
void Traffic::position(Vehicle& car,float dt) const {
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
    const int kind=car.roadClass=car.road?car.road->kind:roadKind(p,tangent);
    const int lane=lanesPerDirection(kind)==2&&((car.audioId*2654435761u)>>31)?1:0;
    const float width=laneWidth(kind);
    const float offset=car.bypassOffset!=0.f?car.bypassOffset:car.contraflow?-width*.5f:
        width*((lanesPerDirection(kind)==2&&car.yielding&&!car.keepLaneOnYield?1:lane)+.5f)+
        (car.yielding&&!car.keepLaneOnYield?.63f:0.f);
    if(car.laneOffset==0.f)car.laneOffset=offset;
    else if(dt>0.f)car.laneOffset=std::lerp(car.laneOffset,offset,1.f-std::exp(-dt*3.4f));
    car.position=p+rightOf(tangent)*car.laneOffset+car.slide;
    car.yaw=angle(tangent)+car.spin;
}
bool Traffic::bypassShoulder(Vehicle& car,const Trip& trip,Point center,Point forward,float& target) {
    if(!car.emergency()||car.road||car.contraflow)return false;
    const auto side=rightOf(forward);
    const auto& spec=vehicleSpec(car);
    const float half=spec.width*.5f;
    const int kind=car.roadClass;
    const float normal=laneWidth(kind)*.5f;
    const float roadEdge=roadWidths[kind]*.5f;
    const float reachAhead=std::clamp(35.f+car.speed*1.6f,37.f,81.f);
    const auto cab=shape(trip), tail=trailerShape(trip);
    const auto forEachObstacle=[&](auto consider) {
        if(!trip.falling) {
            consider(cab,trip.signedSpeed());
            if(trip.bus.articulated())consider(tail,trip.signedSpeed());
        }
        for(const auto& other:vehicles)
            if(&other!=&car)consider(shape(other),other.detached?0.f:other.speed);
        for(const auto& electric:electricVehicles)
            if(electric.inService)consider(electric.body,electric.speed);
    };
    float last=0.f;
    float first=reachAhead;
    forEachObstacle([&](Body body,float speed) {
        const auto relative=body.position-center;
        const float gap=dot(relative,forward);
        const float clearance=reach(body,forward)+spec.length*.5f+2.6f;
        const bool blocks=std::abs(dot(relative,side)-normal)<reach(body,side)+half+.35f;
        if(!blocks||gap+clearance<0.f||gap-clearance>reachAhead||speed>car.wanted*.77f)return;
        first=std::min(first,gap-clearance);
        last=std::max(last,gap+clearance+5.6f);
    });
    const auto sweptClear=[&](float start,float end,float offset) {
        bool clear=true;
        forEachObstacle([&](Body body,float speed) {
            if(!clear)return;
            const auto relative=body.position-center;
            const float distance=dot(relative,forward);
            const float longitudinal=reach(body,forward)+spec.length*.5f+2.f;
            const float lateral=reach(body,side)+half+.48f;
            const float approach=std::max(0.f,-speed*dot(heading(body.yaw),forward));
            if(distance>end+longitudinal+approach*3.f||distance+longitudinal<start)return;
            if(std::abs(dot(relative,side)-offset)<lateral)clear=false;
        });
        return clear;
    };
    if(car.bypassOffset!=0.f) {
        if(last>0.f)car.passEnd=car.progress+float(car.direction)*last;
        if((car.passEnd-car.progress)*car.direction<=.3f&&sweptClear(-5.f,12.f,normal)) {
            car.bypassOffset=0.f;
            car.passCooldown=2.f;
            return false;
        }
        target=std::min(target,sweptClear(0.f,16.f,car.bypassOffset)?
                        (std::abs(car.bypassOffset)>roadEdge?12.5f:18.f):0.f);
        for(const auto& person:pedestrians) {
            const auto delta=person.position-center;
            const float distance=dot(delta,forward);
            if(distance<0.f||distance>21.f||std::abs(dot(delta,side)-car.bypassOffset)>half+.78f)continue;
            target=std::min(target,followingSpeed(distance-spec.length*.5f,0.f,2.1f));
        }
        return true;
    }
    if(last<=0.f||last>110.f||first< -1.5f||car.passCooldown>0.f)return false;
    const float end=car.progress+car.direction*(last+10.f);
    if(end<0.f||end>route_.distances.back()||
       std::abs(angleDiff(route_.heading(car.progress),route_.heading(std::lerp(car.progress,end,.5f))))>.23f||
       std::abs(angleDiff(route_.heading(car.progress),route_.heading(end)))>.23f)return false;
    const auto onDeck=pedestrianCells.find(key(grid(center.x),grid(center.z)));
    if(onDeck!=pedestrianCells.end()&&std::any_of(onDeck->second.roads.begin(),onDeck->second.roads.end(),
       [&](const WalkSpan& road){return road.elevated&&length(center-segmentPoint(center,road.a,road.b))<road.halfWidth;}))
        return false;
    const std::array<float,5> alternatives{
        lanesPerDirection(kind)==2?laneWidth(kind)*1.5f:-normal,
        roadEdge+half+2.9f,roadEdge+half+1.f,-normal,-roadEdge-half-2.9f
    };
    for(float offset:alternatives) {
        if(!sweptClear(-5.f,last,offset))continue;
        bool clear=true;
        for(float step=0.f;step<=last+3.f&&clear;step+=2.6f) {
            const float progress=car.progress+car.direction*step;
            const auto axis=along(route_,progress);
            const auto tangent=unit(along(route_,progress+4.f)-along(route_,progress-4.f))*float(car.direction);
            const auto point=axis+rightOf(tangent)*offset;
            if(std::abs(map_.terrain.at(point)-map_.terrain.at(axis))>1.3f) {
                clear=false;
                break;
            }
            const auto cell=staticCells.find(key(grid(point.x),grid(point.z)));
            if(cell!=staticCells.end())for(const auto* feature:cell->second) {
                const auto area=feature->bounds;
                const float clearance=half+.55f;
                if(Bounds{area.left-clearance,area.top-clearance,area.right+clearance,area.bottom+clearance}.contains(point)) {
                    clear=false;
                    break;
                }
            }
            if(clear&&std::any_of(pedestrians.begin(),pedestrians.end(),[&](const StreetPerson& person) {
                return length(person.position-point)<half+1.5f;
            }))clear=false;
        }
        if(!clear)continue;
        car.bypassOffset=offset;
        car.passEnd=car.progress+car.direction*last;
        target=std::min(target,std::abs(offset)>roadEdge?12.5f:18.f);
        return true;
    }
    return false;
}

void Traffic::move(Vehicle& c,const Trip& trip,float dt) {
    if(c.detached){updateHorn(c,false,dt);updateWreck(c,dt);return;}
    if(c.patrol()){
        updateHorn(c,false,dt);
        if(c.departure>0.f) {
            c.departure+=dt;
            const auto busForward=heading(trip.yaw);
            const auto side=rightOf(busForward);
            const auto position=c.position-trip.position;
            const float lengthwise=dot(position,busForward);
            const float lateral=dot(position,side);
            const float clearance=(trip.bus.width+vehicleSpec(c).width)*.5f+.95f;
            const auto delta=lengthwise < trip.bus.cabLength()*.5f+6.f&&std::abs(lateral)<clearance?
                side*((lateral>0.f?1.f:-1.f)*(clearance+.75f)-lateral)+busForward*1.7f:
                c.departureTarget-c.position;
            const float turn=length(delta)>.15f?std::clamp(angleDiff(c.yaw,angle(delta)),-2.5f*dt,2.5f*dt):0.f;
            c.braking=false;
            advancePatrol(c,trip,c.yaw+turn,std::min(16.f,c.speed+3.1f*dt),dt);
            if(c.braking) {
                // Leave room to steer away from the stopped bus after parking close behind it.
                advancePatrol(c,trip,c.yaw,-3.f,dt);
                c.speed=0.f;
            }
        }
        return;
    }
    float target=c.wanted*(1-.15f*c.damage);
    const auto& spec=vehicleSpec(c);
    const Point front=heading(c.yaw);
    const float lookAhead=18.f+c.speed*(1.25f+c.speed/8.f);
    if(!c.road) {
        const float reach=9.f+c.speed*.92f;
        const float nearby=c.progress+c.direction*reach*.42f;
        const float farther=c.progress+c.direction*reach;
        const float bend=std::abs(angleDiff(route_.heading(nearby),route_.heading(farther)));
        target=std::min(target,std::sqrt(3.9f*reach*.58f/std::max(.03f,bend)));
    }
    c.yielding=c.keepLaneOnYield=false;
    c.passCooldown=std::max(0.f,c.passCooldown-dt);
    const int kind=c.roadClass;
    const float lane=laneWidth(kind);
    int queue=0;
    float nearest=100.f,last=0.f;
    bool canMerge=true,opposing=false,immediate=false;
    const auto side=rightOf(front);
    const auto center=c.position-rightOf(heading(c.yaw-c.spin))*c.laneOffset-c.slide;
    const auto forwardGap=[&](Point point){return dot(point-c.position,front);};
    for(const auto& other:vehicles) {
        if(&other==&c||other.detached)continue;
        const float gap=forwardGap(other.position);
        const float across=dot(other.position-center,side);
        const float horizon=120.f+other.speed*4.f;
        const float alongGap=(other.progress-c.progress)*c.direction;
        opposing=opposing||(!c.road&&!other.road&&other.direction!=c.direction&&alongGap>0.f&&alongGap<horizon);
        if(gap<-60.f||gap>horizon||std::abs(across)>roadWidths[kind]+3.f)continue;
        const float alignment=dot(heading(other.yaw),front);
        if(!c.emergency()&&other.emergency()&&alignment>.85f&&gap<3.f&&gap>-57.f&&
           std::abs(across)<roadWidths[kind]*.5f+3.4f) {
            c.yielding=true;
            c.keepLaneOnYield=c.keepLaneOnYield||other.bypassOffset>roadWidths[kind]*.5f;
        }
        if(!c.emergency()&&other.emergency()&&(other.contraflow||other.bypassOffset<0.f)&&alignment<-.85f&&gap>-4.f&&gap<70.f&&
           std::abs(across)<roadWidths[kind]*.5f)
            c.yielding=true;
        if(c.road||other.patrol())continue;
        const float clearance=(spec.length+vehicleSpec(other).length)*.5f+3.2f;
        if(!other.road&&other.direction==c.direction&&!other.contraflow&&alignment>.8f&&
           std::abs(across-lane*.5f)<lane*.61f) {
            if(gap>0.f&&gap<60.f&&other.speed<(c.emergency()?16.f:8.f)) {
                ++queue;
                nearest=std::min(nearest,gap);
                last=std::max(last,gap+clearance+5.f);
            }
            if(std::abs(gap)<clearance+std::max(0.f,other.speed-c.speed)*.8f)canMerge=false;
        }
        // Check the physical corridor as well as route progress, since cross-street cars
        // and cars on a repeated section of the route may share this road.
        const bool sameCorridor=std::abs(across+lane*.5f)<lane*.8f;
        if(gap>-12.f&&sameCorridor)opposing=true;
        if(gap>-3.f&&gap<45.f&&sameCorridor)immediate=true;
        if(!other.road&&other.contraflow&&std::abs(gap)<130.f&&std::abs(across)<lane*2.f)opposing=true;
    }
    const auto busDelta=trip.position-center;
    const float busGap=forwardGap(trip.position);
    if(busGap>-trip.bus.length&&busGap<140.f&&dot(busDelta,side)<.8f&&
       std::abs(dot(busDelta,side)+lane*.5f)<lane+trip.bus.width*.5f)opposing=true;
    if(busGap>-trip.bus.length&&busGap<34.f&&std::abs(dot(busDelta,side)+lane*.5f)<lane)
        immediate=true;
    const bool bypass=bypassShoulder(c,trip,center,front,target);
    if(c.contraflow) {
        if(canMerge&&((c.passEnd-c.progress)*c.direction<=0.f||immediate||c.yielding)) {
            c.contraflow=false;
            c.passCooldown=5.f;
        } else if(immediate)target=std::min(target,3.f);
        else target=std::min(target,c.emergency()?21.f:17.f);
    } else if(!c.emergency()&&!c.road&&!c.yielding&&!opposing&&c.passCooldown==0.f&&kind>=2&&kind<=3&&
              queue>=2&&nearest<29.f&&last<69.f&&c.audioId%5==0) {
        const float end=c.progress+c.direction*(last+21.f);
        const float direction=route_.heading(c.progress);
        const bool straight=end>0.f&&end<route_.distances.back()&&
            std::abs(angleDiff(direction,route_.heading(std::lerp(c.progress,end,.5f))))<.14f&&
            std::abs(angleDiff(direction,route_.heading(end)))<.14f;
        const bool crossing=std::any_of(crosswalks.begin(),crosswalks.end(),[&](const Crossing& crossing) {
            const float gap=forwardGap(crossing.center);
            return gap>0.f&&gap<last+23.f&&std::abs(dot(crossing.center-center,side))<10.f;
        });
        if(straight&&!crossing) {
            c.contraflow=true;
            c.passEnd=c.progress+c.direction*last;
        }
    }
    if(c.yielding&&!c.contraflow&&!bypass)target=std::min(target,1.3f);
    bool queued=false;
    auto consider=[&](Body bus) {
        if(trip.falling)return;
        const auto side=rightOf(front);
        const auto relative=bus.position-c.position;
        const float advance=dot(relative,front);
        const float gap=advance-reach(bus,front)-spec.length*.5f;
        queued=queued||(gap>=-.12f&&gap<7.5f&&std::abs(dot(relative,side))<reach(bus,side)+.18f&&
                        trip.speed<.4f&&c.speed<.7f&&!trip.doors);
        const float sideGap=std::abs(dot(relative,side));
        if(advance>0.f&&gap<lookAhead&&sideGap<reach(bus,side)+spec.width*.52f+.28f) {
            const auto velocity=heading(bus.yaw)*trip.signedSpeed()+trip.slideVelocity+
                rightOf(heading(bus.yaw))*trip.lateralSpeed;
            target=std::min(target,followingSpeed(gap,std::max(0.f,dot(velocity,front)),3.6f));
        }
    };
    for(const auto& electric:electricVehicles) {
        if(!electric.inService)continue;
        const auto offset=electric.body.position-c.position;
        const float advance=dot(offset,front);
        if(advance<=0.f||advance>lookAhead+electric.body.halfLength||
           std::abs(dot(offset,side))>spec.width*.5f+reach(electric.body,side)+.3f)continue;
        const float gap=advance-reach(electric.body,front)-spec.length*.5f;
        const float onward=electric.speed*dot(heading(electric.body.yaw),front);
        target=std::min(target,followingSpeed(gap,std::max(0.f,onward),4.8f));
    }
    consider(shape(trip));
    if(trip.bus.articulated())consider(trailerShape(trip));
    for(const auto& car:vehicles) {
        if(&car==&c||car.patrol()||car.detached||car.direction!=c.direction||car.road!=c.road)continue;
        float gap=(car.progress-c.progress)*c.direction-(spec.length+vehicleSpec(car).length)*.5f;
        if(gap<-.2f||gap>lookAhead||std::abs(car.laneOffset-c.laneOffset)>
           (spec.width+vehicleSpec(car).width)*.5f+.18f)continue;
        target=std::min(target,followingSpeed(gap,car.speed));
    }
    if(!c.road&&c.progress<0 && c.direction<0) target=std::min(5.5f,target);
    for(const auto& crossing:crosswalks) {
        if(!crossing.controlled)continue;
        const auto relative=crossing.center-c.position;
        const auto ahead=dot(relative,front);
        if(ahead>0.f&&ahead<lookAhead&&
           std::abs(dot(relative,side))<crossing.halfWidth+.2f&&
           std::abs(dot(crossing.along,front))>.70f&&crossing.red(trip.elapsed))
            target=std::min(target,followingSpeed(ahead-spec.length*.5f-crossing.stopOffset,0.f));
    }
    for(const auto& person:pedestrians) {
        if(person.phase!=WalkPhase::Cross||person.down>0.f)continue;
        const Point relative=person.position-c.position;
        const float gap=dot(relative,front)-spec.length*.5f;
        if(gap>-.4f&&gap<lookAhead&&std::abs(dot(relative,rightOf(front)))<spec.width*.5f+(person.dog?1.1f:.54f))
            target=std::min(target,followingSpeed(gap,0.f,5.2f));
    }
    updateHorn(c,queued,dt);
    const float change=std::clamp(target-c.speed,-8.6f*dt,2.1f*dt);
    c.braking=change<-.009f;
    c.speed=std::clamp(c.speed+change,0.f,c.wanted*1.25f);
    const auto previous=c;
    c.progress+=c.speed*c.direction*dt;
    c.slide=c.slide*std::exp(-dt*(.7f+c.speed*.12f));
    c.spinVelocity*=std::exp(-dt*3.4f);
    c.spin=std::clamp(c.spin+c.spinVelocity*dt,-1.34f,1.34f)*std::exp(-dt*(.8f+c.speed*.16f));
    position(c,dt);
    if(length(c.position-trip.position)<trip.bus.length+spec.length+6.f&&blockedByBus(shape(previous),shape(c),trip)) {
        c.position=previous.position;
        c.yaw=previous.yaw;
        c.progress=previous.progress;
        c.laneOffset=previous.laneOffset;
        c.speed=0.f;
        c.braking=true;
    }
}
std::optional<Point> Traffic::roadside(const Trip& trip) const {
    if(trip.speed>.65f||std::abs(trip.lateralSpeed)>.40f||length(trip.slideVelocity)>.45f||
       trip.tipped||trip.falling||trip.elevated)return {};
    const auto position=trip.position;
    const auto forward=heading(trip.yaw);
    float best=25.f,bestDistance=0.f;
    const WalkSpan* road=nullptr;
    for(int x=grid(position.x)-1;x<=grid(position.x)+1;++x)
        for(int z=grid(position.z)-1;z<=grid(position.z)+1;++z) {
            const auto cell=pedestrianCells.find(key(x,z));
            if(cell==pedestrianCells.end())continue;
            for(const auto& lane:cell->second.roads) {
                if(lane.elevated)continue;
                const float alignment=std::abs(dot(unit(lane.b-lane.a),forward));
                if(alignment<.34f)continue;
                const float distance=length(position-segmentPoint(position,lane.a,lane.b));
                const float score=distance+(1.f-alignment)*3.f;
                if(score<best){best=score;bestDistance=distance;road=&lane;}
            }
        }
    if(!road||bestDistance<std::max(1.65f,road->halfWidth-(lanesPerDirection(road->kind)==2?1.55f:2.05f))||
       bestDistance>road->halfWidth+11.f)return {};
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
    visit.walkingSpeed=std::lerp(2.65f,3.7f,std::clamp((length(driver-door)-8.f)/24.f,0.f,1.f));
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
        unit.braking=true;
        advancePatrol(unit,trip,unit.yaw,std::max(0.f,unit.speed-9.f*dt),dt);
    }
    auto& officer=visit.officer;
    const auto delta=visit.walk[visit.next]-officer.position;
    const auto distance=length(delta);
    if(distance>.065f) {
        officer.yaw=angle(delta);
        officer.position=officer.position+unit(delta)*std::min(distance,visit.walkingSpeed*dt);
        officer.step+=dt*visit.walkingSpeed*4.8f;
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
        citationCount=0;citation=Violation::None;airSupport.reset();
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
    const auto wanted=patrolsFor(citationCount);
    responseTime-=dt;
    if(count<wanted&&responseTime<=0.f) {
        Vehicle car;
        car.kind=VehicleKind::Patrol;car.paint={218,224,225,255};
        car.speed=11.f;car.wanted=44.f;
        car.progress=trip.progress-52-count*12;
        car.direction=1;car.audioId=++nextVehicleId;
        position(car);
        if(count==0&&history.size()>10) {
            const auto first=history.size()>14?history.size()-14:0;
            pursuit.assign(history.begin()+static_cast<std::ptrdiff_t>(first),history.end());
            car.position=pursuit.front();
            pursuit.pop_front();
            car.yaw=angle(pursuit.front()-car.position);
        }
        if(length(car.position-trip.position)<trip.bus.length*.5f+14.f) {
            car.yaw=trip.yaw;
            car.position=trip.position-heading(car.yaw)*(trip.bus.length*.5f+32.f+count*8.f);
        }
        const auto origin=car.position;
        const auto direction=heading(car.yaw);
        std::optional<Point> spawnPoint;
        for(float back:{0.f,8.f,16.f,24.f}) {
            for(float offset:{0.f,3.8f,-3.8f}) {
                Body candidate=shape(car);
                candidate.position=origin-direction*back+rightOf(direction)*offset;
                candidate.halfLength+=.42f;
                candidate.halfWidth+=.22f;
                if(std::none_of(vehicles.begin(),vehicles.end(),[&](const Vehicle& other) {
                    return length(other.position-candidate.position)<13.f&&overlap(candidate,shape(other)).overlap>0.f;
                })) {
                    spawnPoint=candidate.position;
                    break;
                }
            }
            if(spawnPoint)break;
        }
        responseTime=spawnPoint?3.3f:.85f;
        if(spawnPoint) {
            car.position=*spawnPoint;
            vehicles.push_back(car);
            policeState=Police::Following;
        }
    }
    if(policeState!=Police::Following)return;
    if(citationCount>=helicopterThreshold) {
        if(!airSupport)airSupport=trip.position-heading(trip.yaw)*185.f;
        const auto target=trip.position-heading(trip.yaw)*28.f+rightOf(heading(trip.yaw))*37.f;
        const auto delta=target-*airSupport;
        *airSupport=*airSupport+unit(delta)*std::min(length(delta),45.f*dt);
    }
    const auto shoulder=roadside(trip);
    const Vehicle* parked=nullptr;
    float nearest=trip.bus.length*.5f+14.f;
    unsigned order=0;
    for(auto& police:vehicles) {
        if(!police.patrol()||police.detached||police.departure>0.f)continue;
        const auto rank=order++;
        const auto forward=heading(trip.yaw);
        const auto side=rightOf(forward);
        const auto distance=length(trip.position-police.position);
        const bool blockedNearShoulder=shoulder&&police.pursuitDelay>5.5f&&distance<68.f;
        if(shoulder&&police.speed<.85f&&(distance<nearest||(!parked&&blockedNearShoulder))) {
            nearest=distance;
            parked=&police;
        }
        Point waypoint=trip.position;
        if(shoulder) {
            const auto across=rightOf(*shoulder);
            waypoint=trip.position-*shoulder*(trip.bus.length*.5f+4.8f+rank*7.5f);
            const auto parking=waypoint-police.position;
            const float lengthwise=dot(parking,*shoulder);
            const float offset=dot(parking,across);
            if(lengthwise>13.f&&std::abs(offset)>1.25f) {
                const float advance=police.pursuitDelay>1.8f?1.5f:4.5f;
                waypoint=police.position+*shoulder*advance+across*offset;
            }
        } else if(distance<130.f&&citationCount>=blockThreshold) {
            const float flank=rank%2?1.f:-1.f;
            const auto relative=police.position-trip.position;
            const float advance=dot(relative,forward);
            const float clearance=trip.bus.cabLength()*.5f+vehicleSpec(police).length*.5f;
            const bool intercept=rank%3==0;
            if(police.tactic==2&&advance<-(trip.bus.length+18.f))police.tactic=0;
            if(intercept&&police.tactic==0&&advance>clearance+11.f)police.tactic=1;
            if(intercept&&police.tactic==1&&std::abs(dot(relative,side))<.8f) {
                police.tactic=2;
                police.blockYaw=trip.yaw;
                police.blockPoint=police.position+forward*std::clamp(police.speed*police.speed/17.f+2.f,7.f,27.f);
            }
            if(intercept&&police.tactic==2) {
                waypoint=police.blockPoint;
                if(advance>clearance+34.f&&trip.speed<.7f)police.tactic=0;
            } else if(intercept&&police.tactic==1) {
                waypoint=trip.position+forward*(clearance+13.f+trip.speed*.7f);
            } else {
                const float lateralGap=(trip.bus.width+vehicleSpec(police).width)*.5f+(citationCount>=closeBlockThreshold?.25f:.60f);
                const float offset=intercept?5.8f:lateralGap;
                waypoint=trip.position+forward*(intercept?clearance+22.f:3.f)+side*(flank*offset);
                if(advance< -trip.bus.cabLength()*.48f&&std::abs(dot(relative,side)-flank*offset)>1.4f)
                    waypoint=police.position+forward*7.f+side*(flank*offset-dot(relative,side));
            }
            if(distance<28.f&&citationCount>=loudspeakerThreshold)police.hornTime=std::max(police.hornTime,.15f);
        } else {
            police.tactic=0;
            waypoint=trip.position-forward*(trip.bus.length*.5f+8.f)+side*(rank%2?3.5f:-3.5f);
            if(rank==0) {
                while(!pursuit.empty()&&(length(pursuit.front()-police.position)<5.f||
                      dot(pursuit.front()-police.position,heading(police.yaw))<0.f))pursuit.pop_front();
                if(!pursuit.empty()&&police.pursuitDelay<2.2f)waypoint=pursuit.front();
            }
        }
        if(!shoulder&&police.tactic!=2&&police.pursuitDelay>1.8f) {
            const auto relative=police.position-trip.position;
            const float flank=(rank%2?1.f:-1.f)*(std::fmod(police.pursuitDelay,7.f)<3.5f?1.f:-1.f);
            const float across=dot(relative,side);
            waypoint=police.position+forward*5.5f+side*(flank*7.3f-across);
        }
        const float gap=length(waypoint-police.position);
        const float steering=angleDiff(police.yaw,!shoulder&&police.tactic==2?police.blockYaw:angle(waypoint-police.position));
        const float nextYaw=police.yaw+std::clamp(steering,-2.2f*dt,2.2f*dt);
        const float parkedRadius=trip.bus.length*.5f+(shoulder?6.5f:8.f);
        float target=0.f;
        if(shoulder&&gap>2.8f&&distance>=parkedRadius) {
            target=std::clamp(gap*.85f,1.4f,11.f)*std::max(.28f,1.f-std::abs(steering)*.53f);
        } else if(!shoulder&&(trip.speed>=.65f||distance>=parkedRadius)) {
            const float reserve=distance<130.f?(rank%3==0?3.5f:2.f):13.f;
            target=std::min(std::clamp(trip.speed+(gap-reserve)*.85f,0.f,police.wanted),
                            police.wanted-36.f*std::min(1.f,std::abs(steering)));
        }
        if(!shoulder&&police.tactic==2) {
            const float distanceLeft=dot(waypoint-police.position,heading(police.blockYaw));
            target=std::min(police.speed,std::sqrt(15.f*std::max(0.f,distanceLeft-.4f)));
        }
        const auto axis=heading(nextYaw),lateral=rightOf(axis);
        auto giveSpace=[&](Body ahead,float speed) {
            const auto delta=ahead.position-police.position;
            const auto forwardGap=dot(delta,axis);
            const float crossGap=std::abs(dot(delta,lateral));
            if(forwardGap<=0||crossGap>reach(ahead,lateral)+vehicleSpec(police).width*.5f+.20f)return;
            const float clear=forwardGap-reach(ahead,axis)-vehicleSpec(police).length*.5f;
            target=std::min(target,followingSpeed(clear,std::max(0.f,speed*dot(heading(ahead.yaw),axis)),4.8f));
        };
        giveSpace(shape(trip),trip.signedSpeed());
        if(trip.bus.articulated())giveSpace(trailerShape(trip),trip.signedSpeed());
        for(const auto& other:vehicles)
            if(&police!=&other&&length(other.position-police.position)<65.f)
                giveSpace(shape(other),other.detached?0.f:other.speed);
        const bool heldUp=(shoulder||police.tactic!=2)&&distance>trip.bus.length+9.f&&police.speed<1.6f;
        police.pursuitDelay=heldUp?police.pursuitDelay+dt:std::max(0.f,police.pursuitDelay-dt*3.f);
        if(heldUp&&!shoulder&&std::fmod(police.pursuitDelay,6.f)>4.4f) {
            auto reversing=shape(police);
            reversing.position=reversing.position-heading(police.yaw)*(2.2f*dt);
            const bool room=std::none_of(vehicles.begin(),vehicles.end(),[&](const Vehicle& other) {
                return &police!=&other&&length(other.position-reversing.position)<12.f&&
                    overlap(reversing,shape(other)).overlap>0.f;
            });
            if(room&&!blockedByBus(shape(police),reversing,trip)) {
                police.position=reversing.position;
                police.speed=0.f;
                police.braking=true;
                continue;
            }
        }
        police.braking=police.speed>target+.3f;
        advancePatrol(police,trip,nextYaw,police.speed+std::clamp(target-police.speed,-11.f*dt,6.1f*dt),dt);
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
        const bool signal=car.emergency()||(car.patrol()&&car.departure<=0.f&&policeState!=Police::Checking);
        const float siren=signal&&!car.detached?
            std::clamp(1.0f-distance/180.f,0.f,.85f):0.f;
        if(horn<=0&&siren<=0)continue;
        const float mass=vehicleSpec(car).mass;
        const float pitch=(mass>3800?276.f:mass<700?592.f:426.f)+float(car.audioId%17)*3.1f;
        const float pan=dot(car.position-ear,right)/std::max(3.f,distance);
        output[count++]={horn,siren,pitch,float(car.audioId%19)*.36f,car.audioId,pan};
    }
    return count;
}
bool Crossing::red(float time) const {return controlled&&std::fmod(time+phase,41.f)>=(pedestrian?22.f:17.f);}
bool Crossing::walk(float time) const {
    const float cycle=std::fmod(time+phase,41.f);
    const float clearance=(2.f*halfWidth+3.2f)/1.56f+.6f;
    return pedestrian&&(!controlled||(cycle>=22.f&&cycle<41.f-clearance));
}
void Traffic::cite(Violation reason) {
    citation=reason;
    ++citationCount;
    if(policeState==Police::None&&patrolsFor(citationCount)>0) {
        policeState=Police::EnRoute;
        responseTime=5.5f;
    }
}
bool Traffic::onCarriageway(Point point) const {
    const auto cell=pedestrianCells.find(key(grid(point.x),grid(point.z)));
    if(cell==pedestrianCells.end())return false;
    return std::any_of(cell->second.roads.begin(),cell->second.roads.end(),[&](const WalkSpan& road) {
        return !road.elevated&&length(point-segmentPoint(point,road.a,road.b))<road.halfWidth;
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

void Traffic::spawnPedestrians(const Trip& trip,int walkers,float nearDistance) {
    constexpr std::size_t population=140;
    const auto p=trip.position;
    std::array<unsigned,8> sectors{};
    const auto sector=[&](Point point) {
        const float bearing=angle(point-p)+Pi;
        return std::clamp(int(bearing*(8.f/(2.f*Pi))),0,7);
    };
    for(const auto& person:pedestrians)++sectors[sector(person.position)];
    for(std::size_t i=0;i<crosswalks.size()&&pedestrians.size()<population;++i) {
        const auto& crossing=crosswalks[i];
        if(!crossing.pedestrian||length(crossing.center-p)>190||length(crossing.center-p)<nearDistance||std::any_of(pedestrians.begin(),pedestrians.end(),
            [i](const StreetPerson& person){return person.phase!=WalkPhase::AlongPath&&person.crossing==i;}))continue;
        const auto side=rightOf(crossing.along)*(random()<.5f?-1.f:1.f);
        const auto curb=crossing.center+side*(crossing.halfWidth+1.18f);
        const auto farCurb=crossing.center-side*(crossing.halfWidth+1.18f);
        if(!clearFootpath(curb,curb)||!clearFootpath(farCurb,farCurb))continue;
        auto from=curb+crossing.along*(2.f+random()*5.f);
        auto exit=farCurb-crossing.along*(4.f+random()*7.f);
        if(!clearFootpath(from,curb))from=curb;
        if(!clearFootpath(farCurb,exit))exit=farCurb;
        pedestrians.push_back({from,curb,farCurb,exit,{},angle(curb-from),0,0,unsigned(random()*1000),i,WalkPhase::Approach});
        pedestrians.back().dog=pedestrians.back().style%81==0;
    }
    if(pedestrians.size()>=population)return;
    for(const auto& stop:route_.stops) {
        if(length(stop.road-trip.position)>90.f)continue;
        const auto axis=heading(route_.heading(stop.at));
        const auto curb=stop.shelter(axis);
        const auto from=curb+axis*(random()<.5f?-1.f:1.f)*(8.f+random()*10.f);
        if(length(from-p)<nearDistance||!clearFootpath(from,curb)||
           std::any_of(pedestrians.begin(),pedestrians.end(),[&](const StreetPerson& person) {
               return length(person.position-from)<2.1f;
           }))continue;
        pedestrians.push_back({from,{},curb,{},{},angle(curb-from),0,0,unsigned(random()*1000),0,WalkPhase::AlongPath});
        break;
    }
    const int attempts=walkers*18;
    for(int attempt=0;attempt<attempts&&walkers>0&&pedestrians.size()<population;++attempt) {
        const float angleAround=random()*2.f*Pi;
        const auto search=p+heading(angleAround)*(nearDistance+random()*(223.f-nearDistance));
        const auto part=sector(search);
        if(sectors[part]>23)continue;
        const auto cell=pedestrianCells.find(key(grid(search.x),grid(search.z)));
        if(cell==pedestrianCells.end()||cell->second.paths.empty())continue;
        const auto& paths=cell->second.paths;
        const auto& path=paths[std::size_t(random()*paths.size())];
        const float span=length(path.b-path.a);
        if(span<4.2f)continue;
        const auto direction=(path.b-path.a)*(1.f/span);
        const float journey=std::min(span-.4f,16.f+random()*33.f);
        Point from=path.a+direction*(.2f+random()*(span-.4f-journey)),to=from+direction*journey;
        if(random()<.5f)std::swap(from,to);
        if(length(from-p)>223.f||length(from-p)<nearDistance||!clearFootpath(from,to))continue;
        if(std::any_of(pedestrians.begin(),pedestrians.end(),
                       [&](const StreetPerson& person){return length(person.position-from)<2.2f;}))continue;
        StreetPerson person{from,{},to,{},{},angle(to-from),0,0,unsigned(random()*1000),0,WalkPhase::AlongPath};
        const auto choice=random();
        person.activity=choice<.11f?StreetActivity::Carry:choice<.21f?StreetActivity::Phone:
                        choice<.25f?StreetActivity::Smoke:choice<.30f?StreetActivity::Photo:
                        choice<.36f?StreetActivity::Umbrella:StreetActivity::Walk;
        person.dog=random()<.045f;
        if(choice>.91f&&clearFootpath(from-Point{1.4f,0},from+Point{1.4f,0})&&
           clearFootpath(from-Point{0,1.4f},from+Point{0,1.4f})) {
            person.activity=StreetActivity::Breakdance;
            person.finish=from;
        }
        pedestrians.push_back(person);
        ++sectors[part];
        --walkers;
        if(person.activity!=StreetActivity::Breakdance&&random()<.24f&&pedestrians.size()<population) {
            const auto groupSide=rightOf(direction)*.72f;
            if(clearFootpath(from+groupSide,to+groupSide)) {
                pedestrians.back().activity=StreetActivity::Talk;
                person.position=from+groupSide;person.finish=to+groupSide;
                person.activity=StreetActivity::Talk;person.style=unsigned(random()*1000);person.dog=false;
                pedestrians.push_back(person);
            }
        }
    }
}

const Crossing* Traffic::approachingSignal(const Trip& trip) const {
    if(trip.falling)return nullptr;
    const auto forward=heading(trip.yaw);
    const auto nose=trip.position+forward*(trip.bus.cabLength()*.487f);
    const Crossing* nearest=nullptr;
    float best=145.f;
    for(const auto& signal:crosswalks) {
        if(!signal.controlled)continue;
        const float alignment=dot(signal.along,forward);
        if(std::abs(alignment)<.54f)continue;
        const auto approach=signal.along*(alignment<0.f?-1.f:1.f);
        const auto delta=signal.center-nose;
        const auto ahead=dot(delta,approach);
        const auto lateral=std::abs(dot(delta,rightOf(approach)));
        if(ahead< -4.f||ahead>std::clamp(68.f+trip.speed*2.f,68.f,120.f)||
           lateral>signal.halfWidth+2.7f+std::max(0.f,ahead)*.105f)continue;
        const auto score=std::abs(ahead-signal.stopOffset)+lateral*2.7f+(1.f-std::abs(alignment))*24.f;
        if(score>=best)continue;
        nearest=&signal;
        best=score;
    }
    return nearest;
}

void Traffic::checkSignals(const Trip& trip,float dt) {
    const auto forward=heading(trip.yaw);
    const auto nose=trip.position+forward*(trip.bus.cabLength()*.487f);
    const auto before=previousNose;
    previousNose=trip.elevated||trip.falling?std::nullopt:std::optional<Point>{nose};
    if(!before||!previousNose||trip.signedSpeed()<1.25f||dt<=0.f)return;
    const auto travel=nose-*before;
    if(length(travel)>std::max(2.f,trip.speed*dt*2.f)||dot(travel,forward)<dt*.8f)return;
    for(const auto& crossing:crosswalks) {
        if(!crossing.controlled||length(nose-crossing.center)>crossing.stopOffset+crossing.halfWidth+4.f)continue;
        const float alignment=dot(crossing.along,forward);
        if(std::abs(alignment)<.77f)continue;
        const auto approach=crossing.along*(alignment>0.f?1.f:-1.f);
        const auto line=crossing.center-approach*crossing.stopOffset;
        const float oldSide=dot(*before-line,approach),newSide=dot(nose-line,approach);
        if(oldSide>=0.f||newSide<0.f)continue;
        const float crossedAt=-oldSide/(newSide-oldSide);
        const auto hit=*before+travel*crossedAt;
        if(std::abs(dot(hit-line,rightOf(approach)))>=crossing.halfWidth-.15f)continue;
        if(crossing.red(std::max(0.f,trip.elapsed-dt*(1.f-crossedAt)))) {
            cite(Violation::RedLight);
            break;
        }
    }
}

void Traffic::updatePeople(const Trip& trip,float dt) {
    const auto forward=heading(trip.yaw);
    peopleTimer-=dt;
    if(peopleTimer<=0.f) {
        spawnPedestrians(trip,peopleTimer<-1.f?28:3,peopleTimer<-1.f?13.f:83.f);
        peopleTimer=.42f;
    }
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
            const float pace=person.phase==WalkPhase::Cross?1.56f:1.26f+float(person.style%11)*.043f;
            const auto next=person.position+unit(difference)*std::min(distance,pace*dt);
            Body crossingPerson{next,person.yaw,.26f,.26f};
            auto bus=shape(trip);
            bus.halfWidth+=.40f;
            bus.halfLength+=.50f;
            const auto displacement=forward*(trip.signedSpeed()*.85f);
            auto approach=bus;
            approach.position=bus.position+displacement*.5f;
            approach.halfLength+=length(displacement)*.5f;
            const auto trailer=trailerShape(trip);
            if(!trip.falling&&!trip.elevated&&
                (overlap(approach,crossingPerson).overlap>0.f||
                 (trip.bus.articulated()&&overlap(trailer,crossingPerson).overlap>0.f))) {
                person.step=0.f;
            } else if(person.phase!=WalkPhase::Cross&&onCarriageway(next)) {
                person.phase=WalkPhase::AlongPath;
                person.finish=person.position;
            } else {
                const float turn=angleDiff(person.yaw,angle(difference));
                person.yaw+=std::clamp(turn,-dt*5.2f,dt*5.2f);
                const float walked=length(next-person.position);
                person.position=next;
                person.step=std::fmod(person.step+walked*4.85f,6.2831853f);
            }
        } else {
            person.step=0.f;
            person.idleTime+=dt;
        }
        if(trip.elevated||trip.falling||trip.speed<.75f||length(person.position-trip.position)>trip.bus.length+1.f)continue;
        const Body body{person.position,person.yaw,.24f,.24f};
        auto hit=overlap(shape(trip),body);
        if(trip.bus.articulated()) {
            const auto rear=overlap(trailerShape(trip),body);
            if(rear.overlap>hit.overlap)hit=rear;
        }
        const auto motion=forward*trip.signedSpeed()+trip.slideVelocity;
        if(hit.overlap<=0.f||-dot(motion,hit.normal)<.65f)continue;
        person.down=dt;
        person.velocity=forward*std::clamp(trip.signedSpeed()*.34f,-7.f,7.f);
        cite(Violation::Pedestrian);
    }
    std::erase_if(pedestrians,[&](const StreetPerson& person) {
        if(person.down>10.f||length(person.position-trip.position)>248.f)return true;
        if(person.down>0)return false;
        const float wait=person.activity==StreetActivity::Breakdance?26.f:2.5f;
        return person.idleTime>wait&&length(person.position-trip.position)>75.f&&
            ((person.phase==WalkPhase::AlongPath&&length(person.finish-person.position)<.065f)||
             (person.phase==WalkPhase::Leave&&length(person.exit-person.position)<.065f));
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
    const bool newTrafficCollision=car&&!car->patrol()&&!car->detached&&car->sinceBusContact>=1.5f;
    if(car)car->sinceBusContact=0.f;
    const auto hisHeading=car?heading(car->yaw):Point{};
    const auto playerMotion=heading(rearHit?trip.trailerYaw:trip.yaw)*trip.signedSpeed()+trip.slideVelocity;
    const auto relative=playerMotion-(car?(car->detached?car->momentum:hisHeading*car->speed)+angular(car->spinVelocity,hit.point-car->position):Point{});
    const float approach=-dot(relative,hit.normal);
    const float myMass=trip.bus.mass;
    const float hisMass=car?vehicleSpec(*car).mass*(car->patrol()?1.28f:1.f):1e10f;
    const float share=hisMass/(myMass+hisMass);
    const auto leverA=cross(hit.point-(rearHit?trip.trailerPosition():trip.position),hit.normal);
    const auto inertiaA=moment(myMass,trip.bus.width,trip.bus.cabLength());
    const auto leverB=car?cross(hit.point-car->position,hit.normal):0.f;
    const auto inertiaB=car?moment(hisMass,vehicleSpec(*car).width,vehicleSpec(*car).length):1e10f;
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
        if(newTrafficCollision&&-dot(playerMotion,hit.normal)>.90f)cite(Violation::Collision);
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
        if(movableProp(*feature)) {
            const auto* motion=propMotion(feature);
            const auto center=pts.front()+(motion?motion->displacement:Point{});
            const float width=feature->kind==1?.17f:feature->kind==4?.86f:feature->kind==21?1.2f:.58f;
            const float depth=feature->kind==1?.17f:.55f;
            const Body fixture{center,motion?motion->yaw:0.f,width,depth};
            auto hit=overlap(shape(trip),fixture);
            if(trip.bus.articulated()) {
                const auto tail=overlap(trailerShape(trip),fixture);
                if(tail.overlap>hit.overlap)hit=tail;
            }
            if(hit.overlap<=0.f)continue;
            const auto travel=heading(trip.yaw)*trip.signedSpeed()+trip.slideVelocity;
            const float closing=-dot(travel,hit.normal);
            if(closing>1.8f&&(!motion||motion->tilt<1.35f)) {
                auto& state=movedProps[feature];
                const auto push=hit.normal*-1.f;
                state.yaw=angle(push);
                state.velocity=push*std::min(5.f,closing*.39f);
                state.angularSpeed=std::min(6.f,closing*.66f);
                state.displacement=state.displacement+push*(hit.overlap+.04f);
                trip.applyContact({},hit.normal*std::min(.78f,closing*.09f),0.f);
                trip.shake=std::max(trip.shake,.16f);
            } else if(!motion||motion->tilt<.9f)resolve(trip,fixture,nullptr);
            continue;
        }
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
        const auto sa=vehicleSpec(a),sb=vehicleSpec(b);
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
                if(closing>.24f)vehicleImpact(car,hit.normal*(closing*vehicleSpec(car).mass*1.13f),hit.point);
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

void Traffic::relocate(const Trip& trip) {
    if(policeState!=Police::None){
        if(policeState!=Police::EnRoute)responseTime=2.f;
        policeState=Police::EnRoute;
    }
    seedTraffic(trip.progress);
    inspection.reset();
    airSupport.reset();
    stopTime=0.f;
    history.clear();
    pursuit.clear();
    pedestrians.clear();
    peopleTimer=-2.f;
    lastPlayer=trip.position;
    previousNose.reset();
}
void Traffic::update(Trip& trip,float dt,const World* world) {
    incidentCooldown=std::max(0.0f,incidentCooldown-dt);
    crossingTimer-=dt;
    const bool relocated=lastPlayer.x<1e5f&&length(trip.position-lastPlayer)>92;
    lastPlayer=trip.position;
    if(relocated)relocate(trip);
    if(history.empty()||length(history.back()-trip.position)>4.4f) {
        history.push_back(trip.position);
        if(history.size()>90)history.pop_front();
        if(policeState==Police::Following&&pursuit.size()<100)pursuit.push_back(trip.position);
    }
    checkSignals(trip,dt);
    if(crossingTimer<=0){spawnCrossing(trip);crossingTimer=5.1f;}
    updateElectric(trip,dt);
    for(auto& car:vehicles)move(car,trip,dt);
    patrol(trip,dt);
    for(auto& car:vehicles) {
        car.chaseFlash=std::max(0.f,car.chaseFlash-dt);
        if(citationCount<chaseFireThreshold||policeState!=Police::Following||!car.patrol()||car.detached||
           car.departure>0.f||trip.righting()||trip.falling||trip.speed<1.6f||
           length(car.position-trip.position)>24.f)continue;
        car.chaseEventDelay-=dt;
        if(car.chaseEventDelay<=0.f) {
            car.chaseEventDelay=3.0f+random()*2.8f;
            car.chaseFlash=.16f;
            trip.damage=std::min(1.f,trip.damage+.012f);
            trip.shake=std::max(trip.shake,.10f);
        }
    }

    for(auto& car:vehicles) {
        car.sinceBusContact=std::min(2.f,car.sinceBusContact+dt);
        const float size=(vehicleSpec(car).length+trip.bus.length)*.56f+(trip.bus.articulated()?5.4f:1.25f);
        if(trip.falling||length(car.position-trip.position)>=size)continue;
        if(world&&trip.heightKnown&&std::abs(trip.height-world->surfaceHeight(car.position,!car.road))>2.65f)continue;
        resolve(trip,shape(car),&car);
    }
    if(!trip.falling)for(const auto& electric:electricVehicles) {
        if(!electric.inService||length(electric.body.position-trip.position)>trip.bus.length+9.f)continue;
        if(world&&trip.heightKnown&&std::abs(trip.height-world->surfaceHeight(electric.body.position,true))>2.65f)continue;
        resolve(trip,electric.body,nullptr);
    }
    wreckContacts();
    for(auto& [feature,state]:movedProps) {
        state.displacement=state.displacement+state.velocity*dt;
        state.velocity=state.velocity*std::exp(-dt*3.1f);
        state.tilt=std::min(1.54f,state.tilt+state.angularSpeed*dt);
        if(state.tilt>=1.54f)state.angularSpeed=0.f;
    }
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
            spawn(pos,direction,&trip);
    }
}
