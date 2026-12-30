#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

#include <stdexcept>

float length(Point v) { return std::hypot(v.x,v.z); }
float dot(Point a,Point b) { return a.x*b.x+a.z*b.z; }
Point unit(Point v) { float n=length(v); return n>1e-4f?v*(1/n):Point{0,1}; }
Point rightOf(Point v) { return {-v.z,v.x}; }
float angleDiff(float from,float to) { return std::remainder(to-from,6.28318530718f); }
bool Bounds::touches(Bounds b) const { return left<=b.right && right>=b.left && top<=b.bottom && bottom>=b.top; }
bool Bounds::contains(Point p) const { return p.x>=left&&p.z>=top&&p.x<=right&&p.z<=bottom; }

namespace {
Bounds bounds(const std::vector<Point>& points) {
    Bounds b{points.front().x,points.front().z,points.front().x,points.front().z};
    for (auto p:points) {
        b.left=std::min(b.left,p.x); b.right=std::max(b.right,p.x);
        b.top=std::min(b.top,p.z); b.bottom=std::max(b.bottom,p.z);
    }
    return b;
}
class Reader {
    std::span<const unsigned char> data;
public:
    explicit Reader(std::span<const unsigned char> bytes):data(bytes) {}
    void bytes(char* answer,std::size_t size) {
        if(size>data.size())throw std::runtime_error("Incomplete map file.");
        std::memcpy(answer,data.data(),size);
        data=data.subspan(size);
    }
    template<class T> T get() { T answer{};bytes(reinterpret_cast<char*>(&answer),sizeof answer);return answer; }
    std::size_t count(std::size_t max=2'000'000) {
        auto n=get<std::uint32_t>();
        if(n>max)throw std::runtime_error("Invalid map record count.");
        return n;
    }
    std::string text() {
        std::string value(count(4096),'\0');
        bytes(value.data(),value.size());
        return value;
    }
    Point point() { return {get<float>(),get<float>()}; }
    std::vector<Point> shape() {
        std::vector<Point> points(count());
        for(auto& p:points)p=point();
        return points;
    }
    std::vector<Feature> layer() {
        std::vector<Feature> shapes;
        const auto n=count();
        shapes.reserve(n);
        for(std::size_t i=0;i<n;++i) {
            Feature f;
            f.kind=get<std::uint8_t>();f.detail=get<std::uint8_t>();f.height=get<float>();f.points=shape();
            if(f.points.empty())continue;
            f.bounds=bounds(f.points);shapes.push_back(std::move(f));
        }
        return shapes;
    }
};
}

Map::Map(std::span<const unsigned char> bytes) {
    Reader in(bytes);
    char signature[8];in.bytes(signature,8);
    if(std::memcmp(signature,"NKZMAP03",8)!=0)throw std::runtime_error("Unsupported map data.");
    terrain.x=in.get<int>();terrain.z=in.get<int>();terrain.step=in.get<int>();
    terrain.width=in.get<int>();terrain.height=in.get<int>();
    if(terrain.step<1||terrain.width<2||terrain.height<2||terrain.width>2000||terrain.height>2000)
        throw std::runtime_error("Invalid terrain dimensions.");
    terrain.samples.resize(static_cast<std::size_t>(terrain.width)*terrain.height);
    in.bytes(reinterpret_cast<char*>(terrain.samples.data()),terrain.samples.size()*sizeof(std::int16_t));
    land=in.layer();water=in.layer();roads=in.layer();localLand=in.layer();localWater=in.layer();
    localRoads=in.layer();buildings=in.layer();props=in.layer();
    labels.resize(in.count(4000));
    for(auto& label:labels) {label.name=in.text();label.point=in.point();}
    routes.resize(in.count(40));
    for(auto& r:routes) {
        r.number=in.text();r.start=in.text();r.end=in.text();r.description=in.text();
        r.shape=in.shape();
        if(r.shape.size()<2)throw std::runtime_error("Route has no road geometry.");
        r.bounds=bounds(r.shape);
        r.distances.resize(r.shape.size());
        for(std::size_t i=1;i<r.shape.size();++i)r.distances[i]=r.distances[i-1]+length(r.shape[i]-r.shape[i-1]);
        r.stops.resize(in.count(500));
        for(auto& s:r.stops)s={in.text(),in.get<float>(),in.point(),in.point()};
        r.streets.resize(in.count(1800));
        for(auto& s:r.streets)s={in.get<float>(),in.text()};
        if(r.stops.size()<2||r.shape.size()<2)throw std::runtime_error("Incomplete route data.");
    }
    if(routes.empty())throw std::runtime_error("No routes in the map.");
}

