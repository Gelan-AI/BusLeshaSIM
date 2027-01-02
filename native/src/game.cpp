#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

#include <stdexcept>
#include <sstream>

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
    const bool hasStops=std::memcmp(signature,"NKZMAP06",8)==0;
    const bool hasSurvey=hasStops||std::memcmp(signature,"NKZMAP05",8)==0;
    const bool hasSigns=hasSurvey||std::memcmp(signature,"NKZMAP04",8)==0;
    if(!hasSigns&&std::memcmp(signature,"NKZMAP03",8)!=0)throw std::runtime_error("Unsupported map data.");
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
    routes.resize(in.count(96));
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
    if(hasSigns) {
        signs.resize(in.count(12000));
        for(auto& sign:signs) {
            sign.name=in.text();sign.point=in.point();sign.yaw=in.get<float>();sign.height=in.get<float>();
            if(hasSurvey)sign.width=in.get<float>();
            sign.mounted=in.get<std::uint8_t>()!=0;
            if(hasSurvey)sign.theme=in.get<std::uint8_t>();
        }
    }
    if(hasSurvey){walkways=in.layer();grounds=in.layer();extraRoads=in.layer();}
    if(hasStops){
        cityStops.resize(in.count(12000));
        for(auto& stop:cityStops){stop.name=in.text();stop.point=in.point();}
    }
}

float Terrain::at(Point p) const {
    const float fx=std::clamp((p.x-x)/step,0.0f,float(width-1)-.001f);
    const float fz=std::clamp((p.z-z)/step,0.0f,float(height-1)-.001f);
    const int ix=int(fx),iz=int(fz);
    const auto offset=iz*width+ix;
    return std::lerp(std::lerp(samples[offset],samples[offset+1],fx-ix),std::lerp(samples[offset+width],samples[offset+width+1],fx-ix),fz-iz)*.25f;
}
void Map::loadSignals(std::span<const unsigned char> bytes) {
    std::istringstream input(std::string(bytes.begin(),bytes.end()));
    MappedSignal signal;
    while(input>>signal.center.x>>signal.center.z>>signal.along.x>>signal.along.z>>
          signal.halfWidth>>signal.phase>>signal.stopOffset) {
        signal.along=unit(signal.along);
        signals.push_back(signal);
    }
}

