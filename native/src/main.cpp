#include "game.hpp"
#include "world.hpp"
#include "audio.hpp"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <cstdarg>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
extern "C" bool windowMousePosition(float width,float height,float* x,float* y);
#endif

namespace {
constexpr Color back{16,20,24,255}, surface{25,31,37,255}, outline{48,58,65,255};
constexpr Color white{238,241,232,255}, muted{159,174,177,255}, quiet{111,130,138,255};
constexpr Color lime{214,245,114,255}, greenish{34,48,33,255}, ink{30,44,21,255};
constexpr Color header{20,25,30,255};
constexpr float uiW=1600,uiH=900;
const Rectangle mapRect{443,177,1114,602};
constexpr const char* skyFragment=R"GLSL(
#version 330
in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec3 skyView;
uniform float skyRain;
uniform vec2 skyMode;
out vec4 finalColor;
void main() {
    vec2 screen=(vec2(fragTexCoord.x,1.0-fragTexCoord.y)*2.0-1.0)*0.55431;
    float pitch=skyView.y;
    vec3 ray=normalize(vec3(screen.x*skyView.z,
        sin(pitch)+screen.y*cos(pitch), cos(pitch)-screen.y*sin(pitch)));
    float u=0.5+(skyView.x-atan(ray.x,ray.z))/6.2831853+skyMode.y;
    float v=0.5-asin(ray.y)/3.14159265;
    vec3 sky=texture(texture0,vec2(u,clamp(v,0.0,0.503))).rgb;
    float luminance=dot(sky,vec3(0.2126,0.7152,0.0722));
    vec3 dim=skyMode.x>1.5?vec3(.07,.10,.17):skyMode.x>.5?vec3(.27,.20,.24):vec3(.32,.37,.43);
    vec3 bright=skyMode.x>1.5?vec3(.17,.21,.32):skyMode.x>.5?vec3(.65,.48,.44):vec3(.65,.70,.74);
    vec3 overcast=mix(dim,bright,luminance);
    finalColor=vec4(mix(sky,overcast,min(1.0,skyRain*1.35)),1.0);
}
)GLSL";

Color alpha(Color c,int a){c.a=static_cast<unsigned char>(a);return c;}
void roundBox(Rectangle r,Color color,float radius=10) {
    DrawRectangleRounded(r,std::min(1.0f,2*radius/std::min(r.width,r.height)),9,color);
}
void outlineBox(Rectangle r,Color color=outline,float radius=10,float line=1) {
    DrawRectangleRoundedLinesEx(r,std::min(1.0f,2*radius/std::min(r.width,r.height)),9,line,color);
}
void panel(Rectangle r,Color fill=surface,Color border=outline,float radius=11) {roundBox(r,fill,radius);outlineBox(r,border,radius);}
Vector2 vec(Point p){return {p.x,p.z};}
std::string meters(float distance) {
    if(distance<1000)return std::to_string(int(std::max(0.f,distance)+.5f))+" м";
    char count[32];std::snprintf(count,sizeof count,"%.1f",std::max(0.f,distance)/1000);
    std::string number(count);std::replace(number.begin(),number.end(),'.',',');
    return number+" км";
}
std::string stops(int n) {const int last=n%10,teens=n%100;return std::to_string(n)+(teens>=11&&teens<=14?" остановок":last==1?" остановка":last>=2&&last<=4?" остановки":" остановок");}
std::filesystem::path utfPath(const char* s) {return std::filesystem::path(reinterpret_cast<const char8_t*>(s));}
enum class Screen{Dispatch,Trip,Pause,Finish,Help,RouteMap};

struct UI {
    Font regular{},bold{};
    float scale{1};
    Vector2 offset{},mouse{};
    bool hit=false;
    Camera2D camera{};
    explicit UI(const Assets& root) {
        std::vector<int> chars;
        for(int i=32;i<127;i++)chars.push_back(i);
        for(int i=0x400;i<0x460;i++)chars.push_back(i);
        for(int i:{0xAB,0xBB,0xB0,0xB7,0x2013,0x2014,0x20BD,0x2116,0x2192,0x2190,0x2191,0x2193,0x2026,0x25B6,0x2039,0x203A,0x2212,0x2299,0x2161})chars.push_back(i);
        regular=root.font("noto.ttf",58,chars.data(),int(chars.size()));
        bold=root.font("noto-bold.ttf",66,chars.data(),int(chars.size()));
        if(regular.texture.id!=GetFontDefault().texture.id)SetTextureFilter(regular.texture,TEXTURE_FILTER_BILINEAR);
        if(bold.texture.id!=GetFontDefault().texture.id)SetTextureFilter(bold.texture,TEXTURE_FILTER_BILINEAR);
    }
    ~UI(){UnloadFont(regular);UnloadFont(bold);}
    void capture() {
        const int width=std::max(1,GetRenderWidth());
        const int height=std::max(1,GetRenderHeight());
        scale=std::min(width/uiW,height/uiH);
        offset={(width-uiW*scale)*.5f,(height-uiH*scale)*.5f};
        camera={offset,{0,0},0,scale};
        const auto raw=GetMousePosition();
        Vector2 pointer{raw.x*width/std::max(1,GetScreenWidth()),
                        raw.y*height/std::max(1,GetScreenHeight())};
#ifdef _WIN32
        windowMousePosition(float(width),float(height),&pointer.x,&pointer.y);
#endif
        mouse=GetScreenToWorld2D(pointer,camera);
        hit=IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    }
    void begin()const{BeginMode2D(camera);}
    void end()const{EndMode2D();}
    void text(std::string s,float x,float y,float size,Color color=white,bool heavy=false) const {
        DrawTextEx(heavy?bold:regular,s.c_str(),{x,y},size,0,color);
    }
    float width(const std::string& s,float size,bool heavy=false)const{return MeasureTextEx(heavy?bold:regular,s.c_str(),size,0).x;}
    void center(const std::string& s,float x,float y,float size,Color color=white,bool heavy=false)const{text(s,x-width(s,size,heavy)/2,y,size,color,heavy);}
    bool over(Rectangle r)const{return CheckCollisionPointRec(mouse,r);}
    bool button(Rectangle r,std::string label,bool primary=false, bool enabled=true) const {
        const auto color=enabled?(primary?(over(r)?Color{229,252,159,255}:lime):(over(r)?Color{45,56,62,255}:surface)):Color{32,39,43,255};
        panel(r,color,primary?color:outline,9);
        const float labelSize=std::min(20.f,20.f*(r.width-12.f)/std::max(1.f,width(label,20.f,true)));
        center(label,r.x+r.width*.5f,r.y+(r.height-labelSize)*.5f,labelSize,enabled?(primary?ink:white):quiet,true);
        return enabled&&over(r)&&hit;
    }
    void key(std::string s,float x,float y,float width=27)const{
        panel({x,y,width,25},{39,48,57,255},{76,90,94,255},5);
        center(s,x+width/2,y+5,14,{204,215,210,255},true);
    }
    void logo(float x,float y) const {
        roundBox({x,y,46,46},lime,11);
        outlineBox({x+10,y+9,26,25},ink,5,2);
        DrawLineEx({x+10,y+22},{x+36,y+22},2,ink);
        DrawCircle(int(x+15),int(y+27),1.6f,ink);
        DrawCircle(int(x+31),int(y+27),1.6f,ink);
        DrawLineEx({x+14,y+32},{x+14,y+36},3,ink);
        DrawLineEx({x+32,y+32},{x+32,y+36},3,ink);
    }
};