float Terrain::at(Point p) const {
    const float fx=std::clamp((p.x-x)/step,0.0f,float(width-1)-.001f);
    const float fz=std::clamp((p.z-z)/step,0.0f,float(height-1)-.001f);
    const int ix=int(fx),iz=int(fz);
    const auto offset=iz*width+ix;
    return std::lerp(std::lerp(samples[offset],samples[offset+1],fx-ix),std::lerp(samples[offset+width],samples[offset+width+1],fx-ix),fz-iz)*.25f;
}
std::size_t Route::segment(float distance) const {
    auto upper=std::upper_bound(distances.begin(),distances.end(),distance);
    return std::size_t(std::clamp(upper-distances.begin()-1,std::ptrdiff_t{},std::ptrdiff_t(shape.size()-2)));
}
Point Route::point(float at) const {
    at=std::clamp(at,0.0f,distances.back());
    const auto i=segment(at);
    float t=(at-distances[i])/std::max(.0001f,distances[i+1]-distances[i]);
    return shape[i]+(shape[i+1]-shape[i])*t;
}
float Route::heading(float at,float smoothing) const {
    Point v=point(at+smoothing)-point(at-smoothing);
    return std::atan2(v.x,v.z);
}
float Route::nearest(Point p,float near,float range) const {
    float best=near, min=1e20f;
    for(std::size_t i=segment(near-range), end=segment(near+range);i<=end;++i) {
        const Point a=shape[i],d=shape[i+1]-a;
        auto t=std::clamp(dot(p-a,d)/std::max(.0001f,dot(d,d)),0.0f,1.0f);
        const Point e=p-(a+d*t);
        if(dot(e,e)>=min)continue;
        min=dot(e,e);best=std::lerp(distances[i],distances[i+1],t);
    }
    return best;
}
std::string Route::street(float at) const {
    auto p=std::upper_bound(streets.begin(),streets.end(),at,[](float n,const Street& s){return n<s.at;});
    return p==streets.begin()?"Новокузнецк":std::prev(p)->name;
}

const Bus buses[3] = {
    {"ЛиАЗ-5292","Большой низкопольный","liaz.jpg",11.99f,68,1.55f,108,{35,104,181,255},{132,162,183,255},{34,111,190,255}},
    {"Volgabus 5270","Большой низкопольный","volga.jpg",11.96f,70,1.65f,102,{220,224,220,255},{224,228,228,255},{49,103,159,255}},
    {"ПАЗ «Вектор NEXT»","Автобус среднего класса","paz.jpg",8.8f,73,1.88f,53,{199,213,218,255},{221,226,228,255},{31,103,174,255}},
};