void Map::loadElectric(std::span<const unsigned char> bytes) {
    std::istringstream input(std::string(bytes.begin(),bytes.end()));
    char type{};
    int directions{},count{};
    while(input>>type>>directions>>count) {
        if(count<2||count>100000)throw std::runtime_error("Invalid electric transit data");
        std::vector<Point> points;
        points.reserve(count);
        for(int i=0;i<count;++i) {
            Point point;
            if(!(input>>point.x>>point.z)||!std::isfinite(point.x)||!std::isfinite(point.z))
                throw std::runtime_error("Incomplete electric transit coordinates");
            if(points.empty()||length(point-points.back())>.03f)points.push_back(point);
        }
        if(points.size()<2)continue;
        const auto area=bounds(points);
        if(type=='R'||type=='W') {
            auto& infrastructure=type=='R'?rails:trolleyWires;
            infrastructure.push_back({std::uint8_t(directions),0,0.f,std::move(points),area});
        } else if(type=='T'||type=='B') {
            Route path;
            path.bounds=area;
            path.shape=std::move(points);
            path.distances.push_back(0.f);
            for(std::size_t i=1;i<path.shape.size();++i)
                path.distances.push_back(path.distances.back()+length(path.shape[i]-path.shape[i-1]));
            if(path.distances.back()>230.f)electricServices.push_back({std::move(path),type=='T'});
        }
    }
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
Point Stop::shelter(Point forward) const {
    const auto right=rightOf(forward);
    return road+right*std::clamp(std::abs(dot(platform-road,right)),5.9f,23.f);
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

Route Route::reversed() const {
    Route result=*this;
    const float total=distances.back();
    std::swap(result.start,result.end);
    std::reverse(result.shape.begin(),result.shape.end());
    std::reverse(result.distances.begin(),result.distances.end());
    for(auto& at:result.distances)at=total-at;
    std::reverse(result.stops.begin(),result.stops.end());
    for(auto& stop:result.stops)stop.at=total-stop.at;
    result.streets.clear();
    float boundary=total;
    for(auto street=streets.rbegin();street!=streets.rend();++street) {
        result.streets.push_back({total-boundary,street->name});
        boundary=street->at;
    }
    if(boundary>0.f)result.streets.push_back({total-boundary,"Новокузнецк"});
    return result;
}

const std::array<Bus,26> buses{{
    {"ЛиАЗ-5292","Большой низкопольный","liaz.jpg",11.99f,2.50f,2.88f,5.96f,-2.36f,0,94,1.75f,12800,108,{35,104,181,255},{132,162,183,255},{34,111,190,255}},
    {"Volgabus 5270","Большой низкопольный","volga.jpg",11.96f,2.50f,3.05f,5.82f,-2.35f,0,101,1.85f,12450,102,{220,224,220,255},{224,228,228,255},{49,103,159,255}},
    {"ПАЗ «Вектор NEXT»","Средний","paz.jpg",8.8f,2.41f,2.91f,4.76f,-2.36f,0,112,2.1f,7450,53,{199,213,218,255},{221,226,228,255},{31,103,174,255}},
    {"КАвЗ-4270","Средний низкопольный","kavz.jpg",10.23f,2.50f,3.24f,4.90f,-2.38f,0,98,1.92f,9550,84,{212,218,220,255},{225,225,222,255},{41,106,164,255}},
    {"МАЗ-203.047","Большой низкопольный","maz.jpg",11.98f,2.54f,3.19f,5.90f,-2.39f,0,105,1.73f,11900,103,{222,179,73,255},{225,216,185,255},{55,65,68,255}},
    {"НефАЗ-5299","Большой низкопольный","nefaz.jpg",11.99f,2.50f,3.20f,5.96f,-2.37f,0,97,1.81f,12300,105,{223,223,216,255},{219,222,220,255},{28,112,175,255}},
    {"ЛиАЗ-6213.65","Сочленённый · 3 оси","artic-liaz.jpg",18.04f,2.50f,3.04f,5.96f,-3.15f,10.43f,87,1.49f,17300,155,{227,231,228,255},{216,223,223,255},{34,131,92,255}},
    {"Икарус-280.33","Исторический · сочленённый","ikarus.jpg",16.50f,2.50f,3.16f,5.40f,-2.44f,9.42f,82,1.44f,12900,140,{224,157,48,255},{227,174,81,255},{244,228,194,255}},
    {"ЛиАЗ-5256.53","Большой высокопольный","liaz5256.jpg",11.40f,2.50f,3.06f,5.84f,-2.42f,0,90,1.67f,11100,117,{222,224,202,255},{218,224,211,255},{59,108,89,255},BusBody::LiazClassic},
    {"ПАЗ-32054","Малый высокопольный","paz32054.jpg",7.00f,2.50f,2.97f,3.60f,-1.90f,0,89,1.82f,5080,41,{222,222,210,255},{221,218,206,255},{37,103,158,255},BusBody::PazClassic},
    {"ЛиАЗ-6212.00","Высокопольный · сочленённый","liaz6212.jpg",17.64f,2.50f,3.08f,5.84f,-3.04f,10.36f,85,1.52f,16340,178,{207,220,217,255},{209,219,218,255},{36,113,84,255},BusBody::LiazClassic},
    {"Volgabus-6271.G2","Сочленённый · 3 оси","",18.02f,2.50f,3.31f,5.92f,-2.95f,10.15f,89,1.55f,16900,180,{235,237,239,255},{213,222,230,255},{51,111,190,255}},
    {"МАЗ-206.086","Средний низкопольный","",8.65f,2.50f,2.93f,4.27f,-2.12f,0,94,1.82f,7900,72,{78,137,123,255},{222,227,216,255},{220,232,189,255}},
    {"МАЗ-103.465","Большой городской","",11.99f,2.50f,3.10f,6.14f,-2.46f,0,97,1.64f,10900,100,{218,214,178,255},{225,225,209,255},{73,96,124,255}},
    {"ПАЗ-4234-04","Средний высокопольный","",8.16f,2.50f,2.96f,4.34f,-2.06f,0,92,1.69f,5840,50,{229,225,201,255},{227,228,215,255},{45,96,143,255},BusBody::PazClassic},
    {"ПАЗ-320412-05","Средний · Вектор","",8.56f,2.41f,2.88f,4.70f,-2.17f,0,103,1.98f,6300,60,{208,215,225,255},{216,225,229,255},{103,118,74,255}},
    {"ПАЗ Citymax 9","Средний низкопольный","",9.75f,2.52f,3.15f,4.85f,-2.21f,0,99,1.95f,9450,77,{217,227,233,255},{213,224,225,255},{30,119,164,255}},
    {"Lotos-206","Средний низкопольный","",8.60f,2.50f,3.10f,4.28f,-2.15f,0,95,1.77f,7900,72,{81,161,151,255},{212,232,220,255},{42,108,109,255}},
    {"Zhong Tong LCK6860HGN","Средний городской","",8.69f,2.45f,3.10f,4.30f,-2.12f,0,97,1.80f,8220,66,{217,220,225,255},{221,226,228,255},{45,132,122,255}},
    {"ГАЗель NEXT A65R35","Маршрутка · 16 мест","",6.42f,2.07f,2.74f,3.75f,-1.92f,0,117,2.24f,2920,16,{228,225,205,255},{231,229,215,255},{213,162,63,255},BusBody::Minibus},
    {"Ford Transit 136T460","Микроавтобус","",6.39f,2.06f,2.71f,3.75f,-1.90f,0,122,2.31f,3040,18,{218,224,230,255},{226,230,233,255},{60,111,152,255},BusBody::Minibus},
    {"Луидор-223685 Sprinter","Микроавтобус","",6.97f,2.02f,2.76f,4.32f,-2.14f,0,125,2.36f,3210,19,{213,218,225,255},{224,230,233,255},{78,87,104,255},BusBody::Minibus},
    {"Неман-420224-511","Малый · IVECO Daily","",7.80f,2.30f,2.93f,4.24f,-2.11f,0,106,2.09f,5350,32,{224,224,214,255},{229,228,220,255},{61,111,168,255}},
    {"МАЗ-215.069","Низкопольный · сочленённый","",18.75f,2.55f,3.10f,6.53f,-3.04f,11.38f,85,1.51f,17200,170,{204,215,221,255},{221,226,228,255},{37,103,158,255}},
    {"Икарус-435.17","Исторический · сочленённый","",17.94f,2.50f,3.08f,5.63f,-2.62f,10.48f,83,1.47f,15000,170,{185,65,56,255},{227,221,196,255},{233,222,193,255},BusBody::LiazClassic},
    {"Mercedes-Benz O 405 G","Высокопольный · сочленённый","",17.48f,2.50f,3.06f,5.63f,-2.74f,10.12f,85,1.53f,15900,160,{218,223,205,255},{230,229,220,255},{70,126,104,255},BusBody::LiazClassic}
}};

namespace {
Point headingVector(float direction) { return {std::sin(direction),std::cos(direction)}; }
float baySpacing(float length) {return (length-.58f)/doorBayCount(length);}
}
int doorBayCount(float length) {return std::max(3,int(length/1.68f));}
float doorBayCenter(float length,int bay) {return -length*.5f+.29f+(bay+.5f)*baySpacing(length);}
bool doorBay(float length,bool cab,bool tail,int bay) {
    const int count=doorBayCount(length);
    if(length<7.f)return cab&&bay==count/2;
    return (cab&&bay==count-1)||(bay==count/2&&length>7.f)||(tail&&bay==0&&length>9.9f);
}
float frontDoorWidth(float length) {return baySpacing(length)-.16f;}
Trip::Trip(const Route& r,const Bus& b):route(r),bus(b),position(r.stops.front().road),yaw(r.heading(r.stops.front().at)),trailerYaw(yaw) {
    progress=r.stops.front().at;
    position=position+rightOf(headingVector(yaw))*1.8f;
    lastProjection=position;
}
const Stop& Trip::stop() const { return route.stops[index]; }
float Trip::remaining() const {
    if(routeOffset>24)return length(position-stop().road);
    return stop().at-progress;
}
bool Trip::atStop() const { return !falling&&!tipped&&length(position-stop().road)<8.5f&&speed<.48f; }
float Trip::limit() const { return (reverse?std::min(22.f,bus.topSpeed*.23f):bus.topSpeed)*(1-.16f*damage); }
Point Trip::hitch() const { return position-headingVector(yaw)*(bus.cabLength()*.5f+.41f); }
Point Trip::trailerPosition() const { return hitch()-headingVector(trailerYaw)*(bus.trailerLength()*.5f+.36f); }
int Trip::queued() const {
    if(index==int(route.stops.size())-1)return 0;
    return index==0?9:2+(index*13+std::stoi(route.number))%10;
}
int Trip::alightCount() const {
    return index==int(route.stops.size())-1?passengers:std::min(passengers,index?1+(index*5)%7:0);
}
std::string Trip::toggleDoors(std::span<const Point> waiting,std::span<const Point> exits) {
    if(doors) {
        if(exchanging)return "Дождитесь окончания посадки и высадки.";
        doors=false;
        if(!ready)return {};
        ready=false;parked=false;
        if(index+1==int(route.stops.size()))finished=true;
        else {++index;timeNearStop=0;}
    } else {
        if(!atStop())return speed>=.55f?"Сначала остановите автобус.":"Подъедьте к посадочной площадке.";
        speed=0;doors=true;exchanging=true;ready=false;
        totalOff=remainingOff=alightCount();
        totalOn=remainingOn=std::min(queued(),bus.capacity-passengers+remainingOff);
        struct BoardingPoint {Point inside,door,curb;};
        std::vector<BoardingPoint> portals;
        const auto routeForward=headingVector(route.heading(stop().at));
        const auto routeSide=rightOf(routeForward);
        const auto platform=stop().shelter(routeForward);
        auto addSection=[&](Point center,float angle,float length,bool cab,bool tail){
            const auto forward=headingVector(angle),side=rightOf(forward);
            for(int bay=0;bay<doorBayCount(length);++bay) {
                if(!doorBay(length,cab,tail,bay))continue;
                const auto doorstep=center+forward*doorBayCenter(length,bay);
                const auto door=doorstep+side*(bus.width*.5f+.08f);
                const auto curb=platform+routeForward*dot(door-platform,routeForward)+routeSide*.12f;
                portals.push_back({door-side*.99f,door,curb});
            }
        };
        addSection(position,yaw,bus.cabLength(),true,!bus.articulated());
        if(bus.articulated())addSection(trailerPosition(),trailerYaw,bus.trailerLength(),false,true);
        const int doorCount=int(portals.size());
        for(int i=0;i<totalOff;++i) {
            const auto& portal=portals[i%doorCount];
            const auto street=exits.empty()?portal.curb+routeForward*(8.f+(i%6)*1.6f)+routeSide*1.25f:exits[i%exits.size()];
            const float start=elapsed+.55f+(i/doorCount)*.65f;
            riders.push_back({portal.inside,portal.door,portal.curb,street,portal.curb,start,.75f,index*11+i+4,true});
        }
        const float boardingStart=.75f+std::ceil(float(totalOff)/doorCount)*.65f+(totalOff?1.65f:0.f);
        for(int i=0;i<totalOn;++i) {
            const auto& portal=portals[i%doorCount];
            const auto queuePoint=i<int(waiting.size())?waiting[i]:waitingRider(i);
            const float lead=(length(queuePoint-portal.curb)+length(portal.curb-portal.door))/1.85f+.65f;
            riders.push_back({portal.inside,portal.door,queuePoint,{},portal.curb,
                              elapsed+boardingStart+(i/doorCount)*.72f,lead,index*11+i,false});
        }
    }
    return {};
}
Point Trip::waitingRider(int i) const {
    const auto forward=headingVector(route.heading(stop().at));
    return stop().shelter(forward)+rightOf(forward)*(-.72f+(i%2)*.49f)
        +forward*(-3.9f+i*.92f+(i%2==0?1.f:-1.f)*approachRemaining(i));
}
float Trip::approachRemaining(int i) const {
    if(i<3)return 0.f;
    return std::max(0.f,6.5f+(i%4)*1.6f-timeNearStop*1.56f);
}
bool Trip::recover() {
    if(doors||finished)return false;
    progress=std::max(0.0f,stop().at-4.5f);
    yaw=trailerYaw=route.heading(progress);
    position=route.point(progress)+rightOf(headingVector(yaw))*1.8f;
    lastProjection=position;
    speed=steering=collisionYaw=shake=routeOffset=0;
    slideVelocity={};lateralSpeed=directionHold=verticalSpeed=0;
    roll=rollSpeed=tireSlip=0.f;
    recoveryTime=0.f;
    tipped=false;
    missed=reverse=heightKnown=elevated=falling=false;
    return true;
}
bool Trip::skipTo(int stopIndex) {
    if(doors||exchanging||finished||stopIndex<index||stopIndex>=int(route.stops.size()))return false;
    index=stopIndex;
    parked=false;
    ready=false;
    timeNearStop=0.f;
    riders.clear();
    return recover();
}
float Trip::ice() const {
    const float patches=.55f*std::sin(position.x*.068f+std::sin(position.z*.087f)*1.8f)+
                        .45f*std::sin(position.z*.135f-position.x*.023f);
    return std::clamp((patches-.23f)*2.1f,0.f,1.f);
}
bool Trip::rightBus() {
    if(!tipped||falling||righting())return false;
    recoveryRoll=std::remainder(roll,6.28318530718f);
    recoveryTrailerAngle=angleDiff(yaw,trailerYaw);
    recoveryTime=1.45f;
    rollSpeed=tireSlip=speed=lateralSpeed=collisionYaw=steering=directionHold=0.f;
    slideVelocity={};
    reverse=false;
    return true;
}

void Trip::applyContact(Point correction,Point deltaV,float spin) {
    const Point forward=headingVector(yaw);
    const auto along=dot(forward,deltaV);
    if(tipped)slideVelocity=slideVelocity+forward*along;
    else if(!doors) speed=std::max(0.f,speed+along*(reverse?-1.f:1.f));
    else speed=0;
    position=position+correction;
    slideVelocity=slideVelocity+(deltaV-forward*along);
    collisionYaw=std::clamp(collisionYaw+spin*.42f,-.5f,.5f);
    if(!falling&&tireSlip>.34f)
        rollSpeed=std::clamp(rollSpeed-dot(rightOf(forward),deltaV)*.24f,-5.f,5.f);
}
void Trip::updateNavigation() {
    if(length(position-lastProjection)<1.5f)return;
    const auto local=route.nearest(position,progress,125);
    float gap=length(position-route.point(local));
    if(gap>25.f) {
        const auto candidate=route.nearest(position,progress,route.distances.back());
        const float candidateGap=length(position-route.point(candidate));
        progress=candidateGap+6.f<gap?candidate:local;
    } else {
        progress=local;
    }
    routeOffset=length(position-route.point(progress));
    missed=routeOffset<24&&progress-stop().at>21.5f&&length(position-stop().road)>21.5f;
    lastProjection=position;
}
void Trip::update(float dt,Inputs input) {
    if(finished||dt<=0.f)return;
    elapsed+=dt;
    if(length(position-stop().road)<115.f)timeNearStop+=dt;
    shake*=std::exp(-dt*3.1f);
    doorAnimation=std::clamp(doorAnimation+(doors?dt:-dt)*2.1f,0.0f,1.0f);
    if(exchanging) {
        for(auto& rider:riders) {
            if(rider.counted||elapsed-rider.start<(rider.leaving?1.f:rider.duration))continue;
            rider.counted=true;
            if(rider.leaving) {
                --remainingOff;--passengers;++transported;
            } else {
                --remainingOn;++passengers;++boarded;
            }
        }
        exchanging=remainingOff>0||remainingOn>0;
        ready=!exchanging;
    }
    std::erase_if(riders,[&](const RiderWalk& rider) {
        return elapsed-rider.start>(rider.leaving?15.f:rider.duration);
    });
    if(righting()) {
        recoveryTime=std::max(0.f,recoveryTime-dt);
        const float fraction=1.f-recoveryTime/1.45f;
        const float eased=fraction*fraction*(3.f-2.f*fraction);
        roll=recoveryRoll*(1.f-eased);
        trailerYaw=yaw+recoveryTrailerAngle*(1.f-eased);
        tipped=righting();
        updateNavigation();
        return;
    }
    if(tipped) {
        constexpr float quarterTurn=1.570796327f;
        slideVelocity=slideVelocity*std::exp(-dt*1.25f);
        position=position+slideVelocity*dt;
        yaw=std::remainder(yaw+collisionYaw*dt,6.28318530718f);
        trailerYaw=yaw;
        collisionYaw*=std::exp(-dt*2.5f);
        if(!falling) {
            const float support=std::round(roll/quarterTurn)*quarterTurn;
            rollSpeed=(rollSpeed-13.f*std::sin((roll-support)*2.f)*dt)*std::exp(-dt*2.2f);
            roll=std::remainder(roll+rollSpeed*dt,6.28318530718f);
            if(std::abs(roll-support)<.022f&&std::abs(rollSpeed)<.15f) {
                roll=support;rollSpeed=0.f;
                if(std::abs(roll)<.05f)tipped=false;
            }
        }
        tireSlip=length(slideVelocity)>.7f?std::min(1.f,length(slideVelocity)*.12f):0.f;
        updateNavigation();
        return;
    }
    slideVelocity=slideVelocity*std::exp(-dt*2.7f);
    collisionYaw*=std::exp(-dt*2.0f);
    constexpr float leanStart=50.f/3.6f;
    const float lowSpeedSteering=std::clamp((leanStart-speed)/(18.f/3.6f),0.f,1.f);
    const float topAngle=std::min(.99f+.13f*lowSpeedSteering,
        std::atan(bus.wheelbase*(11.8f+2.55f*lowSpeedSteering)/std::max(1.f,speed*speed)));
    const float steerTarget=std::clamp(input.steer,-1.f,1.f)*topAngle;
    const float steeringRate=(std::abs(steerTarget)>.001f?7.2f+4.9f*lowSpeedSteering:5.0f+2.f*lowSpeedSteering)*dt;
    steering+=std::clamp(steerTarget-steering,-steeringRate,steeringRate);
    if(doors){speed=0;tireSlip=roll=rollSpeed=0.f;updateNavigation();return;}

    const bool wantsReverse=input.reverseRequest&&!input.gas;
    const bool opposite=(reverse&&input.gas)||(!reverse&&wantsReverse);
    const bool braking=input.brake||opposite;
    directionHold=opposite&&speed<.08f?directionHold+dt:0.f;
    if(directionHold> (reverse?.16f:.34f)) {
        reverse=wantsReverse;
        directionHold=0;
    }
    const bool throttle=!input.brake&&(reverse?wantsReverse:input.gas) && !opposite;
    const float motor=throttle&&!falling?bus.engine*(1-.18f*damage)*(reverse?.73f:1.26f):0.f;
    const bool winter=input.wet>1.f;
    const float iceGrip=winter?ice():0.f;
    const float brakeForce=5.4f*(1.f-.19f*iceGrip);
    if(!falling)speed=std::clamp(speed+(motor-(braking?brakeForce:0.f)-.175f-speed*.033f)*dt,0.f,limit()/3.6f);
    if(throttle&&speed>.04f)parked=false;
    const auto oldHitch=hitch();
    const float travel=signedSpeed()*dt;
    const float curvature=std::tan(steering)/bus.wheelbase;
    const float demand=speed*speed*std::abs(curvature);
    const float wet=winter?0.f:std::clamp(input.wet,0.f,1.f);
    const float patches=.55f*std::sin(position.x*.068f+std::sin(position.z*.087f)*1.8f)+
                        .45f*std::sin(position.z*.135f-position.x*.023f);
    const float grip=6.9f+1.12f*lowSpeedSteering*(1.f-iceGrip)*(1.f-wet)-1.65f*iceGrip-wet*(2.5f+.95f*patches+std::min(1.f,speed*.045f)*.66f);
    const float overload=falling?0.f:std::max(0.f,demand-grip);
    const float slipTarget=std::clamp(overload*.16f+std::abs(lateralSpeed)*.055f,0.f,1.f);
    tireSlip=std::lerp(tireSlip,slipTarget,1.f-std::exp(-dt*(slipTarget>tireSlip?4.6f:3.2f)));
    const float yawGrip=demand>grip?grip/demand:1.f;
    const float turn=((falling?0.f:signedSpeed()*curvature*yawGrip)+collisionYaw)*dt;
    const float targetSlide=std::copysign(std::min(.34f,overload*.046f)*speed,steering);
    const float previousSlide=lateralSpeed;
    if(!falling) {
        const float build=overload>0.f?1.8f+wet*.6f:3.7f-wet*1.6f;
        lateralSpeed=std::lerp(lateralSpeed,targetSlide,1.f-std::exp(-dt*build));
        const float lateralForce=std::copysign(std::min(demand,grip),steering);
        const float recovering=(previousSlide-lateralSpeed)/dt;
        const float rollFactor=std::clamp((speed-leanStart)/(13.f/3.6f),0.f,1.f);
        const float lean=std::clamp(lateralForce*.040f+recovering*.057f,-.82f,.82f)*rollFactor;
        rollSpeed+=(21.f*(lean-roll)-5.8f*rollSpeed)*dt;
        roll+=rollSpeed*dt;
        if(speed>leanStart&&std::abs(roll)>.57f&&roll*rollSpeed>0.f&&
           (tireSlip>.46f||std::abs(previousSlide)>3.6f)) {
            tipped=true;
            const auto forward=headingVector(yaw);
            slideVelocity=slideVelocity+forward*signedSpeed()*.81f+rightOf(forward)*lateralSpeed;
            roll=std::copysign(1.02f,roll);
            rollSpeed=std::copysign(std::max(2.f,std::abs(rollSpeed)),roll);
            damage=std::min(1.f,damage+.19f);
            auto& dent=dents[roll>0?0:1];
            dent=std::min(1.f,dent+.46f);
            shake=1.f;
            speed=lateralSpeed=0.f;
            return;
        }
    }
    const auto backAxle=position+headingVector(yaw)*bus.rearAxle;
    position=backAxle+headingVector(yaw+turn*.5f)*travel+(slideVelocity+rightOf(headingVector(yaw))*lateralSpeed)*dt-headingVector(yaw+turn)*bus.rearAxle;
    yaw=std::remainder(yaw+turn,6.28318530718f);
    if(bus.articulated()) {
        const Point hitchMove=hitch()-oldHitch;
        trailerYaw+=dot(hitchMove,rightOf(headingVector(trailerYaw))*(-1.f))/std::max(3.2f,bus.trailerLength()*.67f);
        const float articulation=std::clamp(angleDiff(yaw,trailerYaw),-.93f,.93f);
        trailerYaw=yaw+articulation;
    } else {
        trailerYaw=yaw;
    }
    updateNavigation();
}