struct TopMap {
    const Map& map;
    RenderTexture2D texture{};
    float zoom=.05f;
    Point target{};
    Point dragPoint{},dragMap{};
    bool dragging=false,dirty=true;
    const Route* activeRoute=nullptr;
    TopMap(const Map& content):map(content) {
        texture=LoadRenderTexture(int(mapRect.width*1.2f),int(mapRect.height*1.2f));
        SetTextureFilter(texture.texture,TEXTURE_FILTER_BILINEAR);
    }
    ~TopMap(){UnloadRenderTexture(texture);}
    void fit(const Route& route) {
        activeRoute=&route;
        const auto b=route.bounds;
        target={(b.left+b.right)/2,(b.top+b.bottom)/2};
        zoom=std::min({(mapRect.width*.79f)/(b.right-b.left),(mapRect.height*.72f)/(b.bottom-b.top),.16f});
        dirty=true;
    }
    void focus(Point p) {target=p;zoom=std::max(.22f,zoom);dirty=true;}
    void factor(float multiplier,Point where={mapRect.width/2,mapRect.height/2}) {
        auto actual=std::clamp(zoom*multiplier,.013f,1.25f);
        target=target+(where-Point{mapRect.width/2,mapRect.height/2})*(1/zoom-1/actual);
        zoom=actual;dirty=true;
    }
    void input(const UI& ui, bool blocked) {
        const bool available=ui.over(mapRect)&&!blocked;
        if(available&&GetMouseWheelMove()!=0)factor(std::pow(1.26f,GetMouseWheelMove()),{ui.mouse.x-mapRect.x,ui.mouse.y-mapRect.y});
        if(available&&ui.hit&&ui.mouse.x<mapRect.x+mapRect.width-52){
            dragging=true;dragPoint={ui.mouse.x,ui.mouse.y};dragMap=target;
        }
        if(IsMouseButtonUp(MOUSE_BUTTON_LEFT))dragging=false;
        if(dragging) {
            target=dragMap-(Point{ui.mouse.x,ui.mouse.y}-dragPoint)*(1/zoom);
            dirty=true;
        }
    }
    static void section(const Feature& feature,Point origin,float scale,Rectangle field,Color color) {
        auto screen=[&](Point p){return vec((p-origin)*scale+Point{field.x,field.y});};
        float ymin=std::max(field.y,(feature.bounds.top-origin.z)*scale+field.y);
        float ymax=std::min(field.y+field.height,(feature.bounds.bottom-origin.z)*scale+field.y);
        if(ymax<=ymin)return;
        std::vector<Vector2> points;points.reserve(feature.points.size());
        for(auto p:feature.points)points.push_back(screen(p));
        std::vector<float> hits;hits.reserve(16);
        const int stride=feature.points.size()>80?1:2;
        for(int y=int(ymin);y<int(ymax)+1;y+=stride){
            hits.clear();
            float scan=y+.5f;
            for(std::size_t i=0,j=points.size()-1;i<points.size();j=i++){
                const auto a=points[i],b=points[j];
                if((a.y>scan)==(b.y>scan))continue;
                hits.push_back(a.x+(scan-a.y)*(b.x-a.x)/(b.y-a.y));
            }
            std::sort(hits.begin(),hits.end());
            for(std::size_t x=1;x<hits.size();x+=2) {
                float xa=std::max(field.x,hits[x-1]),xb=std::min(field.x+field.width,hits[x]);
                if(xb>xa)DrawRectangleRec({xa,float(y),xb-xa,float(stride)},color);
            }
        }
    }
    void drawLayer(const UI& ui,Rectangle field,Point center,float scale,const Route& route,bool labels,Point player={1e6f,1e6f})const{
        const Point start=center-Point{field.width,field.height}*(.5f/scale);
        const Bounds view{start.x,start.z,start.x+field.width/scale,start.z+field.height/scale};
        auto drawPoint=[&](Point p){return vec((p-start)*scale+Point{field.x,field.y});};
        DrawRectangleRec(field,{32,41,49,255});
        if(labels) {
            constexpr int grid=31;
            for(int y=0;y<field.height;y+=grid)for(int x=0;x<field.width;x+=grid){
                const Point p=start+Point{float(x+grid*.5f),float(y+grid*.5f)}*(1/scale);
                const auto elevation=map.terrain.at(p);
                auto component=static_cast<unsigned char>(std::clamp((elevation-175)*.084f,0.0f,23.0f));
                DrawRectangleRec({field.x+x,field.y+y,std::min(float(grid),field.width-x),std::min(float(grid),field.height-y)},{static_cast<unsigned char>(30+component/2),static_cast<unsigned char>(38+component),static_cast<unsigned char>(45+component),255});
            }
        }
        const auto& land=labels?map.land:map.localLand;
        const auto& water=labels?map.water:map.localWater;
        for(const auto& f:land)if(f.points.size()>2&&f.bounds.touches(view)){
            const Color tint=f.kind==1?Color{39,56,54,255}:f.kind==2?Color{55,54,60,255}:Color{48,57,63,255};
            section(f,start,scale,field,tint);
        }
        for(const auto& f:water)if(f.points.size()>2&&f.bounds.touches(view))section(f,start,scale,field,{26,62,78,255});
        if(labels&&scale>.19f)for(const auto& f:map.buildings)if(f.bounds.touches(view))section(f,start,scale,field,{83,88,89,255});
        const float spacing=scale<.063f?1000:scale<.2f?500:250;
        if(labels) {
            Color line={127,153,161,19};
            for(float x=std::ceil(view.left/spacing)*spacing;x<view.right;x+=spacing) {
                auto p=drawPoint({x,start.z});DrawLineV(p,{p.x,p.y+field.height},line);
            }
            for(float z=std::ceil(view.top/spacing)*spacing;z<view.bottom;z+=spacing) {
                auto p=drawPoint({start.x,z});DrawLineV(p,{p.x+field.width,p.y},line);
            }
        }
        const std::array<Color,7> colors{{{74,81,83,255},{79,89,92,255},{90,101,104,255},{101,115,116,255},{110,127,129,255},{125,139,145,255},{92,86,99,255}}};
        for(const auto* roads:{&map.roads,&map.localRoads,&map.extraRoads})for(const auto& f:*roads) {
            if(f.points.size()<2||!f.bounds.touches(view))continue;
            const auto idx=std::min(6,int(f.kind));
            for(std::size_t i=1;i<f.points.size();i++){
                auto a=drawPoint(f.points[i-1]),b=drawPoint(f.points[i]);
                if(std::max(a.x,b.x)<field.x||std::min(a.x,b.x)>field.x+field.width||std::max(a.y,b.y)<field.y||std::min(a.y,b.y)>field.y+field.height)continue;
                DrawLineEx(a,b,idx==0?.64f:.69f+std::min(1.4f,scale*idx*1.6f),colors[idx]);
            }
        }
        if(labels) {
            std::vector<Vector2> used;
            for(const auto& label:map.labels) {
                const Vector2 p=drawPoint(label.point);
                if(p.x<field.x+56||p.x>field.x+field.width-66||p.y<field.y+55||p.y>field.y+field.height-31)continue;
                if(std::any_of(used.begin(),used.end(),[&](Vector2 b){return std::abs(p.x-b.x)<125&&std::abs(p.y-b.y)<25;}))continue;
                used.push_back(p);
                ui.center(label.name,p.x,p.y-4,12,{156,176,185,255},true);
            }
        }
        if(scale>.037f) {
            std::vector<Vector2> named;
            for(const auto& stop:map.cityStops) {
                if(!view.contains(stop.point))continue;
                const auto p=drawPoint(stop.point);
                if(p.x<field.x+7||p.x>field.x+field.width-7||p.y<field.y+7||p.y>field.y+field.height-7)continue;
                DrawCircleV(p,scale>.13f?2.45f:1.55f,{118,196,233,238});
                if(labels&&scale>.36f&&std::none_of(named.begin(),named.end(),[&](Vector2 at){
                    return std::abs(at.x-p.x)<135.f&&std::abs(at.y-p.y)<18.f;
                })) {
                    ui.text(stop.name,p.x+5,p.y-12,11,{161,212,236,255});
                    named.push_back(p);
                }
            }
        }
        for(float weight:{7.f,3.8f}) {
            for(std::size_t i=1;i<route.shape.size();i++){
                auto a=drawPoint(route.shape[i-1]),b=drawPoint(route.shape[i]);
                if(std::max(a.x,b.x)<field.x||std::min(a.x,b.x)>field.x+field.width||std::max(a.y,b.y)<field.y||std::min(a.y,b.y)>field.y+field.height)continue;
                DrawLineEx(a,b,labels?weight:weight*.67f,weight>5?Color{26,44,32,255}:lime);
            }
        }
        for(std::size_t i=0;i<route.stops.size();i++){
            const auto p=drawPoint(route.stops[i].road);
            if(!CheckCollisionPointRec(p,field))continue;
            bool terminal=i==0||i+1==route.stops.size();
            DrawCircleV(p,terminal?8:4,terminal?lime:ink);
            DrawCircleV(p,terminal?5.2f:2.4f,terminal?back:white);
            if(terminal&&labels){
                const std::string& text=i==0?route.start:route.end;
                float w=ui.width(text,15,true)+22;
                float x=std::clamp(p.x-w/2,field.x+7,field.x+field.width-w-7);
                float y=std::clamp(p.y-41,field.y+6,field.y+field.height-39);
                panel({x,y,w,28},{20,29,30,255},{124,151,82,255},5);
                ui.text(text,x+11,y+4,15,white,true);
            }
        }
        if(player.x!=1e6f) {
            auto p=drawPoint(player);DrawCircleV(p,7,ink);DrawCircleV(p,4.6f,white);
        }
    }
    void update(const UI& ui) {
        if(!dirty||!activeRoute)return;
        BeginTextureMode(texture);
        ClearBackground(back);
        BeginMode2D({{},{},0.f,1.2f});
        drawLayer(ui,{0,0,mapRect.width,mapRect.height},target,zoom,*activeRoute,true);
        EndMode2D();
        EndTextureMode();
        dirty=false;
    }
    void draw() const {
        DrawTexturePro(texture.texture,{0,0,float(texture.texture.width),-float(texture.texture.height)},mapRect,{0,0},0,WHITE);
    }
};