Trip::Trip(const Route& r,const Bus& b,bool assistMode):route(r),bus(b),position(r.shape.front()),yaw(r.heading(0)),assist(assistMode) {
    position=position+rightOf({std::sin(yaw),std::cos(yaw)})*1.8f;
}
const Stop& Trip::stop() const { return route.stops[index]; }
float Trip::remaining() const { return stop().at-progress; }
bool Trip::atStop() const { return std::abs(remaining())<16 && length(position-stop().road)<22 && speed<.55f; }
int Trip::queued() const {
    if(index==int(route.stops.size())-1)return 0;
    return index==0?9:2+(index*13+std::stoi(route.number))%10;
}
int Trip::alightCount() const {
    return index==int(route.stops.size())-1?passengers:std::min(passengers,index?1+(index*5)%7:0);
}
std::string Trip::toggleDoors() {
    if(doors) {
        if(exchanging)return "Дождитесь окончания посадки и высадки.";
        doors=false;
        if(!ready)return {};
        ready=false;parked=false;
        if(index+1==int(route.stops.size()))finished=true;
        else ++index;
    } else {
        if(!atStop())return speed>=.55f?"Сначала остановите автобус.":"Подъедьте к посадочной площадке.";
        speed=0;doors=true;exchangeTimer=.55f;exchanging=true;ready=false;
        totalOff=remainingOff=alightCount();
        totalOn=remainingOn=std::min(queued(),bus.capacity-passengers+remainingOff);
    }
    return {};
}
bool Trip::recover() {
    if(doors||finished)return false;
    progress=std::max(0.0f,stop().at-11);
    yaw=route.heading(progress);
    position=route.point(progress)+rightOf({std::sin(yaw),std::cos(yaw)})*1.8f;
    speed=lane=collisionYaw=shake=0;slideVelocity=collisionOffset={};missed=false;
    return true;
}
void Trip::applyContact(Point correction,Point deltaV,float spin) {
    const Point forward{std::sin(yaw),std::cos(yaw)};
    const auto along=dot(forward,deltaV);
    if(!doors&&!parked) speed=std::max(0.f,speed+along);
    else speed=0;
    position=position+correction;
    collisionOffset=collisionOffset+correction;
    slideVelocity=slideVelocity+(deltaV-forward*along);
    collisionYaw=std::clamp(collisionYaw+spin*.18f,-.5f,.5f);
}
void Trip::update(float dt,Inputs input) {
    if(finished)return;
    elapsed+=dt;
    shake*=std::exp(-dt*3.1f);
    doorAnimation=std::clamp(doorAnimation+(doors?dt:-dt)*2.1f,0.0f,1.0f);
    if(exchanging) {
        exchangeTimer-=dt;
        if(exchangeTimer<=0) {
            if(remainingOff>0) {--remainingOff;--passengers;++transported;exchangeTimer+=.31f;}
            else if(remainingOn>0) {--remainingOn;++passengers;++boarded;exchangeTimer+=.38f;}
            else {exchanging=false;ready=true;}
        }
    }
    if(doors||parked)return;
    slideVelocity=slideVelocity*std::exp(-dt*2.7f);
    collisionYaw*=std::exp(-dt*1.7f);
    const auto drift=slideVelocity*dt;
    speed=std::clamp(speed+((input.gas?bus.engine*(1-.42f*damage):0.f)-(input.brake?4.1f:0.f)-.16f-speed*.024f)*dt,0.0f,bus.topSpeed*(1-.42f*damage)/3.6f);
    if(speed<.035f&&length(slideVelocity)<.035f)return;
    if(assist) {
        progress=std::min(route.distances.back(),progress+speed*dt);
        if(progress>=route.distances.back())speed=0;
        const float target=route.heading(progress);
        yaw+=angleDiff(yaw,target+collisionYaw)*(1-std::exp(-dt*(2.5f+speed*.4f)));
        lane=std::clamp(lane-input.steer*dt*1.65f,-2.35f,2.35f)*std::exp(-dt*.43f);
        collisionOffset=(collisionOffset+drift)*std::exp(-dt*.89f);
        if(length(collisionOffset)>5.f)collisionOffset=unit(collisionOffset)*5.f;
        position=route.point(progress)+rightOf({std::sin(target),std::cos(target)})*(1.8f+lane)+collisionOffset;
    } else {
        yaw+=(input.steer*std::min(.89f,.13f*speed)+collisionYaw)*dt;
        position=position+Point{std::sin(yaw),std::cos(yaw)}*(speed*dt)+drift;
        progress=route.nearest(position,progress,40);
        const Point center=route.point(progress);
        if(length(center-position)>8.8f) {
            position=position+(center-position)*std::min(1.0f,dt*6.0f);
            speed=std::max(0.0f,speed-dt*8);
        }
    }
    missed=remaining()<-16;
}