class Game {
    const Map& map;
    UI ui;
    TopMap mapView;
    World world;
    GameAudio audio;
    RenderTexture2D busPreview{};
    int previewModel=-1,previewRoute=-1;
    std::array<Texture2D,3> skies{};
    Texture2D cabTexture{};
    Shader skyShader{};
    int skyView=-1,skyRain=-1,skyMode=-1;
    RenderTexture2D minimap{};
    Screen screen=Screen::Dispatch, prior=Screen::Dispatch;
    Route reverseRoute;
    bool reverseStart=false;
    std::unique_ptr<Trip> trip;
    std::unique_ptr<Traffic> traffic;
    int selected=0,model=0,scroll=0,routeScroll=0;
    std::string routeSearch;
    bool editingRouteSearch=false;
    DayPhase phase=DayPhase::Day;
    bool winter=false;
    bool stopList=false,highGraphics=true,mouseLook=false,cursorCaptured=false;
    bool toggleFullscreen=false,wasTipped=false;
    Point navigator{1e6f,1e6f};
    int lastArrival=-1;
    unsigned notedViolations{},seenTickets{};
    float rain{},rainTarget{},weatherTime{},nextWeather{},patrolCall{};
    float rainClock{};
    unsigned seenCrash=0;
    Traffic::Police previousPolice=Traffic::Police::None;
    float viewDistance=1080;
    float toastTime=0;
    std::string toast;
public:
    Game(const Map& m,const Assets& assets,bool software,bool noAudio,bool compatibility,bool basic):
        map(m),ui(assets),mapView(m),world(m,assets,compatibility,basic),audio(assets,noAudio) {
        if(software||world.basicGraphics()) {
            highGraphics=false;
            viewDistance=650;
        }
        busPreview=LoadRenderTexture(720,300);
        SetTextureFilter(busPreview.texture,TEXTURE_FILTER_BILINEAR);
        cabTexture=assets.texture("cab.png");
        if(cabTexture.id)SetTextureFilter(cabTexture,TEXTURE_FILTER_BILINEAR);
        GenTextureMipmaps(&cabTexture);
        SetTextureFilter(cabTexture,TEXTURE_FILTER_TRILINEAR);
        const char* skyFiles[]={"sky-panorama.jpg","sky-sunset.jpg","sky-night.jpg"};
        for(std::size_t i=0;i<skies.size();++i) {
            skies[i]=assets.texture(skyFiles[i]);
            SetTextureFilter(skies[i],TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(skies[i],TEXTURE_WRAP_REPEAT);
        }
        if(skies[0].id) {
            skyShader=LoadShaderFromMemory(nullptr,skyFragment);
            skyView=GetShaderLocation(skyShader,"skyView");
            skyRain=GetShaderLocation(skyShader,"skyRain");
            skyMode=GetShaderLocation(skyShader,"skyMode");
        }
        minimap=LoadRenderTexture(384,290);
        SetTextureFilter(minimap.texture,TEXTURE_FILTER_BILINEAR);
        const auto initial=std::find_if(map.routes.begin(),map.routes.end(),[](const Route& route){return route.number=="5";});
        selected=initial==map.routes.end()?0:int(initial-map.routes.begin());
        mapView.fit(dispatchRoute());
    }
    ~Game(){
        UnloadRenderTexture(busPreview);
        UnloadTexture(cabTexture);
        for(const auto& sky:skies)if(sky.id)UnloadTexture(sky);
        if(skyView>=0)UnloadShader(skyShader);
        UnloadRenderTexture(minimap);
    }
    const Route& dispatchRoute() const { return reverseStart?reverseRoute:map.routes[selected]; }
    void startDirection(bool reverse) {
        reverseStart=reverse;
        if(reverse)reverseRoute=map.routes[selected].reversed();
        scroll=0;
        mapView.fit(dispatchRoute());
    }
    void say(std::string message) {toast=std::move(message);toastTime=2.6f;}
    void go() {
        trip=std::make_unique<Trip>(dispatchRoute(),buses[model]);screen=Screen::Trip;
        trip->headlights=phase==DayPhase::Night;
        mouseLook=true;
        traffic=std::make_unique<Traffic>(map,trip->route);
        lastArrival=-1;seenCrash=0;notedViolations=0;seenTickets=0;patrolCall=0;
        rain=rainTarget=0.f;
        weatherTime=rainClock=0.f;
        nextWeather=float(GetRandomValue(100,260));previousPolice=Traffic::Police::None;
        audio.reset();
        audio.message("@welcome");
        wasTipped=false;
        world.resetSnowbanks();world.resetCamera();toastTime=0;navigator={1e6f,1e6f};
    }
    void select(int route) {
        selected=(route+int(map.routes.size()))%int(map.routes.size());
        startDirection(reverseStart);
    }
    void switchBus(int amount){const int count=int(buses.size());model=(model+count+amount)%count;}
    void returnMenu(){audio.reset();traffic.reset();trip.reset();mouseLook=false;screen=Screen::Dispatch;mapView.fit(dispatchRoute());}
    void operateDoors() {
        const bool wasOpen=trip->doors;
        std::array<Point,12> queue{},exits{};
        if(!wasOpen&&trip->atStop()) {
            const auto yaw=trip->route.heading(trip->stop().at);
            const Point direction{std::sin(yaw),std::cos(yaw)};
            const auto platform=trip->stop().shelter(direction);
            for(int i=0;i<int(queue.size());++i) {
                queue[i]=traffic->stopFootway(*trip,trip->waitingRider(i));
                const auto forward=(i%2==0?1.f:-1.f)*(8.f+float(i%6)*1.6f);
                exits[i]=traffic->stopFootway(*trip,platform+direction*forward+rightOf(direction)*1.25f);
            }
        }
        const std::string pending=trip->toggleDoors(queue,exits);
        if(!pending.empty()){say(pending);return;}
        toastTime=0;
        audio.doors(trip->doors);
        if(wasOpen) {
            audio.message("@doors");
            if(!trip->finished)audio.message("@next",trip->stop().name);
        } else if(lastArrival!=trip->index) {
            lastArrival=trip->index;
            audio.message("@arrival",trip->stop().name);
            if(trip->index+1==int(trip->route.stops.size()))audio.message("@final");
        }
    }
    void controls() {
        std::array<bool,512> keys{};
        while(const int key=GetKeyPressed())if(key>0&&key<int(keys.size()))keys[key]=true;
        const auto pressed=[&](int key){return keys[key];};
        if(pressed(KEY_F11))toggleFullscreen=true;
        if(pressed(KEY_F2)) {
            highGraphics=!highGraphics;
            if(trip)say(highGraphics?"Динамические тени включены":"Динамические тени выключены");
        }
        if(pressed(KEY_F1)) {
            if(screen==Screen::Help)screen=prior;
            else {prior=screen;screen=Screen::Help;}
            return;
        }
        if(screen==Screen::Help){if(pressed(KEY_ESCAPE))screen=prior;return;}
        if(screen==Screen::Dispatch)return;
        if(screen==Screen::RouteMap){
            if(pressed(KEY_N)||pressed(KEY_ESCAPE))screen=Screen::Trip;
            return;
        }
        if(screen==Screen::Trip&&pressed(KEY_N)){
            scroll=std::min(trip->index,std::max(0,int(trip->route.stops.size())-13));
            mapView.fit(dispatchRoute());
            screen=Screen::RouteMap;
            return;
        }
        if(screen==Screen::Pause||screen==Screen::Finish){
            if(pressed(KEY_ESCAPE)) {
                if(screen==Screen::Pause)screen=Screen::Trip;
                else returnMenu();
            }
            return;
        }
        if(!trip)return;
        if(pressed(KEY_ESCAPE)){screen=Screen::Pause;return;}
        if(pressed(KEY_TAB))mouseLook=!mouseLook;
        if(pressed(KEY_E))operateDoors();
        if(pressed(KEY_R)&&trip->rightBus())say("Возвращаем автобус на колёса");
        if(pressed(KEY_C))world.changeCamera();
        if(pressed(KEY_F)) {
            trip->headlights=!trip->headlights;
            say(trip->headlights?"Фары включены":"Фары выключены");
        }
        if(pressed(KEY_T)) {
            const bool underBridge=trip->heightKnown&&world.surfaceHeight(trip->position,true)-trip->height>1.f;
            if(!trip->falling&&!underBridge&&trip->recover()) {
                traffic->relocate(*trip);
                say("Автобус возвращён к текущей остановке");
            }
        }
        if(pressed(KEY_M)){audio.toggleMute();say(audio.muted()?"Звук выключен":"Звук включён");}
        if(pressed(KEY_V))audio.message(trip->doors?"@arrival":"@next",trip->stop().name,true);
    }
    void syncCursor() {
        const bool active=screen==Screen::Trip&&mouseLook&&IsWindowFocused();
        if(active!=cursorCaptured){
            cursorCaptured=active;
            if(active)DisableCursor();
            else EnableCursor();
        }
    }
    void update(float dt) {
        controls();
        const bool changingFullscreen=toggleFullscreen;
        if(changingFullscreen){
            toggleFullscreen=false;
            ToggleBorderlessWindowed();
        }
        ui.capture();
        const bool previouslyCaptured=cursorCaptured;
        if(cursorCaptured||changingFullscreen)ui.hit=false;
        syncCursor();
        if((cursorCaptured&&previouslyCaptured)||
           (screen==Screen::Trip&&!cursorCaptured&&IsMouseButtonDown(MOUSE_BUTTON_RIGHT)))
            world.look(GetMouseDelta(),GetMouseWheelMove());
        toastTime=std::max(0.0f,toastTime-dt);
        if(screen==Screen::Trip&&trip){
            const bool forward=IsKeyDown(KEY_W)||IsKeyDown(KEY_UP);
            const bool back=IsKeyDown(KEY_S)||IsKeyDown(KEY_DOWN);
            trip->horn=IsKeyDown(KEY_SPACE);
            weatherTime+=dt;
            rainClock+=dt;
            if(weatherTime>nextWeather) {
                rainTarget=GetRandomValue(0,99)<34?.72f:0.f;
                nextWeather=weatherTime+float(GetRandomValue(100,250));
            }
            rain=std::lerp(rain,rainTarget,1.f-std::exp(-dt*.16f));
            const Inputs input{forward,forward&&back,
                float(IsKeyDown(KEY_A)||IsKeyDown(KEY_LEFT))-float(IsKeyDown(KEY_D)||IsKeyDown(KEY_RIGHT)),
                back,winter?1.35f:std::min(1.f,rain/.72f)};
            const int count=std::max(1,int(std::ceil(dt/.019f)));
            for(int i=0;i<count;i++){
                trip->update(dt/count,input);
                world.followRoadHeight(*trip,dt/count);
                if(winter)world.applySnowResistance(*trip);
                traffic->update(*trip,dt/count,&world);
            }
            if(trip->tipped&&!wasTipped) {
                if(world.cockpit())world.changeCamera();
            }
            wasTipped=trip->tipped;
            if(trip->finished)screen=Screen::Finish;
            const auto hit=traffic->latestCrash();
            if(hit.id!=seenCrash) {
                seenCrash=hit.id;
                say(hit.traffic?"Столкновение с транспортом":"Удар о препятствие");
            }
            if(notedViolations!=traffic->violations()) {
                notedViolations=traffic->violations();
                const auto reason=traffic->latestViolation();
                if(notedViolations)say(reason==Violation::Pedestrian?"Наезд на пешехода":
                    reason==Violation::RedLight?"Проезд на красный свет":"Столкновение с транспортом");
            }
            if(seenTickets!=traffic->tickets()) {
                seenTickets=traffic->tickets();
                say("Выписан штраф  "+std::to_string(traffic->lastFine())+" ₽");
            }
            patrolCall=std::max(0.f,patrolCall-dt);
            if(notedViolations>=4&&traffic->police()==Traffic::Police::Following&&patrolCall<=0) {
                std::array<TrafficNoise,32> sources{};
                const auto count=traffic->audible(trip->position,sources);
                if(std::any_of(sources.begin(),sources.begin()+count,[](const TrafficNoise& source){return source.siren>.30f;})) {
                    audio.message("@police",{},true);
                    patrolCall=12.f;
                }
            }
            if(previousPolice!=traffic->police()) {
                if(traffic->police()==Traffic::Police::Following)say("Патруль следует за автобусом");
                else if(previousPolice==Traffic::Police::Checking&&traffic->police()==Traffic::Police::None)
                    say("Проверка завершена. Нарушения сброшены");
                previousPolice=traffic->police();
            }
        }
        audio.update(trip.get(),traffic.get(),screen==Screen::Trip,screen==Screen::Trip||screen==Screen::Finish,winter?0.f:rain,
                     trip?world.viewHeading(trip->yaw):0.f);
        if(!trip||screen==Screen::RouteMap){
            mapView.input(ui,(stopList||screen==Screen::RouteMap)&&ui.over({1100,190,388,576}));
            mapView.update(ui);
        } else if(length(navigator-trip->position)>100) {
            navigator=trip->position;
            BeginTextureMode(minimap);ClearBackground(back);
            mapView.drawLayer(ui,{0,0,384,290},navigator,.30f,trip->route,false);
            EndTextureMode();
        }
    }
    void sky(const Camera3D& camera)const{
        int w=GetScreenWidth(),h=GetScreenHeight();
        const auto id=std::size_t(phase);
        const auto forward=Vector3Subtract(camera.target,camera.position);
        const float yaw=std::atan2(forward.x,forward.z);
        const float pitch=std::atan2(forward.y,std::hypot(forward.x,forward.z));
        const float aspect=float(w)/std::max(1,h);
        constexpr std::array<float,3> panoramaShift{0.f,.336f,0.f};
        const auto panorama=skies[id];
        if(skyView>=0&&panorama.id) {
            const Vector3 view{yaw,pitch,aspect};
            const Vector2 mode{float(id),panoramaShift[id]};
            SetShaderValue(skyShader,skyView,&view,SHADER_UNIFORM_VEC3);
            SetShaderValue(skyShader,skyRain,&rain,SHADER_UNIFORM_FLOAT);
            SetShaderValue(skyShader,skyMode,&mode,SHADER_UNIFORM_VEC2);
            BeginShaderMode(skyShader);
            DrawTexturePro(panorama,{0,0,float(panorama.width),float(panorama.height)},
                           {0,0,float(w),float(h)},{0,0},0,WHITE);
            EndShaderMode();
            return;
        }
        if(panorama.id) {
            // Project the same panorama when the driver accepts no custom shaders.
            constexpr int columns=28, rows=16;
            constexpr float pi=3.141592654f;
            const float tangent=std::tan(camera.fovy*pi/360.f),sinPitch=std::sin(pitch),cosPitch=std::cos(pitch);
            std::array<Vector2,(columns+1)*(rows+1)> samples{};
            auto cell=[&](int x,int y)->Vector2& {return samples[y*(columns+1)+x];};
            for(int y=0;y<=rows;++y)for(int x=0;x<=columns;++x) {
                const float viewX=(2.f*x/columns-1.f)*tangent*aspect;
                const float viewY=(1.f-2.f*y/rows)*tangent;
                const float rayY=sinPitch+viewY*cosPitch,rayZ=cosPitch-viewY*sinPitch;
                cell(x,y)={.5f+(yaw-std::atan2(viewX,rayZ))/(2*pi)+panoramaShift[id],
                    std::clamp(.5f-std::atan2(rayY,std::hypot(viewX,rayZ))/pi,0.f,.503f)};
            }
            rlSetTexture(panorama.id);
            rlBegin(RL_QUADS);
            rlColor4ub(255,255,255,255);
            for(int y=0;y<rows;++y)for(int x=0;x<columns;++x) {
                const auto center=cell(x,y).x;
                const auto emit=[&](int i,int j) {
                    const auto uv=cell(i,j);
                    rlTexCoord2f(center+std::remainder(uv.x-center,1.f),uv.y);
                    rlVertex2f(float(w)*i/columns,float(h)*j/rows);
                };
                emit(x,y);emit(x,y+1);emit(x+1,y+1);emit(x+1,y);
            }
            rlEnd();
            rlSetTexture(0);
        } else {
            constexpr Color top[]={{94,150,194,255},{59,57,98,255},{8,14,34,255}};
            constexpr Color horizon[]={{200,217,217,255},{232,136,83,255},{39,49,73,255}};
            DrawRectangleGradientV(0,0,w,h,top[id],horizon[id]);
        }
        if(rain>.01f)DrawRectangleGradientV(0,0,w,int(h*.75f),
            alpha({62,71,85,255},int(194*rain)),alpha({110,123,136,255},int(145*rain)));
    }
    void rainOverlay() const {
        if(rain<.015f)return;
        const float width=GetScreenWidth(),height=GetScreenHeight();
        for(unsigned i=0;i<420;++i) {
            unsigned seed=i*1664525u+1013904223u;
            seed^=seed>>13;
            const float depth=.20f+float((seed>>8)&255u)/319.f;
            const float y=std::fmod(float(seed&1023u)*.173f+rainClock*(winter?.16f+depth*.18f:.82f+depth*.87f),1.f)*height;
            const float x=std::fmod(float((seed>>12)&1023u)*.119f+rainClock*(winter?.028f:.24f),1.f)*width;
            if(winter){
                DrawCircleV({x+std::sin(rainClock*2.f+float(i))*12.f,y},.8f+depth*2.35f,
                            alpha({235,244,255,255},int(199*rain*depth)));
                continue;
            }
            const Vector2 tip{x+4.f+depth*7.f,y+8.f+depth*25.f};
            DrawLineEx({x,y},tip,.55f+depth*.45f,alpha({179,205,225,255},int(92*rain*depth)));
        }
        if(!winter&&world.cockpit())for(int i=0;i<34;i++) {
            const float y=std::fmod(float(i)*.171f+rainClock*(.032f+.01f*(i%3)),1.f)*height*.65f;
            const float x=std::fmod(float(i)*.349f+rainClock*.0035f,1.f)*width;
            DrawLineEx({x,y},{x-2.f,y+6.f+float(i%7)},1.4f,alpha({211,225,232,255},int(81*rain)));
        }
    }

    void dispatch() {
        DrawRectangle(0,0,int(uiW),int(uiH),back);
        DrawRectangle(0,0,int(uiW),77,header);
        DrawLine(0,77,int(uiW),77,outline);
        ui.logo(43,15);
        ui.text("НКЗ.ТРАНЗИТ",101,16,24,white,true);
        ui.text("АВТОБУСНЫЙ СИМУЛЯТОР",102,45,11,muted,true);
        ui.center("НОВОКУЗНЕЦК  ·  КЕМЕРОВСКАЯ ОБЛАСТЬ",uiW/2,30,14,muted,true);
        if(ui.button({1210,17,157,42},"Полный экран")&&screen==Screen::Dispatch)toggleFullscreen=true;
        if(ui.button({1379,17,178,42},"Управление")&&screen==Screen::Dispatch){prior=screen;screen=Screen::Help;}

        DrawCircle(49,113,4,lime);
        ui.text("ДИСПЕТЧЕРСКАЯ",62,103,15,lime,true);
        ui.text("На линию",41,126,60,white,true);
        const Rectangle searchField{43,205,329,31};
        const bool canSearch=screen==Screen::Dispatch;
        if(canSearch&&ui.hit)editingRouteSearch=ui.over(searchField);
        if(canSearch&&editingRouteSearch) {
            const auto before=routeSearch;
            for(int key=GetCharPressed();key!=0;key=GetCharPressed())
                if(((key>='0'&&key<='9')||key=='*')&&routeSearch.size()<5)routeSearch+=char(key);
            if(IsKeyPressed(KEY_BACKSPACE)&&!routeSearch.empty())routeSearch.pop_back();
            if(before!=routeSearch)routeScroll=0;
        }
        panel(searchField,surface,editingRouteSearch?Color{117,148,72,255}:outline,7);
        ui.text(routeSearch.empty()?"Найти по номеру":routeSearch,54,211,16,routeSearch.empty()?quiet:white);
        if(ui.button({378,205,38,31},"X",false,canSearch&&!routeSearch.empty())) {
            routeSearch.clear();
            routeScroll=0;
        }
        constexpr const char* times[]{"День","Вечер","Ночь"};
        for(int i=0;i<3;++i)
            if(ui.button({43+i*126.f,243,120,31},times[i],phase==DayPhase(i))&&screen==Screen::Dispatch)
                phase=DayPhase(i);

        ui.text("Маршрут",44,289,23,white,true);
        constexpr int visibleRoutes=8;
        std::vector<int> matching;
        for(int i=0;i<int(map.routes.size());++i)
            if(map.routes[i].number.starts_with(routeSearch))matching.push_back(i);
        const int routeCount=int(matching.size());
        const int lastRouteScroll=std::max(0,routeCount-visibleRoutes);
        if(lastRouteScroll>0) {
            const bool canScroll=screen==Screen::Dispatch;
            if(canScroll&&ui.over({43,320,373,visibleRoutes*28.f}))
                routeScroll=std::clamp(routeScroll-int(GetMouseWheelMove()),0,lastRouteScroll);
            if(ui.button({346,285,32,28},"‹",false,canScroll&&routeScroll>0))
                routeScroll=std::max(0,routeScroll-visibleRoutes);
            if(ui.button({384,285,32,28},"›",false,canScroll&&routeScroll<lastRouteScroll))
                routeScroll=std::min(lastRouteScroll,routeScroll+visibleRoutes);
        }
        const int endRoute=std::min(routeScroll+visibleRoutes,routeCount);
        ui.center(std::to_string(routeCount?routeScroll+1:0)+"–"+std::to_string(endRoute)+" из "+
                  std::to_string(routeCount),299,294,14,quiet);
        if(matching.empty())ui.text("Маршрут не найден",54,330,16,quiet);
        for(int row=routeScroll;row<endRoute;row++) {
            const int i=matching[row];
            const auto& route=map.routes[i];
            Rectangle r{43,320+(row-routeScroll)*28.f,373,26};
            const bool active=i==selected;
            panel(r,active?greenish:ui.over(r)?Color{42,54,60,255}:surface,active?Color{117,148,72,255}:outline,7);
            roundBox({r.x+7,r.y+3,42,20},active?lime:Color{43,54,63,255},6);
            ui.center(route.number,r.x+28,r.y+4,15,active?ink:white,true);
            const auto directions=route.start+" – "+route.end;
            const float size=std::min(16.f,16.f*296.f/std::max(1.f,ui.width(directions,16,true)));
            ui.text(directions,r.x+57,r.y+4,size,white,true);
            if(active)DrawCircle(int(r.x+r.width-13),int(r.y+13),3.4f,lime);
            if(ui.over(r)&&ui.hit&&screen==Screen::Dispatch)select(i);
        }

        ui.text("Автобус",44,558,23,white,true);
        if(ui.button({331,553,39,36},"‹")&&screen==Screen::Dispatch)switchBus(-1);
        if(ui.button({377,553,39,36},"›")&&screen==Screen::Dispatch)switchBus(1);
        Rectangle vehicle{43,599,373,150};
        panel(vehicle,{24,30,28,255});
        const auto& b=buses[model];
        const auto texture=busPreview.texture;
        DrawTexturePro(texture,{0,0,float(texture.width),-float(texture.height)},
                       {108,601,305,127},{0,0},0,WHITE);
        DrawRectangleGradientH(44,600,183,148,{24,30,28,255},{24,30,28,0});
        DrawRectangleGradientV(44,683,371,64,{20,25,24,0},{20,25,24,249});
        for(int i=0;i<int(buses.size());i++) {
            const Vector2 dot{393.f-((int(buses.size())-1-i)%13)*13.f,732.f-((int(buses.size())-1-i)/13)*13.f};
            const bool hover=ui.over({dot.x-8,dot.y-9,16,18});
            DrawCircleV(dot,hover?5.f:4.f,i==model?lime:hover?white:quiet);
            if(hover&&ui.hit&&screen==Screen::Dispatch)model=i;
        }
        ui.text(b.type,57,672,12,lime,true);
        ui.text(b.name,57,691,25,white,true);
        ui.text(std::to_string(b.capacity)+" пасс.  ·  "+std::to_string(int(b.topSpeed))+" км/ч",57,724,13,muted);
        const bool shown=std::find(matching.begin(),matching.end(),selected)!=matching.end();
        if(ui.button({43,772,373,60},"Начать рейс",true,shown)&&screen==Screen::Dispatch)go();

        panel({442,104,1116,724},surface,outline,15);
        ui.text("НОВОКУЗНЕЦК  ·  КУЗБАСС",462,119,12,muted,true);
        ui.text("Карта маршрута",461,137,28,white,true);
        if(ui.button({741,119,119,43},"Лето",!winter)&&screen==Screen::Dispatch)winter=false;
        if(ui.button({869,119,119,43},"Зима",winter)&&screen==Screen::Dispatch)winter=true;
        if(ui.button({1365,119,173,43},stopList?"Скрыть список":"Остановки")&&screen==Screen::Dispatch)stopList=!stopList;
        mapView.draw();
        panel({458,191,156,32},alpha(back,231),outline,6);
        DrawCircle(471,207,3,lime);
        ui.text("53.76° С · 87.12° В",483,198,13,muted,true);
        panel({1501,192,42,37},surface,outline,9);
        ui.center("С",1522,195,13,muted,true);
        DrawTriangle({1522,208},{1516,221},{1528,221},lime);
        if(ui.button({1501,239,42,37},"+")&&screen==Screen::Dispatch)mapView.factor(1.38f);
        if(ui.button({1501,281,42,37},"-")&&screen==Screen::Dispatch)mapView.factor(1/1.38f);
        const Rectangle fit{1501,334,42,37};
        if(ui.button(fit,"")&&screen==Screen::Dispatch)mapView.fit(dispatchRoute());
        DrawCircleLines(1522,352,8,muted);DrawCircle(1522,352,2,lime);
        panel({458,746,90,23},alpha(back,235),outline,5);
        float scale=mapView.zoom<.07f?1000:mapView.zoom<.2f?500:100;
        ui.center(meters(scale),503,749,13,muted);
        ui.text("© OpenStreetMap",1418,750,13,white);

        if(stopList&&screen==Screen::Dispatch)showStops();
        const auto& r=map.routes[selected];
        ui.text("Начало рейса",461,793,15,muted,true);
        const bool loop=r.start==r.end;
        if(ui.button({578,785,375,37},loop?r.start+" · туда":r.start,!reverseStart)&&screen==Screen::Dispatch&&reverseStart)
            startDirection(false);
        if(ui.button({963,785,375,37},loop?r.end+" · обратно":r.end,reverseStart)&&screen==Screen::Dispatch&&!reverseStart)
            startDirection(true);
        ui.text(meters(r.distances.back())+"  ·  "+stops(int(r.stops.size())),1350,796,14,white,true);
        DrawLine(43,856,1557,856,outline);
        ui.text("НОВОКУЗНЕЦК, РОССИЯ",44,870,12,quiet,true);
        ui.text("Дороги © OpenStreetMap  ·  Остановки WikiRoutes  ·  Высоты Mapzen / NASA SRTM",987,870,12,quiet);
    }
    void jumpToStop(int index) {
        if(trip->doors||trip->exchanging){say("Перед перемещением закройте двери");return;}
        if(index<trip->index){say("Выберите текущую или следующую остановку");return;}
        if(!trip->skipTo(index))return;
        traffic->relocate(*trip);
        audio.reset();
        audio.message("@arrival",trip->stop().name);
        lastArrival=trip->index;
        navigator={1e6f,1e6f};
        world.resetCamera();
        screen=Screen::Trip;
        say("Перемещение к остановке");
    }
    void routeMap() {
        DrawRectangle(0,0,int(uiW),int(uiH),back);
        ui.text("Карта рейса № "+trip->route.number,43,123,30,white,true);
        ui.text("Выберите остановку впереди",43,175,18,muted);
        ui.text("Предыдущие остановки будут пропущены.",43,210,15,muted);
        ui.text("Закройте двери перед перемещением.",43,237,15,muted);
        if(toastTime>0)ui.text(toast,43,283,15,lime,true);
        if(ui.button({43,311,320,45},"Вернуться в кабину   N"))screen=Screen::Trip;
        mapView.draw();
        if(screen==Screen::RouteMap&&ui.over(mapRect)&&!ui.over({1104,190,384,576})) {
            int hover=-1;
            float radius=10.f;
            const Point center{mapRect.x+mapRect.width*.5f,mapRect.y+mapRect.height*.5f};
            for(int i=trip->index;i<int(trip->route.stops.size());++i) {
                const auto point=center+(trip->route.stops[i].road-mapView.target)*mapView.zoom;
                const float distance=length(point-Point{ui.mouse.x,ui.mouse.y});
                if(distance<radius){radius=distance;hover=i;}
            }
            if(hover>=0) {
                const auto point=center+(trip->route.stops[hover].road-mapView.target)*mapView.zoom;
                DrawCircleLines(int(point.x),int(point.z),9.f,lime);
                if(ui.hit)jumpToStop(hover);
            }
        }
        showStops(true);
    }
    void showStops(bool travel=false) {
        Rectangle r{1104,190,384,576};
        panel(r,{26,34,41,254},{77,96,102,255},9);
        ui.text("Остановки маршрута № "+map.routes[selected].number,1120,204,20,white,true);
        const auto& entries=(travel?trip->route:dispatchRoute()).stops;
        if(ui.over(r))scroll=std::clamp(scroll-int(GetMouseWheelMove()),0,std::max(0,int(entries.size())-13));
        for(int i=0;i<13&&scroll+i<int(entries.size());i++){
            auto& stop=entries[scroll+i];
            Rectangle line{1118,238+i*36.f,354,33};
            if(ui.over(line))roundBox(line,{56,73,71,255},5);
            ui.text(std::to_string(scroll+i+1),line.x+3,line.y+6,14,lime,true);
            ui.text(stop.name,line.x+29,line.y+4,16,white);
            if(ui.hit&&ui.over(line)) {
                if(travel)jumpToStop(scroll+i);
                else mapView.focus(stop.road);
            }
            DrawLine(int(line.x),int(line.y+line.height),int(line.x+line.width),int(line.y+line.height),outline);
        }
        if(ui.button({1120,717,81,33},"Выше"))scroll=std::max(0,scroll-3);
        if(ui.button({1208,717,79,33},"Ниже"))scroll=std::min(std::max(0,int(entries.size())-13),scroll+3);
        ui.text(std::to_string(scroll+1)+"–"+std::to_string(std::min(scroll+13,int(entries.size())))+" из "+std::to_string(entries.size()),1361,722,14,muted);
    }
    void cockpit() const {
        DrawTexturePro(cabTexture,{0,0,float(cabTexture.width),float(cabTexture.height)},
                       {0,0,uiW,uiH},{},0,WHITE);
        const float kph=trip->speed*3.6f;
        auto gauge=[&](int x,float value,float maximum,int interval){
            const auto tick=[&](float reading,float radius) {
                const float angle=2.65f+4.12f*reading/maximum;
                return Vector2{x+radius*std::cos(angle),733+radius*.93f*std::sin(angle)};
            };
            DrawEllipse(x,733,67,61,{26,29,33,255});
            for(int i=0;i<=int(maximum);i+=interval){
                DrawLineEx(tick(i,55),tick(i,61),2,{186,198,213,255});
                const auto p=tick(i,44);
                ui.center(std::to_string(i),p.x,p.y-6,12,white,true);
            }
            DrawLineEx({float(x),733},tick(std::clamp(value,0.f,maximum),54),3,{236,54,38,255});
            DrawCircle(x,733,8,{51,54,56,255});
        };
        gauge(769,kph,120,20);
        gauge(502,.68f+std::fmod(kph,19.f)*.074f,4,1);
        DrawRectangle(598,686,76,80,{8,31,64,255});
        ui.center(std::to_string(int(kph+.5f)),636,690,36,{161,221,255,255},true);
        ui.center(trip->reverse?"R   км/ч":"D   км/ч",636,735,15,white,true);
    }
    void hud() {
        if(world.cockpit())cockpit();
        if(ui.button({22,19,135,45},"Ⅱ   Пауза")&&screen==Screen::Trip)screen=Screen::Pause;
        if(ui.button({1412,19,165,45},"Камера   C")&&screen==Screen::Trip)world.changeCamera();
        panel({535,18,530,51},alpha(back,238),{75,93,97,255},9);
        roundBox({547,24,55,39},lime,7);
        ui.center(trip->route.number,575,28,23,ink,true);
        const auto directions=trip->route.start+" – "+trip->route.end;
        const float headerSize=std::min(21.f,21.f*432.f/std::max(1.f,ui.width(directions,21,true)));
        ui.text(directions,615,31+(21.f-headerSize)*.5f,headerSize,white,true);
        panel({22,85,368,115},alpha(back,235),{74,93,99,255},10);
        ui.text("ОСТАНОВКА "+std::to_string(trip->index+1)+" / "+std::to_string(trip->route.stops.size()),38,97,14,lime,true);
        ui.text(trip->stop().name,38,120,21,white,true);
        const std::string next=trip->missed?"Остановка позади · T для возврата":trip->atStop()?"У посадочной площадки":trip->routeOffset>24?"Вне маршрута · "+meters(std::abs(trip->remaining())):meters(std::abs(trip->remaining()));
        ui.text(next,38,151,16,muted);
        ui.text(trip->route.street(trip->progress),38,176,14,muted);
        panel({22,723,317,124},alpha(back,241),{76,91,93,255},10);
        ui.center(std::to_string(int(trip->speed*3.6f+.5f)),80,734,51,lime,true);
        ui.center(std::string(trip->reverse?"R":"D")+"  /  "+std::to_string(int(trip->limit()))+" КМ/Ч",80,798,12,muted,true);
        if(trip->headlights)ui.text("Фары включены",26,692,15,white,true);
        if(notedViolations>0||seenTickets)ui.text("Нарушения  "+std::to_string(notedViolations),1205,179,16,white,true);
        if(seenTickets)ui.text("Последний штраф  "+std::to_string(traffic->lastFine())+" ₽",1205,203,15,muted);
        if(trip->missed) {
            panel({535,79,530,43},{116,46,24,237},{218,115,74,255},8);
            ui.center("Пропущена остановка · "+trip->stop().name,800,88,18,white,true);
        }
        if(!trip->elevated&&!trip->falling&&!trip->reverse) {
            const Point heading{std::sin(trip->yaw),std::cos(trip->yaw)};
            const auto nose=trip->position+heading*(trip->bus.cabLength()*.487f);
            const Crossing* signal=nullptr;
            float closest=77.f;
            for(const auto& crossing:traffic->crossings()) {
                const auto alignment=dot(crossing.along,heading);
                if(!crossing.controlled||std::abs(alignment)<.77f)continue;
                const auto relative=crossing.center-nose;
                const float advance=dot(relative,heading);
                if(advance<-.2f||advance>=closest||
                   std::abs(dot(relative,rightOf(crossing.along)))>crossing.halfWidth+.35f)continue;
                closest=advance;
                signal=&crossing;
            }
            if(signal) {
                const bool red=signal->red(trip->elapsed);
                const Color color=red?Color{254,103,92,255}:Color{97,235,157,255};
                const float top=trip->missed?130.f:80.f;
                panel({681,top,238,38},alpha(back,238),color,7);
                DrawCircle(700,int(top+19.f),5,color);
                ui.center(red?"Красный свет":"Зелёный свет",805,top+9,17,color,true);
            }
        }
        DrawLine(137,743,137,825,outline);
        ui.text("В салоне  "+std::to_string(trip->passengers)+" / "+std::to_string(trip->bus.capacity),151,747,17,white,true);
        ui.text(trip->doors?"Двери открыты":"Двери закрыты",151,774,15,muted);
        ui.text("Перевезено  "+std::to_string(trip->transported),151,798,15,muted);
        if(trip->damage>.01f)ui.text("Повреждение  "+std::to_string(int(trip->damage*100+.5f))+"%",151,820,14,{236,158,91,255});
        if(traffic->police()!=Traffic::Police::None) {
            const Rectangle response{1203,85,374,83};
            panel(response,alpha(back,238),{96,118,144,255},9);
            DrawCircle(1221,108,4,traffic->police()==Traffic::Police::Following?Color{92,176,248,255}:Color{245,181,99,255});
            ui.text(traffic->police()==Traffic::Police::EnRoute?"ПАТРУЛЬ НАПРАВЛЕН":
                    traffic->police()==Traffic::Police::Checking?"ПРОВЕРКА ДОКУМЕНТОВ":"ПАТРУЛЬ СЛЕДУЕТ ЗА ВАМИ",1234,98,15,white,true);
            ui.text(traffic->police()==Traffic::Police::EnRoute?"Прибытие через "+std::to_string(int(std::ceil(traffic->eta())))+" с":
                    traffic->police()==Traffic::Police::Checking?"Оставайтесь на месте":
                    "Прижмитесь к обочине   "+std::to_string(traffic->activePatrols())+" / "+std::to_string(Traffic::patrolLimit),1220,125,17,muted);
        }

        panel({1307,676,270,171},alpha(back,243),{81,99,103,255},9);
        const auto scale=Point{256.f/236.f,156.f/161.f};
        const auto offset=(trip->position-navigator)*.30f;
        DrawTexturePro(minimap.texture,{74.f+offset.x,64.5f-offset.z,236,-161},{1314,683,256,156},{0,0},0,WHITE);
        for(const auto& car:traffic->all()) {
            const auto delta=(car.position-trip->position)*.30f;
            if(std::abs(delta.x)<114&&std::abs(delta.z)<77)
                DrawCircleV({1442+delta.x*scale.x,761+delta.z*scale.z},car.patrol()?4.f:2.1f,car.patrol()?Color{91,168,250,255}:Color{174,184,184,255});
        }
        DrawCircle(1442,761,7,ink);DrawCircle(1442,761,4.6f,white);
        panel({1325,693,106,23},alpha(back,231),outline,5);
        DrawCircle(1336,704,3,lime);ui.text("НАВИГАЦИЯ",1345,696,11,white,true);
        std::string message;
        if(toastTime>0)message=toast;
        else if(trip->exchanging&&trip->remainingOff)message="Высадка  ·  Пассажиров к выходу "+std::to_string(trip->remainingOff);
        else if(trip->exchanging)message="Посадка  ·  В очереди "+std::to_string(trip->remainingOn);
        else if(trip->ready)message="Посадка и высадка завершены";
        else if(trip->parked)message="Откройте двери для посадки на конечной";
        else if(trip->missed)message="Остановка позади. T — вернуться к остановке";
        if(trip->tipped)message=trip->righting()?"Автобус поднимается":"Автобус перевернулся";
        if(!message.empty()) {
            float width=ui.width(message,17,true)+34;
            const float messageY=world.cockpit()?483.f:730.f;
            panel({800-width/2,messageY,width,41},alpha(back,237),outline,7);
            ui.center(message,800,messageY+9,17,white,true);
        }
        const Rectangle doors{world.cockpit()?936.f:655.f,788,290,54};
        if(trip->tipped) {
            if(ui.button(doors,"Поставить на колёса   R",true,!trip->falling&&!trip->righting())&&screen==Screen::Trip&&trip->rightBus())
                say("Возвращаем автобус на колёса");
        } else if(ui.button(doors,trip->doors?"Закрыть двери   E":"Открыть двери   E",trip->atStop()||trip->doors)&&screen==Screen::Trip){
            operateDoors();
        }
        panel({397,860,806,30},alpha(back,234),outline,6);
        ui.center("W  газ     S  тормоз / назад     A / D  руль     Пробел  сигнал     F  фары     C  камера     N  карта",800,865,15,white);
    }
    void dialog(){
        DrawRectangle(0,0,1600,900,alpha(back,199));
        if(screen==Screen::Help){
            panel({477,169,646,562},surface,{88,107,111,255},14);
            ui.text("Управление",507,195,36,white,true);
            const std::array<std::pair<std::string,std::string>,13> cmds{{
                {"Газ","W / Вверх"},{"Тормоз / задний ход","S / Вниз"},{"Руль","A / D / Стрелки"},{"Двери","E"},{"Первое / третье лицо","C"},
                {"Вращать камеру / показать курсор","Мышь / Tab"},{"Сигнал / фары / вернуться к остановке","Пробел / F / T"},{"Поставить автобус на колёса","R"},{"Звук","M"},{"Повтор объявления","V"},{"Динамические тени","F2"},{"Полноэкранный режим","F11"},{"Пауза","Esc"},
            }};
            for(std::size_t i=0;i<cmds.size();i++){
                float y=254+i*29.f;
                DrawLine(506,int(y+28),1094,int(y+28),outline);
                ui.text(cmds[i].first,507,y,18);
                ui.text(cmds[i].second,1092-ui.width(cmds[i].second,16,true),y+1,16,lime,true);
            }
            ui.text("Остановитесь у отметки, откройте двери и дождитесь посадки.",507,632,17,muted);
            if(ui.button({507,652,586,48},"Закрыть",true))screen=prior;
            return;
        }
        bool done=screen==Screen::Finish;
        panel({491,263,618,375},surface,{89,105,109,255},14);
        ui.text(done?"Рейс завершён":"Рейс на паузе",524,292,40,white,true);
        ui.text(trip->route.start+" – "+trip->route.end,526,345,20,muted);
        if(done){
            ui.text("Перевезено пассажиров  "+std::to_string(trip->transported),526,383,21,lime,true);
            ui.text(stops(int(trip->route.stops.size()))+"  ·  "+std::to_string(std::max(1,int(trip->elapsed/60)))+" мин.",526,414,17,muted);
        } else {
            if(ui.button({525,392,551,51},"Продолжить рейс",true))screen=Screen::Trip;
            if(ui.button({525,455,551,51},viewDistance>1100?"Дальность карты  ·  Высокая":"Дальность карты  ·  Стандартная"))
                viewDistance=viewDistance>1100?1080:1530;
        }
        if(ui.button({525,550,551,51},"В диспетчерскую",done))returnMenu();
    }
    void draw(float dt){
        if(!trip&&(previewModel!=model||previewRoute!=selected)) {
            world.drawBusPreview(busPreview,map.routes[selected],std::size_t(model));
            previewModel=model;
            previewRoute=selected;
        }
        BeginDrawing();ClearBackground(back);
        if(trip&&screen!=Screen::RouteMap){
            const float step=screen==Screen::Trip?dt:0.f;
            const auto camera=world.prepareView(*trip,step);
            sky(camera);
            world.draw(*trip,*traffic,step,viewDistance,ui.bold,highGraphics,rain,phase,winter);
            rainOverlay();
        }
        ui.begin();
        if(!trip)dispatch();else if(screen==Screen::RouteMap)routeMap();else hud();
        if(screen==Screen::Pause||screen==Screen::Finish||screen==Screen::Help)dialog();
        ui.end();EndDrawing();syncCursor();
    }
};
}

#ifdef _WIN32
void installStartupDiagnostics();
void showStartupError(const char* message);
#endif

namespace {
std::ofstream graphicsLog;

void startupTrace(int level,const char* format,va_list args) {
    char message[4096]{};
    std::vsnprintf(message,sizeof message,format,args);
    if(graphicsLog.is_open()) {
        graphicsLog << message << '\n';
        graphicsLog.flush();
    }
    if(level>=LOG_WARNING)std::fprintf(stderr,"%s\n",message);
}
}

int main(int argc,char** argv) {
    bool software=false,noAudio=false,compatibility=false,basic=false;
    for(int i=1;i<argc;++i) {
        const std::string_view option=argv[i];
        if(option=="--software")software=true;
        if(option=="--no-audio")noAudio=true;
        if(option=="--compatible-graphics")compatibility=true;
        if(option=="--safe-graphics")basic=true;
    }
    std::error_code logError;
    const auto logDirectory=std::filesystem::temp_directory_path(logError);
    if(!logError)graphicsLog.open(logDirectory/"NKZ-Transit-graphics.log",std::ios::trunc);
    SetTraceLogCallback(startupTrace);
    SetTraceLogLevel(LOG_INFO);
#ifdef _WIN32
    installStartupDiagnostics();
#endif
    unsigned int flags=FLAG_WINDOW_RESIZABLE|FLAG_VSYNC_HINT;
#ifndef _WIN32
    flags|=FLAG_WINDOW_HIGHDPI;
#endif
    if(!software&&!compatibility&&!basic)flags|=FLAG_MSAA_4X_HINT;
    SetConfigFlags(flags);
    const char* stage="OpenGL 3.3";
    try {
        // Open within smaller displays before resizing. Raylib retains the initial framebuffer offset.
        InitWindow(960,540,"НКЗ.ТРАНЗИТ — автобусный симулятор Новокузнецка");
        if(!IsWindowReady())throw std::runtime_error("Could not initialize the graphics device.");
        SetWindowMinSize(960,540);
        const int monitor=GetCurrentMonitor();
        const int width=std::min(1920,GetMonitorWidth(monitor));
        const int height=std::min(1080,GetMonitorHeight(monitor));
        if(width>=960&&height>=540){
            const int fit=std::min(width,height*16/9);
            const int fittedHeight=fit*9/16;
            const auto origin=GetMonitorPosition(monitor);
            SetWindowSize(fit,fittedHeight);
            SetWindowPosition(int(origin.x)+(GetMonitorWidth(monitor)-fit)/2,
                              int(origin.y)+(GetMonitorHeight(monitor)-fittedHeight)/2);
        }
        SetExitKey(KEY_NULL);
        SetTargetFPS(60);
        stage="Game assets";
        const Assets resources(utfPath(GetApplicationDirectory())/"assets");
        const auto iconBytes=resources.read("nkz.png");
        auto icon=LoadImageFromMemory(".png",iconBytes.data(),int(iconBytes.size()));
        if(IsImageValid(icon)){SetWindowIcon(icon);UnloadImage(icon);}
        Map map(resources.read("novokuznetsk.nkz"));
        map.loadElectric(resources.read("electric-lines.txt"));
        stage="Графика и звук";
        Game game(map,resources,software,noAudio,compatibility,basic);
        SetTraceLogLevel(LOG_WARNING);
        graphicsLog.close();
        stage="Game loop";
        while(!WindowShouldClose()){
            float dt=std::min(.25f,GetFrameTime());
            game.update(dt);game.draw(dt);
        }
    } catch(const std::exception& e) {
        const std::string message=std::string(stage)+"\n"+e.what();
        TraceLog(LOG_ERROR,"%s",message.c_str());
#ifdef _WIN32
        showStartupError(message.c_str());
#endif
        if(IsWindowReady())CloseWindow();
        return 1;
    }
    CloseWindow();return 0;
}
