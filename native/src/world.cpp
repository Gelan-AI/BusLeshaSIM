#include "world.hpp"
#include "terrain_surface.hpp"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <set>
#include <unordered_map>
#include <utility>

namespace {
constexpr float tileSize=252;
constexpr float pi=3.141592654f;
enum Surface {
    Panel,Plaster,Brickwall,Office,Asphalt,Concrete,Grass,Gravel,Roof,Brick,
    Glass,Leaves,PaintBlue,PaintIvory,RoofDark,Water,Plain,SurfaceCount
};
const char* materials[]={"panel","plaster","brickwall","office","asphalt","concrete","grass","gravel",
                         "roof","brick","glass","leaves","paintblue","paintivory","roofdark","water"};
const char* const vertexShader=R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform vec4 crush;
uniform vec2 carExtents;
out vec3 worldPos;
out vec3 normal;
out vec2 uv;
out vec4 color;
void main(){
    vec3 displaced=vertexPosition;
    if(carExtents.x>0.){
        vec2 side=vertexPosition.xz/carExtents;
        float crease=.63+.28*sin(vertexPosition.y*13.+vertexPosition.z*4.);
        displaced.x+=crease*(pow(max(0.,-side.x),3.)*crush.x-pow(max(0.,side.x),3.)*crush.y)*.37;
        displaced.z+=crease*(pow(max(0.,-side.y),4.)*crush.w-pow(max(0.,side.y),4.)*crush.z)*.65;
        displaced.y-=crease*max(crush.z,crush.w)*pow(abs(side.y),3.)*.16;
    }
    worldPos=(matModel*vec4(displaced,1.0)).xyz;
    normal=normalize((matNormal*vec4(vertexNormal,0.0)).xyz);
    uv=vertexTexCoord;
    color=vertexColor;
    gl_Position=mvp*vec4(displaced,1.0);
})";
const char* const fragmentShader=R"(#version 330
in vec3 worldPos;
in vec3 normal;
in vec2 uv;
in vec4 color;
uniform sampler2D texture0;
uniform sampler2D shadowMap;
uniform sampler2D grassMaterial;
uniform sampler2D asphaltMaterial;
uniform sampler2D sidewalkMaterial;
uniform sampler2D gravelMaterial;
uniform sampler2D waterMaterial;
uniform vec3 groundTile;
uniform mat4 sunViewProjection;
uniform vec4 colDiffuse;
uniform vec3 cameraPos;
uniform vec2 finish;
uniform float water;
uniform float tick;
uniform float shadows;
out vec4 finalColor;
const vec3 sunDirection=vec3(-.566,.786,-.249);
float visibility(vec3 n) {
    if(shadows<.5) return 1.;
    vec4 projected=sunViewProjection*vec4(worldPos+n*.035,1.);
    vec3 at=projected.xyz/projected.w*.5+.5;
    if(any(lessThan(at,vec3(.007)))||any(greaterThan(at,vec3(.993)))) return 1.;
    float depth=at.z-(.00048+.00165*(1.-max(0.,dot(n,sunDirection))));
    vec2 stepSize=vec2(1.0/1024.0);
    float lit=0.;
    const vec2 taps[5]=vec2[](vec2(0),vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));
    for(int i=0;i<5;i++){
        vec2 sampleDepth=texture(shadowMap,at.xy+taps[i]*stepSize).rg;
        lit+=float(depth<=dot(sampleDepth,vec2(1.,1./255.)));
    }
    float edge=max(abs(at.x*2.-1.),abs(at.y*2.-1.));
    return mix(lit*.2,1.,smoothstep(.72,.975,edge));
}
vec3 filmic(vec3 x){return clamp((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14),0.,1.);}
vec3 groundColor(int cover,vec2 p,vec2 mx,vec2 my) {
    if(cover<=1)return textureGrad(grassMaterial,p/4.5,mx/4.5,my/4.5).rgb*(cover==1?.69:.58);
    if(cover==2||cover==5)return textureGrad(gravelMaterial,p/8.,mx/8.,my/8.).rgb*(cover==2?.55:.66);
    if(cover==3)return textureGrad(asphaltMaterial,p/8.,mx/8.,my/8.).rgb*.54;
    if(cover==4)return textureGrad(sidewalkMaterial,p/4.2,mx/4.2,my/4.2).rgb*.72;
    if(cover==7)return vec3(.69,.66,.57);
    return textureGrad(waterMaterial,p/13.+vec2(.019,.011)*tick,mx/13.,my/13.).rgb*vec3(.63,.76,.83);
}
int groundId(ivec2 cell,ivec2 size) {
    return int(floor(texelFetch(texture0,clamp(cell,ivec2(0),size-1),0).r*255.+.5));
}
void main(){
    float liquid=water;
    float d=distance(cameraPos,worldPos);
    float lod=clamp(d*.0032-.07,0.,.75);
    vec2 sampleUv=uv+vec2(.02,.012)*tick*liquid;
    vec4 texel;
    vec2 properties=finish;
    if(groundTile.z>0.){
        vec2 p=worldPos.xz;
        vec2 mx=dFdx(p),my=dFdy(p);
        ivec2 size=textureSize(texture0,0);
        vec2 pixel=(p-groundTile.xy)*groundTile.z*vec2(size)-.5;
        ivec2 q=ivec2(floor(pixel));
        vec2 f=fract(pixel);
        int a=groundId(q,size), b=groundId(q+ivec2(1,0),size);
        int c=groundId(q+ivec2(0,1),size), e=groundId(q+ivec2(1,1),size);
        vec3 base=groundColor(a,p,mx,my);
        if(a!=b||a!=c||a!=e){
            vec3 t0=a==b?base:groundColor(b,p,mx,my);
            vec3 t1=a==c?base:groundColor(c,p,mx,my);
            vec3 t2=a==e?base:c==e?t1:b==e?t0:groundColor(e,p,mx,my);
            base=mix(mix(base,t0,f.x),mix(t1,t2,f.x),f.y);
        }
        texel=vec4(base,1.);
        int cover=f.y<.5?(f.x<.5?a:b):(f.x<.5?c:e);
        if(cover==3||cover==7)properties=vec2(.055,.81);
        if(cover==6){liquid=1.;properties=vec2(.47,.35);}
    } else {
        texel=texture(texture0,sampleUv,lod)*colDiffuse*color;
    }
    vec3 n=normalize(normal);
    vec3 v=normalize(cameraPos-worldPos);
    vec3 h=normalize(v+sunDirection);
    float ndl=max(dot(n,sunDirection),0.);
    float direct=visibility(n);
    float facing=max(.03,dot(n,v));
    vec3 base=pow(max(texel.rgb,vec3(.001)), vec3(2.15));
    vec3 sky=mix(vec3(.277,.292,.302),vec3(.535,.571,.639),n.y*.5+.5);
    float sr=mix(99.,9.,properties.y);
    float hot=pow(max(0.,dot(n,h)),sr)*properties.x*(.12+direct*.69);
    float rim=pow(1.-facing,4.)*properties.x;
    vec3 reflected=mix(vec3(.04,.07,.095),vec3(.37,.51,.68),smoothstep(-.25,.84,reflect(-v,n).y));
    vec3 colorLinear=base*(sky+(direct*.99+.06)*ndl*vec3(1.,.928,.81))+reflected*(rim*.34+properties.x*.105)+hot*vec3(1.,.9,.76);
    if(liquid>.5){
        float sparkle=sin(uv.x*12.+uv.y*8.+tick*.81)*sin(uv.x*6.-uv.y*11.+tick*.72);
        colorLinear+=vec3(.043,.079,.098)*max(0.,sparkle);
    }
    vec3 rgb=pow(filmic(colorLinear),vec3(.4545));
    float haze=1.-exp(-pow(d*.00102,1.24));
    vec3 fog=vec3(.674,.757,.802);
    finalColor=vec4(mix(rgb,fog,clamp(haze,0.,.97)),texel.a);
})";
const char* const depthVertex=R"(#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
void main(){gl_Position=mvp*vec4(vertexPosition,1.);}
)";
const char* const depthFragment=R"(#version 330
out vec4 finalColor;
void main(){
    float f=clamp(gl_FragCoord.z,0.,.99999)*255.;
    finalColor=vec4(floor(f)/255.,fract(f),0.,1.);
}
)";
constexpr Vector3 Sun{-0.566f,.786f,-.249f};

Color shift(Color c,float multiple) {
    auto part=[multiple](unsigned char value){return static_cast<unsigned char>(std::clamp(value*multiple,0.0f,255.0f));};
    return {part(c.r),part(c.g),part(c.b),c.a};
}
std::uint32_t mix(std::uint32_t x) {
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu;return x^(x>>16);
}
float random(std::uint32_t seed) {return (mix(seed)&65535u)/65535.0f;}
std::uint32_t seed(Point p) {return mix(static_cast<std::uint32_t>(int(p.x*3.1f))*917u+static_cast<std::uint32_t>(int(p.z*2.7f))*3571u);}
Vector3 v3(Point p,float y) { return {p.x,y,p.z}; }
float cross(Point a,Point b) { return a.x*b.z-a.z*b.x; }
Point midpoint(Bounds b) { return {(b.left+b.right)*.5f,(b.top+b.bottom)*.5f}; }

struct Vertex {Vector3 p;Vector3 normal;Vector2 uv;Color color;};
struct Geometry {
    std::vector<Vertex> vertices;
    void vertex(Vector3 p,Vector3 n,Vector2 uv,Color c) {vertices.push_back({p,n,uv,c});}
    void tri(Vector3 a,Vector3 b,Vector3 c,Vector2 ua,Vector2 ub,Vector2 uc,Color tint,bool up=false) {
        auto n=Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b,a),Vector3Subtract(c,a)));
        if(up&&n.y<0)n=Vector3Negate(n);
        vertex(a,n,ua,tint);vertex(b,n,ub,tint);vertex(c,n,uc,tint);
    }
    void quad(Vector3 a,Vector3 b,Vector3 c,Vector3 d,Color tint=WHITE,float u=1,float v=1) {
        tri(a,b,c,{0,v},{u,v},{u,0},tint);
        tri(a,c,d,{0,v},{u,0},{0,0},tint);
    }
    Mesh upload() const {
        Mesh mesh{};
        if(vertices.empty())return mesh;
        mesh.vertexCount=int(vertices.size());mesh.triangleCount=mesh.vertexCount/3;
        mesh.vertices=static_cast<float*>(MemAlloc(vertices.size()*3*sizeof(float)));
        mesh.normals=static_cast<float*>(MemAlloc(vertices.size()*3*sizeof(float)));
        mesh.texcoords=static_cast<float*>(MemAlloc(vertices.size()*2*sizeof(float)));
        mesh.colors=static_cast<unsigned char*>(MemAlloc(vertices.size()*4));
        for(std::size_t i=0;i<vertices.size();i++) {
            const auto& v=vertices[i];
            mesh.vertices[3*i]=v.p.x;mesh.vertices[3*i+1]=v.p.y;mesh.vertices[3*i+2]=v.p.z;
            mesh.normals[3*i]=v.normal.x;mesh.normals[3*i+1]=v.normal.y;mesh.normals[3*i+2]=v.normal.z;
            mesh.texcoords[2*i]=v.uv.x;mesh.texcoords[2*i+1]=v.uv.y;
            mesh.colors[4*i]=v.color.r;mesh.colors[4*i+1]=v.color.g;mesh.colors[4*i+2]=v.color.b;mesh.colors[4*i+3]=v.color.a;
        }
        UploadMesh(&mesh,false);
        if(mesh.vaoId) {
            MemFree(mesh.vertices);mesh.vertices=nullptr;
            MemFree(mesh.normals);mesh.normals=nullptr;
            MemFree(mesh.texcoords);mesh.texcoords=nullptr;
            MemFree(mesh.colors);mesh.colors=nullptr;
        }
        return mesh;
    }
};
using Batch=std::array<Geometry,SurfaceCount>;
void horizontal(Geometry& b,Vector3 a,Vector3 c,Vector3 d,Color color,float repeat) {
    auto uv=[repeat](Vector3 p){return Vector2{p.x/repeat,p.z/repeat};};
    b.tri(a,c,d,uv(a),uv(c),uv(d),color,true);
}
void box(Geometry& buffer,Vector3 b,Vector3 size,Color color) {
    const auto [x,y,z]=b;const auto [w,h,d]=size;
    const Vector3 a{x-w*.5f,y-h*.5f,z-d*.5f},c{x+w*.5f,y+h*.5f,z+d*.5f};
    const Vector3 p000{a.x,a.y,a.z},p100{c.x,a.y,a.z},p110{c.x,c.y,a.z},p010{a.x,c.y,a.z};
    const Vector3 p001{a.x,a.y,c.z},p101{c.x,a.y,c.z},p111{c.x,c.y,c.z},p011{a.x,c.y,c.z};
    buffer.quad(p001,p101,p111,p011,color);
    buffer.quad(p100,p000,p010,p110,color);
    buffer.quad(p000,p001,p011,p010,color);
    buffer.quad(p101,p100,p110,p111,color);
    buffer.quad(p011,p111,p110,p010,color);
    buffer.quad(p101,p001,p000,p100,color);
}
void ellipsoid(Geometry& buffer,Vector3 center,Vector3 radius,Color color,int slices=10,int rows=6) {
    auto point=[&](int a,int b){
        float th=2*pi*a/slices,lat=pi*(float(b)/rows-.5f);
        return Vector3{center.x+radius.x*std::cos(th)*std::cos(lat),center.y+radius.y*std::sin(lat),center.z+radius.z*std::sin(th)*std::cos(lat)};
    };
    for(int y=0;y<rows;y++)for(int x=0;x<slices;x++){
        auto a=point(x,y),b=point(x+1,y),c=point(x+1,y+1),d=point(x,y+1);
        auto n=[&](Vector3 p){return Vector3Normalize({(p.x-center.x)/radius.x,(p.y-center.y)/radius.y,(p.z-center.z)/radius.z});};
        float u=float(x)/slices,v=float(y)/rows,un=float(x+1)/slices,vn=float(y+1)/rows;
        buffer.vertex(a,n(a),{u,v},color);buffer.vertex(b,n(b),{un,v},color);buffer.vertex(c,n(c),{un,vn},color);
        buffer.vertex(a,n(a),{u,v},color);buffer.vertex(c,n(c),{un,vn},color);buffer.vertex(d,n(d),{u,vn},color);
    }
}
struct Section {float z, halfWidth, low, high, bevel;};
void bodySweep(Geometry& out,std::initializer_list<Section> sections,Color color) {
    auto ring=[](Section s) {
        const float q=s.bevel,w=s.halfWidth,y0=s.low,y1=s.high,z=s.z;
        return std::array<Vector3,8>{{{-w+q,y0,z},{w-q,y0,z},{w,y0+q,z},{w,y1-q,z},
                                     {w-q,y1,z},{-w+q,y1,z},{-w,y1-q,z},{-w,y0+q,z}}};
    };
    auto first=ring(*sections.begin()),old=first;
    for(auto at=sections.begin()+1;at!=sections.end();++at) {
        auto next=ring(*at);
        for(int i=0;i<8;i++){
            int following=(i+1)%8;
            out.quad(old[i],old[following],next[following],next[i],color,1,1);
        }
        old=next;
    }
    for(int i=1;i<7;i++){
        out.tri(first[0],first[i+1],first[i],{.1f,.1f},{.9f,.9f},{.5f,.5f},color);
        out.tri(old[0],old[i],old[i+1],{.1f,.1f},{.5f,.5f},{.9f,.9f},color);
    }
}
enum CarPart { Shell, Windows, Details, Lamps, CarParts };
std::array<Mesh,CarParts> makeCar(VehicleKind kind) {
    std::array<Geometry,CarParts> car;
    auto& paint=car[Shell];
    auto& glass=car[Windows];
    auto& dark=car[Details];
    auto& light=car[Lamps];
    const auto& spec=vehicleSpec(kind);
    const auto len=spec.length,w=spec.width*.5f,h=spec.height;
    const auto n=len*.5f;
    const bool cargo=kind==VehicleKind::Truck||kind==VehicleKind::Flatbed;
    const bool tall=kind==VehicleKind::Van||kind==VehicleKind::CityBus||cargo||kind==VehicleKind::Minibus||kind==VehicleKind::Ambulance;
    const Color black{44,47,50,255},steel{129,140,146,255},tint{178,198,219,255};
    if(kind==VehicleKind::Motorcycle) {
        bodySweep(paint,{{-.62f,.22f,.51f,.69f,.04f},{.02f,.37f,.55f,.91f,.08f},{.63f,.22f,.51f,.81f,.04f}},WHITE);
        box(dark,{0,.77f,-.36f},{.42f,.09f,.69f},black);
        for(float end:{-1.f,1.f})ellipsoid(dark,{0,.36f,end*.74f},{.113f,.357f,.357f},black,12,6);
        box(dark,{0,1.02f,.58f},{.63f,.045f,.055f},steel);
        box(light,{0,.77f,.817f},{.24f,.15f,.05f},{240,230,202,255});
        box(light,{0,.7f,-.87f},{.18f,.08f,.06f},{208,45,43,255});
        // Compact rider silhouette for a moving motorcycle.
        ellipsoid(dark,{0,1.04f,-.05f},{.23f,.27f,.16f},{88,103,116,255},10,6);
        ellipsoid(dark,{0,1.40f,.13f},{.128f,.15f,.133f},{47,53,58,255},12,6);
    } else {
        const float belt=tall?(kind==VehicleKind::CityBus?1.47f:1.55f):h*.60f;
        bodySweep(paint,{{-n,.90f*w,.40f,belt*.92f,.063f},{-n+.28f,w,.31f,belt,.105f},
                         {n-.32f,w,.31f,belt*.95f,.115f},{n,w*.86f,.40f,belt*.85f,.075f}},WHITE);
        const float rear=tall?-n+.09f:(kind==VehicleKind::Hatchback||kind==VehicleKind::Wagon)?-n+.22f:kind==VehicleKind::Pickup?-n*.19f:-n+.7f;
        const float front=tall?n-.10f:n*.53f;
        const float roofRear=tall?rear+.18f:rear+.61f;
        const float roofFront=tall?front-.27f:front-.52f;
        const float width=w*(tall?.91f:.81f);
        if(cargo) {
            box(paint,{0,kind==VehicleKind::Flatbed?1.39f:1.99f,-1.23f},
                {w*1.98f,kind==VehicleKind::Flatbed?.42f:2.52f,len*.60f},WHITE);
            bodySweep(glass,{{n-2.36f,width,1.36f,2.56f,.079f},{n-.22f,width,1.36f,2.56f,.08f}},tint);
            box(paint,{0,2.65f,n-1.30f},{w*1.89f,.15f,2.24f},WHITE);
            if(kind!=VehicleKind::Flatbed)for(float side:{-1.f,1.f})for(int i=0;i<8;i++)
                box(dark,{side*(w*.993f),1.99f,-3.45f+i*.54f},{.021f,2.24f,.032f},{124,130,134,255});
        } else {
            bodySweep(glass,{{rear,width*.97f,belt-.02f,belt+.10f,.039f},
                             {roofRear,width,belt-.03f,h-.10f,.049f},
                             {roofFront,width,belt-.03f,h-.10f,.048f},
                             {front,width*.97f,belt-.041f,belt+.09f,.04f}},tint);
            bodySweep(paint,{{roofRear-.06f,width,h-.14f,h-.04f,.035f},
                             {roofRear+.16f,width,h-.14f,h,.04f},
                             {roofFront-.17f,width,h-.14f,h,.04f},
                             {roofFront+.06f,width,h-.14f,h-.045f,.036f}},WHITE);
            for(float side:{-1.f,1.f})for(int i=0;i<(tall?5:2);i++)
                box(dark,{side*(width+.009f),(h+belt)*.5f,(roofRear+roofFront)*.5f+(i-(tall?2:.5f))*(roofFront-roofRear)/(tall?5:3)},
                    {.035f,(h-belt)*.7f,.043f},black);
            if(kind==VehicleKind::Van) {
                box(paint,{0,(h+belt)*.5f,-len*.24f},{w*1.92f,h-belt-.14f,len*.45f},WHITE);
            }
        }
        const float tire=tall?.42f:.315f;
        for(float side:{-1.f,1.f}) {
            for(float end:{-1.f,1.f}) {
                const Vector3 axle{side*(w-.087f),tire,end*n*(tall?.59f:.61f)};
                ellipsoid(dark,axle,{tall?.168f:.125f,tire,tire},black,14,7);
                ellipsoid(dark,{side*(w+(tall?.059f:.031f)),tire,axle.z},{.021f,tire*.59f,tire*.59f},steel,12,6);
                if(kind==VehicleKind::Truck&&end<0)
                    ellipsoid(dark,{axle.x,axle.y,axle.z-.94f},{.16f,tire,tire},black,12,6);
            }
            box(dark,{side*w*.99f,.665f,n-.052f},{.105f, .20f,.062f},black);
            box(light,{side*w*.721f,.685f,n+.012f},{w*.334f,.105f,.068f},{255,244,208,255});
            box(light,{side*w*.752f,.683f,-n-.013f},{w*.31f,.118f,.074f},{209,43,33,255});
            box(dark,{side*(width+.093f),belt+.12f,front-.13f},{.19f,.071f,.145f},black);
            box(dark,{side*(w+.008f),belt*.84f,-.19f},{.023f,.034f,.15f},steel);
            if(kind==VehicleKind::Patrol)box(dark,{side*(w-.012f),belt*.82f,0},{.032f,.13f,len*.65f},{40,84,157,255});
        }
        box(dark,{0,.52f,n+.013f},{w*1.02f,.144f,.058f},black);
        box(light,{0,.45f,-n-.056f},{.31f,.083f,.043f},{228,228,208,255});
        if(kind==VehicleKind::Pickup) {
            for(float side:{-1.f,1.f})box(paint,{side*w*.91f,belt+.12f,-n*.68f},{.10f,.26f,n*.61f},WHITE);
            box(paint,{0,belt+.13f,-n+.09f},{w*1.89f,.25f,.10f},WHITE);
        }
        if(kind==VehicleKind::Taxi)box(light,{0,h+.054f,.04f},{.39f,.102f,.19f},{252,219,102,255});
        if(kind==VehicleKind::Ambulance) {
            for(float side:{-1.f,1.f}) {
                box(light,{side*w,belt+.23f,-.5f},{.045f,.17f,len*.66f},{186,44,40,255});
                box(light,{side*(w+.025f),belt+.54f,-.72f},{.033f,.46f,.13f},{215,53,44,255});
                box(light,{side*(w+.025f),belt+.54f,-.72f},{.034f,.13f,.46f},{215,53,44,255});
            }
            box(light,{0,h+.08f,n*.67f},{.7f,.13f,.22f},{76,131,206,255});
        }
        if(kind==VehicleKind::Patrol)box(dark,{0,h+.046f,.06f},{.89f,.086f,.21f},{55,61,67,255});
    }
    std::array<Mesh,CarParts> result{};
    for(int i=0;i<CarParts;i++)result[i]=car[i].upload();
    return result;
}

bool inside(Point p,const std::vector<Point>& points) {
    bool found=false;
    for(std::size_t i=0,j=points.size()-1;i<points.size();j=i++){
        const auto a=points[i],b=points[j];
        if((a.z>p.z)!=(b.z>p.z)&&p.x<(b.x-a.x)*(p.z-a.z)/(b.z-a.z)+a.x)found=!found;
    }
    return found;
}
std::vector<std::array<Point,3>> triangulate(std::vector<Point> polygon) {
    std::vector<std::array<Point,3>> tris;
    if(polygon.size()>=2&&length(polygon.front()-polygon.back())<.05f)polygon.pop_back();
    if(polygon.size()<3)return tris;
    float sum=0;
    for(std::size_t i=0;i<polygon.size();i++)sum+=cross(polygon[i]-polygon.front(),polygon[(i+1)%polygon.size()]-polygon.front());
    std::vector<std::size_t> ids(polygon.size());
    if(sum>0)std::iota(ids.begin(),ids.end(),0);
    else std::iota(ids.rbegin(),ids.rend(),0);
    while(ids.size()>2) {
        bool ear=false;
        for(std::size_t i=0;i<ids.size();i++) {
            const auto a=polygon[ids[(i+ids.size()-1)%ids.size()]],b=polygon[ids[i]],c=polygon[ids[(i+1)%ids.size()]];
            if(cross(b-a,c-a)<=.02f)continue;
            bool blocked=false;
            for(std::size_t j=0;j<ids.size();j++) {
                if(j==i||j==(i+1)%ids.size()||j==(i+ids.size()-1)%ids.size())continue;
                const auto p=polygon[ids[j]];
                if(cross(b-a,p-a)>.02f&&cross(c-b,p-b)>.02f&&cross(a-c,p-c)>.02f){blocked=true;break;}
            }
            if(blocked)continue;
            tris.push_back({a,b,c});
            ids.erase(ids.begin()+static_cast<std::ptrdiff_t>(i));ear=true;break;
        }
        if(!ear)break;
    }
    return tris;
}
float distanceToRoad(Point p,const Feature& road) {
    float best=1e6f;
    for(std::size_t i=1;i<road.points.size();i++) {
        const Point a=road.points[i-1],d=road.points[i]-a;
        auto t=std::clamp(dot(p-a,d)/std::max(.0001f,dot(d,d)),0.0f,1.0f);
        best=std::min(best,length(p-a-d*t));
    }
    return best;
}
constexpr float roadW[]={1.4f,5.4f,7.3f,9.3f,13.2f,16.3f,4.0f};
std::int64_t tileKey(int x,int z) {
    return static_cast<std::int64_t>((std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z));
}
using BusSkirts=std::array<Mesh,2>;
Mesh busTire() {
    Geometry g;
    constexpr int n=24;
    auto vertex=[](float x,float radius,int k){
        const float a=2*pi*k/n;
        return Vector3{x,radius*std::sin(a),radius*std::cos(a)};
    };
    constexpr Color rubber{30,33,36,255},sidewall{39,42,45,255},hub{156,164,166,255},cap{73,82,86,255};
    for(int k=0;k<n;k++) {
        g.quad(vertex(-.107f,.461f,k),vertex(.107f,.461f,k),vertex(.107f,.461f,k+1),vertex(-.107f,.461f,k+1),rubber);
        for(float side:{-1.f,1.f}) {
            g.quad(vertex(side*.107f,.461f,k),vertex(side*.148f,.417f,k),vertex(side*.148f,.417f,k+1),vertex(side*.107f,.461f,k+1),rubber);
            g.quad(vertex(side*.148f,.417f,k),vertex(side*.151f,.269f,k),vertex(side*.151f,.269f,k+1),vertex(side*.148f,.417f,k+1),sidewall);
            g.quad(vertex(side*.151f,.269f,k),vertex(side*.155f,.176f,k),vertex(side*.155f,.176f,k+1),vertex(side*.151f,.269f,k+1),hub);
            g.tri(vertex(side*.158f,.0f,0),vertex(side*.155f,.176f,k),vertex(side*.155f,.176f,k+1),{.5f,.5f},{0,1},{1,1},cap);
        }
    }
    for(float side:{-1.f,1.f})for(int i=0;i<6;i++) {
        const float a=pi*i/3;
        box(g,{side*.162f,std::sin(a)*.204f,std::cos(a)*.204f},{.025f,.027f,.027f},sidewall);
    }
    return g.upload();
}
Mesh busSkirt(float length,float width,float height,std::span<const float> axles) {
    Geometry g;
    const float top=height*.50f,wall=width*.497f;
    const int steps=int(std::ceil(length/.085f));
    auto bottom=[&](float z) {
        float y=.435f;
        for(float at:axles) {
            const float dx=(z-at)/.631f;
            if(std::abs(dx)<1.f)y=std::max(y,.444f+.573f*std::sqrt(1-dx*dx));
        }
        return y;
    };
    for(int i=0;i<steps;i++) {
        const float a=std::lerp(-length*.5f+.033f,length*.5f-.033f,float(i)/steps);
        const float b=std::lerp(-length*.5f+.033f,length*.5f-.033f,float(i+1)/steps);
        for(float side:{-1.f,1.f}) {
            const auto v0=Vector3{side*wall,bottom(a),a},v1=Vector3{side*wall,bottom(b),b};
            const auto t0=Vector3{side*wall,top,a},t1=Vector3{side*wall,top,b};
            const Vector2 aLow{a/3.2f,bottom(a)/1.4f},bLow{b/3.2f,bottom(b)/1.4f};
            const Vector2 aHigh{a/3.2f,top/1.4f},bHigh{b/3.2f,top/1.4f};
            if(side>0) {
                g.tri(v1,v0,t0,bLow,aLow,aHigh,WHITE);
                g.tri(v1,t0,t1,bLow,aHigh,bHigh,WHITE);
            } else {
                g.tri(v0,v1,t0,aLow,bLow,aHigh,WHITE);
                g.tri(v1,t1,t0,bLow,bHigh,aHigh,WHITE);
            }
            if(bottom(a)>.45f||bottom(b)>.45f) {
                const Vector3 insideA{side*(wall-.135f),v0.y,a},insideB{side*(wall-.135f),v1.y,b};
                g.quad(v0,v1,insideB,insideA,{64,68,72,255});
            }
        }
    }
    return g.upload();
}

int tile(float coordinate) {return int(std::floor(coordinate/tileSize));}

struct ChunkIndex {
    std::vector<const Feature*> land,water,roads,buildings,props,baseLand,baseWater,baseRoads;
};
struct ChunkMesh {
    std::array<Mesh,SurfaceCount> meshes{};
    int x{},z{};
    Texture2D ground{};
    void release(){
        for(auto& mesh:meshes)if(mesh.vertexCount)UnloadMesh(mesh);
        if(ground.id)UnloadTexture(ground);
    }
};
}

struct World::Data {
    const Map& map;
    Shader shader{},depth{};
    Material caster{},ground{};
    RenderTexture2D shadow{};
    Matrix lightProjection{};
    Point previousShadow{1e6f,1e6f};
    int dentUniform{},extentUniform{},shadowsUniform{},lightUniform{},finishUniform{},groundUniform{},currentFinish=-1;
    std::array<Texture2D,SurfaceCount> textures{};
    std::array<Material,SurfaceCount> surface{};
    int cameraUniform{},waterUniform{},timeUniform{};
    std::unordered_map<std::int64_t,ChunkIndex> index;
    std::unordered_map<std::int64_t,ChunkMesh> chunks;
    Mesh cube{},roundCube{},wheel{},personHead{},signBoard{},shadowPlane{};
    std::array<BusSkirts,buses.size()> skirts{};
    Texture2D contactShadow{};
    std::array<std::array<Mesh,CarParts>,std::size_t(VehicleKind::Count)> carShapes{};
    Texture2D stopTexture{};
    std::string paintedStop;
    Camera3D camera{};
    bool snapCamera=true;
    int cameraMode{};
    float viewYaw{},viewPitch{},orbitDistance=14.5f;
    float frameTime{};
    float driveHeight{};
    float cachedTire{}; // wheel roll angle in radians
    bool entryWarmup=true;

    explicit Data(const Map& data,const Assets& root):map(data) {
        shader=LoadShaderFromMemory(vertexShader,fragmentShader);
        cameraUniform=GetShaderLocation(shader,"cameraPos");
        waterUniform=GetShaderLocation(shader,"water");
        timeUniform=GetShaderLocation(shader,"tick");
        shadowsUniform=GetShaderLocation(shader,"shadows");
        dentUniform=GetShaderLocation(shader,"crush");
        extentUniform=GetShaderLocation(shader,"carExtents");
        lightUniform=GetShaderLocation(shader,"sunViewProjection");
        finishUniform=GetShaderLocation(shader,"finish");
        shader.locs[SHADER_LOC_MATRIX_MODEL]=GetShaderLocation(shader,"matModel");
        shader.locs[SHADER_LOC_MATRIX_NORMAL]=GetShaderLocation(shader,"matNormal");
        shader.locs[SHADER_LOC_MAP_EMISSION]=GetShaderLocation(shader,"shadowMap");
        groundUniform=GetShaderLocation(shader,"groundTile");
        shader.locs[SHADER_LOC_MAP_METALNESS]=GetShaderLocation(shader,"grassMaterial");
        shader.locs[SHADER_LOC_MAP_NORMAL]=GetShaderLocation(shader,"asphaltMaterial");
        shader.locs[SHADER_LOC_MAP_ROUGHNESS]=GetShaderLocation(shader,"sidewalkMaterial");
        shader.locs[SHADER_LOC_MAP_OCCLUSION]=GetShaderLocation(shader,"gravelMaterial");
        shader.locs[SHADER_LOC_MAP_HEIGHT]=GetShaderLocation(shader,"waterMaterial");
        depth=LoadShaderFromMemory(depthVertex,depthFragment);
        caster=LoadMaterialDefault();caster.shader=depth;
        shadow=LoadRenderTexture(1024,1024);
        SetTextureFilter(shadow.texture,TEXTURE_FILTER_POINT);
        SetTextureWrap(shadow.texture,TEXTURE_WRAP_CLAMP);
        for(int i=0;i<SurfaceCount;i++) {
            surface[i]=LoadMaterialDefault();surface[i].shader=shader;
            SetMaterialTexture(&surface[i],MATERIAL_MAP_EMISSION,shadow.texture);
            if(i==Plain)continue;
            textures[i]=root.texture(std::string(materials[i])+".jpg");
            if(!textures[i].id)continue;
            GenTextureMipmaps(&textures[i]);SetTextureFilter(textures[i],TEXTURE_FILTER_ANISOTROPIC_8X);
            SetTextureWrap(textures[i],TEXTURE_WRAP_REPEAT);
            SetMaterialTexture(&surface[i],MATERIAL_MAP_DIFFUSE,textures[i]);
        }
        ground=LoadMaterialDefault();ground.shader=shader;
        SetMaterialTexture(&ground,MATERIAL_MAP_METALNESS,textures[Grass]);
        SetMaterialTexture(&ground,MATERIAL_MAP_NORMAL,textures[Asphalt]);
        SetMaterialTexture(&ground,MATERIAL_MAP_ROUGHNESS,textures[Concrete]);
        SetMaterialTexture(&ground,MATERIAL_MAP_OCCLUSION,textures[Gravel]);
        SetMaterialTexture(&ground,MATERIAL_MAP_HEIGHT,textures[Water]);
        SetMaterialTexture(&ground,MATERIAL_MAP_EMISSION,shadow.texture);
        Geometry unitCube;box(unitCube,{0,0,0},{1,1,1},WHITE);cube=unitCube.upload();
        Geometry rounded;
        bodySweep(rounded,{{-.5f,.460f,-.46f,.46f,.033f},{-.46f,.5f,-.50f,.50f,.045f},{.46f,.5f,-.50f,.50f,.045f},{.5f,.46f,-.46f,.46f,.033f}},WHITE);
        roundCube=rounded.upload();
        for(std::size_t i=0;i<carShapes.size();i++)carShapes[i]=makeCar(static_cast<VehicleKind>(i));
        shadowPlane=GenMeshPlane(1,1,1,1);
        auto soft=GenImageGradientRadial(96,96,.19f,{25,32,38,151},{25,32,38,0});
        contactShadow=LoadTextureFromImage(soft);UnloadImage(soft);
        SetTextureFilter(contactShadow,TEXTURE_FILTER_BILINEAR);
        wheel=busTire();
        for(std::size_t i=0;i<buses.size();i++) {
            const Bus& bus=buses[i];
            const std::array<float,2> fronts{bus.rearAxle,bus.rearAxle+bus.wheelbase};
            skirts[i][0]=busSkirt(bus.cabLength(),bus.width,bus.height,fronts);
            if(bus.articulated()) {
                const std::array<float,1> tail{-bus.trailerLength()*.20f};
                skirts[i][1]=busSkirt(bus.trailerLength(),bus.width,bus.height,tail);
            }
        }
        personHead=GenMeshSphere(.124f,10,9);
        Geometry sign;
        sign.quad({-.5f,-.5f,0},{.5f,-.5f,0},{.5f,.5f,0},{-.5f,.5f,0});
        signBoard=sign.upload();
        auto insert=[&](const std::vector<Feature>& layer,auto member,bool once=false) {
            for(const auto& item:layer) {
                const auto b=item.bounds;
                if(once) {
                    const auto p=midpoint(b);
                    (index[tileKey(tile(p.x),tile(p.z))].*member).push_back(&item);
                    continue;
                }
                for(int x=tile(b.left-13);x<=tile(b.right+13);x++)
                    for(int z=tile(b.top-13);z<=tile(b.bottom+13);z++)
                        (index[tileKey(x,z)].*member).push_back(&item);
            }
        };
        insert(map.land,&ChunkIndex::baseLand);
        insert(map.water,&ChunkIndex::baseWater);
        insert(map.roads,&ChunkIndex::baseRoads);
        insert(map.localLand,&ChunkIndex::land);
        insert(map.localWater,&ChunkIndex::water);
        insert(map.localRoads,&ChunkIndex::roads);
        insert(map.buildings,&ChunkIndex::buildings,true);
        insert(map.props,&ChunkIndex::props,true);
        camera.fovy=58;camera.up={0,1,0};camera.projection=CAMERA_PERSPECTIVE;
    }
    ~Data() {
        for(auto& [key,chunk]:chunks)chunk.release();
        for(auto& material:surface)MemFree(material.maps);
        for(auto& texture:textures)if(texture.id)UnloadTexture(texture);
        UnloadMesh(cube);UnloadMesh(wheel);UnloadMesh(personHead);
        for(auto& sections:skirts)for(auto& mesh:sections)if(mesh.vertexCount)UnloadMesh(mesh);
        UnloadMesh(signBoard);
        UnloadMesh(roundCube);UnloadMesh(shadowPlane);UnloadTexture(contactShadow);
        for(auto& car:carShapes)for(auto& mesh:car)if(mesh.vertexCount)UnloadMesh(mesh);
        if(stopTexture.id)UnloadTexture(stopTexture);
        UnloadRenderTexture(shadow);MemFree(caster.maps);MemFree(ground.maps);UnloadShader(depth);
        UnloadShader(shader);
    }
    float height(Point p)const{
        constexpr float cell=tileSize/12;
        const Point start{std::floor(p.x/cell)*cell,std::floor(p.z/cell)*cell};
        const Point local=(p-start)*(1/cell);
        const float h0=map.terrain.at(start),h1=map.terrain.at(start+Point{cell,cell});
        if(local.x<=local.z) {
            const float edge=map.terrain.at(start+Point{0,cell});
            return h0+local.z*(edge-h0)+local.x*(h1-edge);
        }
        const float edge=map.terrain.at(start+Point{cell,0});
        return h0+local.x*(edge-h0)+local.z*(h1-edge);
    }
    float deck(Point p,const Feature& f)const {
        if(!f.detail)return height(p);
        Point a=f.points.front(),b=f.points.back(),d=b-a;
        float ratio=std::clamp(dot(p-a,d)/std::max(.01f,dot(d,d)),0.0f,1.0f);
        float bridge=std::lerp(height(a),height(b),ratio)+std::sin(pi*ratio)*4.2f;
        return std::max(height(p),bridge);
    }
    float drivingY(Point p) const {
        auto cell=index.find(tileKey(tile(p.x),tile(p.z)));
        if(cell==index.end())return height(p)+.028f;
        const Feature* bridge=nullptr;
        float d=12;
        const auto& roads=cell->second.roads.empty()?cell->second.baseRoads:cell->second.roads;
        for(const auto* road:roads) {
            if(!road->detail||road->kind==6||!Bounds{road->bounds.left-12,road->bounds.top-12,road->bounds.right+12,road->bounds.bottom+12}.contains(p))continue;
            float candidate=distanceToRoad(p,*road);
            if(candidate<d){d=candidate;bridge=road;}
        }
        return bridge?deck(p,*bridge)+.153f:height(p)+.028f;
    }
    Texture2D bakeGround(Bounds bounds,const ChunkIndex* cell) const {
        GroundMask mask(bounds);
        if(cell) {
            const auto& land=cell->land.empty()?cell->baseLand:cell->land;
            const auto& water=cell->water.empty()?cell->baseWater:cell->water;
            const auto& roads=cell->roads.empty()?cell->baseRoads:cell->roads;
            for(const auto* shape:land)mask.polygon(shape->points,shape->kind==1?Ground::Park:shape->kind==2?Ground::Industrial:Ground::Grass);
            for(const auto* shape:water)mask.polygon(shape->points,Ground::Water);
            const auto segments=[&](auto action) {
                for(const auto* road:roads) {
                    if(road->detail)continue;
                    float lineAt=0;
                    for(std::size_t i=1;i<road->points.size();++i) {
                        auto a=road->points[i-1],b=road->points[i];
                        const float distance=length(a-b);
                        if(distance>.075f)action(std::clamp(int(road->kind),0,6),a,b,lineAt,distance);
                        lineAt+=distance;
                    }
                }
            };
            segments([&](int kind,Point a,Point b,float,float) {
                if(kind==6)mask.road(a,b,roadW[kind]*.5f,Ground::Rail);
                else mask.road(a,b,roadW[kind]*.5f+(kind>0?1.2f:0),Ground::Sidewalk);
            });
            segments([&](int kind,Point a,Point b,float,float){
                if(kind>0&&kind<6)mask.road(a,b,roadW[kind]*.5f,Ground::Asphalt);
            });
            segments([&](int kind,Point a,Point b,float at,float distance) {
                if(kind<3||kind>=6)return;
                if(!Bounds{std::min(a.x,b.x)-12,std::min(a.z,b.z)-12,
                           std::max(a.x,b.x)+12,std::max(a.z,b.z)+12}.touches(bounds))return;
                const auto direction=(b-a)*(1/distance);
                const auto side=rightOf(direction)*(roadW[kind]*.5f-.5f);
                mask.stripe(a+side,b+side,.18f);
                mask.stripe(a-side,b-side,.18f);
                for(float start=std::floor(at/11.f)*11.f-at;start<distance;start+=11.f) {
                    const auto from=std::max(0.f,start),to=std::min(distance,start+3.1f);
                    if(to>from)mask.stripe(a+direction*from,a+direction*to,.18f);
                }
            });
        }
        Image image{const_cast<std::uint8_t*>(mask.bytes().data()),GroundMask::resolution,GroundMask::resolution,1,PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
        Texture2D tex=LoadTextureFromImage(image);
        SetTextureFilter(tex,TEXTURE_FILTER_POINT);
        SetTextureWrap(tex,TEXTURE_WRAP_CLAMP);
        return tex;
    }
    void terrain(Batch& batch,Bounds b) const {
        constexpr int subdivisions=12;
        constexpr float step=tileSize/subdivisions;
        auto shade=[](Point p) {
            auto n=.82f+std::sin(p.x*.027f+p.z*.016f)*.04f+std::cos(p.x*.012f-p.z*.021f)*.09f;
            return shift({168,165,148,255},n);
        };
        for(int z=0;z<subdivisions;z++)for(int x=0;x<subdivisions;x++) {
            Point a{b.left+x*step,b.top+z*step},b0{a.x+step,a.z},c{a.x+step,a.z+step},d{a.x,a.z+step};
            auto p=[&](Point q){return v3(q,height(q));};
            horizontal(batch[Grass],p(a),p(d),p(c),shade(a),4.4f);
            horizontal(batch[Grass],p(a),p(c),p(b0),shade(a),4.4f);
        }
    }
    void roadStrip(Geometry& buffer,Point a,Point b,float wa,float wb,float offset,Color tint,float y,const Feature& road,float repeat) const {
        const Point crossfall=rightOf(unit(b-a));
        const auto p=[&](Point point,float width) {
            Point offsetPoint=point+crossfall*width;
            return v3(offsetPoint,(road.detail?deck(point,road):height(offsetPoint))+y);
        };
        auto a0=p(a,offset-wa),a1=p(a,offset+wa),b0=p(b,offset-wb),b1=p(b,offset+wb);
        horizontal(buffer,a0,b0,b1,tint,repeat);horizontal(buffer,a0,b1,a1,tint,repeat);
    }
    void streetLamp(Batch& batch,Point p,float h,float side=1) const {
        float y=height(p);
        box(batch[Plain],v3(p,y+h*.5f),{.13f,h,.13f},{117,122,116,255});
        box(batch[Plain],{p.x,y+h-.12f,p.z+side*.54f},{.08f,.1f,1.21f},{127,134,128,255});
        box(batch[Plain],{p.x,y+h-.23f,p.z+side*1.08f},{.25f,.095f,.46f},{204,205,186,255});
    }
    void roadMesh(Batch& batch,const Feature& f,Bounds extent) const {
        if(f.points.size()<2||!f.bounds.touches({extent.left-14,extent.top-14,extent.right+14,extent.bottom+14}))return;
        const int kind=std::clamp(int(f.kind),0,6);
        const float width=roadW[kind]*.5f;
        float pathAt=0;
        for(std::size_t i=1;i<f.points.size();i++) {
            Point previous=f.points[i-1],next=f.points[i];
            const float distance=length(next-previous);
            if(distance<.08f)continue;
            Point direction=(next-previous)*(1/distance);
            for(float b=0;b<distance;b+=16) {
                const auto a=previous+direction*b,c=previous+direction*std::min(distance,b+16);
                if(!Bounds{std::min(a.x,c.x)-14,std::min(a.z,c.z)-14,std::max(a.x,c.x)+14,std::max(a.z,c.z)+14}.touches(extent))continue;
                float floor=.085f+kind*.004f+(f.detail?.045f:0);
                if(kind!=0&&kind!=6) {
                    for(float side:{-1.f,1.f})
                        roadStrip(batch[Concrete],a,c,.78f,.78f,(width+.77f)*side,{172,173,163,255},floor-.017f,f,4);
                }
                const auto surfaceKind=kind==6?Gravel:kind==0?Concrete:Asphalt;
                Color pavement=kind==0?Color{161,155,145,255}:kind==6?Color{161,154,147,255}:Color{102,105,109,255};
                roadStrip(batch[surfaceKind],a,c,width,width,0,pavement,floor,f,9);
                if(kind>2&&kind<6) {
                    for(float side:{-1.f,1.f})
                        roadStrip(batch[Plain],a,c,.053f,.053f,(width-.46f)*side,{188,189,170,255},floor+.017f,f,1);
                    for(float k=std::floor((pathAt+b)/11)*11-pathAt;k<b+16&&k<distance;k+=11) {
                        auto from=std::max(b,k),to=std::min({distance,b+16,k+3.1f});
                        if(to<=from)continue;
                        roadStrip(batch[Plain],previous+direction*from,previous+direction*to,.068f,.068f,0,{218,214,192,255},floor+.021f,f,1);
                    }
                }
                if(kind==6)for(float side:{-.73f,.73f})
                    roadStrip(batch[Plain],a,c,.06f,.06f,side,{123,120,112,255},floor+.065f,f,1);
            }
            if(kind>=4&&kind<6&&distance>8&&!f.detail) {
                for(float s=std::ceil(pathAt/43)*43-pathAt;s<distance;s+=43) {
                    const Point p=previous+direction*s+rightOf(direction)*(width+1.15f);
                    if(extent.contains(p))streetLamp(batch,p,7.6f);
                }
            }
            pathAt+=distance;
        }
    }
    void building(Batch& batch,const Feature& f)const {
        if(f.points.size()<4)return;
        const auto center=midpoint(f.bounds);
        auto hash=seed(center);
        float area=(f.bounds.right-f.bounds.left)*(f.bounds.bottom-f.bounds.top);
        if(area<14)return;
        int label=f.kind;
        if(!label)label=area<132?1:int(random(hash+1)*4);
        float levels=area<126?1+int(random(hash+4)*2):2+int(random(hash+6)*8);
        float base=height(center)-.15f,h=f.height>1?f.height:levels*3.0f+.7f;
        if(label==4&&f.height<=1)h=area<110?3.5f:6.5f+random(hash+9)*6.f;
        if(label==5&&f.height<=1)h=12.8f;
        h=std::min(h,110.0f);
        const auto wall=label==1?Plaster:label==2?Brickwall:label==3?Office:label==4?Brick:label==5?Plaster:Panel;
        const auto roof=label==4||label==5?Roof:RoofDark;
        Color tint=shift({227,223,210,255},.88f+random(hash+7)*.14f);
        const auto triangle=triangulate(f.points);
        for(const auto& t:triangle) {
            auto p=[&](Point q){return v3(q,base+h);};
            horizontal(batch[roof],p(t[0]),p(t[1]),p(t[2]),shift(tint,.9f),5);
        }
        bool flip=false;
        float winding=0;
        for(std::size_t i=1;i<f.points.size();i++)winding+=cross(f.points[i-1]-center,f.points[i]-center);
        flip=winding>0;
        for(std::size_t i=1;i<f.points.size();i++) {
            auto a=f.points[i-1],b=f.points[i];if(flip)std::swap(a,b);
            float len=length(b-a);
            if(len<.2f)continue;
            auto av=v3(a,std::min(base,height(a))-.55f),bv=v3(b,std::min(base,height(b))-.55f);
            float u=std::max(.5f,std::round(len/3.4f)*.5f);
            float v=std::max(.5f,std::round(h/3.1f)*.5f);
            batch[wall].quad(av,bv,v3(b,base+h),v3(a,base+h),tint,u,v);
            if(len>5) {
                auto p0=v3(a,base+h-.09f),p1=v3(b,base+h-.09f);
                const Point down=rightOf(unit(b-a))*.15f;
                batch[Concrete].quad(p0,p1,v3(b+down,base+h+.065f),v3(a+down,base+h+.065f),{199,190,170,255},u,.16f);
            }
        }
        if(area>310&&area<1800&&random(hash+723)<.67f&&inside(center,f.points)) {
            box(batch[Concrete],v3(center,base+h+.53f),{2.25f,1.06f,3.8f},{166,162,150,255});
            box(batch[Roof],v3(center,base+h+1.075f),{2.49f,.13f,4.14f},{174,174,169,255});
        }
    }
    void tree(Batch& batch,Point p,float h,std::uint32_t hash)const {
        const float y=height(p),w=h*(.26f+random(hash)*.08f);
        Color wood=hash%3==0?Color{180,170,149,255}:Color{121,102,76,255};
        Color green=shift({156,177,128,255},.91f+random(hash+6)*.22f);
        box(batch[Brick],v3(p,y+h*.31f),{w*.12f,h*.62f,w*.12f},wood);
        ellipsoid(batch[Leaves],v3(p,y+h*.75f),{w,h*.3f,w*.87f},green,9,5);
        for(int k=0;k<2;k++){
            const float a=pi*k+random(hash+8);
            Point part=p+Point{std::cos(a),std::sin(a)}*(w*.55f);
            ellipsoid(batch[Leaves],v3(part,y+h*(.62f+random(hash+k+52)*.2f)),{w*.75f,h*.19f,w*.66f},shift(green,.92f+k*.035f),8,4);
        }
    }
    ChunkMesh build(int x,int z) const {
        const Bounds b{x*tileSize,z*tileSize,(x+1)*tileSize,(z+1)*tileSize};
        Batch batch;
        terrain(batch,b);
        const auto cell=index.find(tileKey(x,z));
        if(cell!=index.end()) {
            const auto& c=cell->second;
            const auto& land=c.land.empty()?c.baseLand:c.land;
            const auto& water=c.water.empty()?c.baseWater:c.water;
            const auto& roads=c.roads.empty()?c.baseRoads:c.roads;
            for(const auto* road:roads) {
                if(road->detail) {
                    const auto center=midpoint(road->bounds);
                    if(tile(center.x)==x&&tile(center.z)==z)roadMesh(batch,*road,road->bounds);
                } else if(road->kind>=4&&road->kind<6) {
                    for(std::size_t i=1;i<road->points.size();++i) {
                        const auto a=road->points[i-1],next=road->points[i];
                        const float distance=length(next-a);
                        if(distance<18)continue;
                        const Point direction=(next-a)*(1/distance);
                        for(float at=23;at<distance;at+=43) {
                            const Point lamp=a+direction*at+rightOf(direction)*(roadW[road->kind]*.5f+1.15f);
                            if(b.contains(lamp))streetLamp(batch,lamp,7.6f);
                        }
                    }
                }
            }
            for(auto* f:c.buildings)building(batch,*f);
            for(auto* prop:c.props) {
                const auto p=prop->points.front();
                if(prop->kind==0)tree(batch,p,std::clamp(prop->height,3.0f,24.0f),seed(p));
                else streetLamp(batch,p,prop->height);
            }
            int plants=0;
            auto hash=seed(midpoint(b));
            for(int i=0;i<125&&plants<24;i++) {
                const Point p{b.left+random(hash+i*7)*tileSize,b.top+random(hash+i*7+1)*tileSize};
                bool green=false;
                for(auto* f:land)if(f->kind==1&&f->bounds.contains(p)&&inside(p,f->points)){green=true;break;}
                if(!green&&i>33)continue;
                if(std::any_of(water.begin(),water.end(),[&](const Feature* f){return f->bounds.contains(p)&&inside(p,f->points);} ))continue;
                if(std::any_of(c.buildings.begin(),c.buildings.end(),[&](const Feature* f){return f->bounds.contains(p);} ))continue;
                bool near=false;
                for(auto* r:roads) {
                    const auto rb=r->bounds;
                    if(!Bounds{rb.left-12,rb.top-12,rb.right+12,rb.bottom+12}.contains(p))continue;
                    if(distanceToRoad(p,*r)<roadW[std::min(6,int(r->kind))]*.5f+2.2f) {near=true;break;}
                }
                if(near)continue;
                tree(batch,p,green?4.7f+random(hash+i*3)*7.f:4.f+random(hash+i*3)*5.f,hash+i);
                ++plants;
            }
        }
        ChunkMesh result{};result.x=x;result.z=z;
        result.ground=bakeGround(b,cell==index.end()?nullptr:&cell->second);
        for(int s=0;s<SurfaceCount;s++)result.meshes[s]=batch[s].upload();
        return result;
    }
    void stream(Point point,Point forward,float range) {
        const int x=tile(point.x),z=tile(point.z),r=int(std::ceil(range/tileSize));
        for(auto it=chunks.begin();it!=chunks.end();) {
            if(std::abs(it->second.x-x)>r+1||std::abs(it->second.z-z)>r+1) {
                it->second.release();it=chunks.erase(it);
            } else ++it;
        }
        struct Requested {int x,z;float priority;};
        std::vector<Requested> requests;
        for(int dz=-r;dz<=r;dz++)for(int dx=-r;dx<=r;dx++) {
            int nx=x+dx,nz=z+dz;
            Point v{(nx+.5f)*tileSize-point.x,(nz+.5f)*tileSize-point.z};
            float d=length(v);
            if(d>range+tileSize*.43f||(d>tileSize*1.55f&&dot(v,forward)<-tileSize*1.35f)||chunks.contains(tileKey(nx,nz)))continue;
            requests.push_back({nx,nz,d-dot(v,forward)*.36f});
        }
        std::sort(requests.begin(),requests.end(),[](auto a,auto b){return a.priority<b.priority;});
        const std::size_t budget=entryWarmup?10:2;
        for(std::size_t i=0;i<std::min(budget,requests.size());i++) {
            const auto req=requests[i];
            chunks.emplace(tileKey(req.x,req.z),build(req.x,req.z));
        }
        entryWarmup=false;
    }
    void object(Mesh mesh,Surface mat,Vector3 position,Vector3 scale,Color color,float yRotation=0,Matrix rotation=MatrixIdentity()) {
        if(!mesh.vertexCount)return;
        finish(mat);
        auto& m=surface[mat];
        auto transform=MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixScale(scale.x,scale.y,scale.z),rotation),MatrixRotateY(yRotation)),MatrixTranslate(position.x,position.y,position.z));
        m.maps[MATERIAL_MAP_DIFFUSE].color=color;
        DrawMesh(mesh,m,transform);
        m.maps[MATERIAL_MAP_DIFFUSE].color=WHITE;
    }
    void finish(Surface material) {
        if(currentFinish==material)return;
        currentFinish=material;
        Vector2 value{.027f,.91f};
        if(material==Glass)value={.75f,.15f};
        else if(material==PaintBlue||material==PaintIvory)value={.31f,.29f};
        else if(material==Asphalt)value={.085f,.81f};
        else if(material==Water)value={.55f,.34f};
        else if(material==Roof)value={.15f,.58f};
        SetShaderValue(shader,finishUniform,&value,SHADER_UNIFORM_VEC2);
    }
    void drawShadow(Point center) {
        Camera3D sun{};
        const auto target=v3(center,height(center)+4.0f);
        sun.position=Vector3Add(target,Vector3Scale(Sun,115.f));
        sun.target=target;sun.up={0,1,0};sun.fovy=148;sun.projection=CAMERA_ORTHOGRAPHIC;
        BeginTextureMode(shadow);
        ClearBackground(WHITE);
        BeginMode3D(sun);
        lightProjection=MatrixMultiply(rlGetMatrixModelview(),rlGetMatrixProjection());
        rlDisableBackfaceCulling();
        for(const auto& [key,chunk]:chunks) {
            const auto offset=Point{(chunk.x+.5f)*tileSize,(chunk.z+.5f)*tileSize}-center;
            if(length(offset)>250)continue;
            for(Surface s:{Panel,Plaster,Brickwall,Office,Roof,Brick,RoofDark,Leaves}) {
                if(chunk.meshes[s].vertexCount)DrawMesh(chunk.meshes[s],caster,MatrixIdentity());
            }
        }
        rlEnableBackfaceCulling();
        EndMode3D();
        EndTextureMode();
        previousShadow=center;
    }
    void groundShadow(Point center,float floor,float width,float length,float yaw,float intensity=1) {
        auto& diffuse=surface[Plain].maps[MATERIAL_MAP_DIFFUSE];
        const auto old=diffuse.texture;
        diffuse.texture=contactShadow;
        object(shadowPlane,Plain,v3(center,floor+.045f),{width,1,length},{255,255,255,static_cast<unsigned char>(std::clamp(int(217*intensity),0,255))},yaw);
        diffuse.texture=old;
    }
    void vehicle(const Vehicle& traffic) {
        const auto& spec=vehicleSpec(traffic.kind);
        const float y=drivingY(traffic.position);
        groundShadow(traffic.position+Point{.33f,.21f},y,spec.width*1.7f,spec.length*1.3f,traffic.yaw,.75f);
        const auto& parts=carShapes[std::size_t(traffic.kind)];
        const float tip=traffic.roll;
        const float halfHeight=spec.height*.49f;
        const float floorOffset=std::max(0.f,std::abs(std::cos(tip))*halfHeight+
            std::abs(std::sin(tip))*spec.width*.5f-halfHeight*std::cos(tip));
        const auto origin=v3(traffic.position,y+floorOffset);
        const auto roll=MatrixRotateZ(tip);
        const Vector2 extents{spec.width*.5f,spec.length*.5f};
        SetShaderValue(shader,extentUniform,&extents,SHADER_UNIFORM_VEC2);
        SetShaderValue(shader,dentUniform,traffic.dents.data(),SHADER_UNIFORM_VEC4);
        object(parts[Shell],PaintIvory,origin,{1,1,1},shift(traffic.paint,1-.36f*traffic.damage),traffic.yaw,roll);
        object(parts[Windows],Glass,origin,{1,1,1},WHITE,traffic.yaw,roll);
        object(parts[Details],Plain,origin,{1,1,1},WHITE,traffic.yaw,roll);
        object(parts[Lamps],Plain,origin,{1,1,1},WHITE,traffic.yaw,roll);
        const Vector2 normalMesh{};
        SetShaderValue(shader,extentUniform,&normalMesh,SHADER_UNIFORM_VEC2);
        const Point forward{std::sin(traffic.yaw),std::cos(traffic.yaw)}, right=rightOf(forward);
        if(traffic.braking&&!traffic.detached)for(float side:{-1.f,1.f}) {
            auto lamp=traffic.position-forward*(spec.length*.5f+.027f)+right*(side*spec.width*.37f);
            block(v3(lamp,y+.696f),{.16f,.068f,.067f},{252,54,30,255},Plain,traffic.yaw);
        }
        if(traffic.patrol()&&!traffic.detached)for(int i=0;i<2;i++) {
            const bool pulse=int(frameTime*8)%2==i;
            const Color tint=i==0?(pulse?Color{60,179,255,255}:Color{31,64,127,255}):
                                  (pulse?Color{255,54,41,255}:Color{98,25,24,255});
            const auto p=traffic.position+right*(i==0?-.24f:.24f);
            block(v3(p,y+spec.height+.104f),{.34f,.09f,.19f},tint,Plain,traffic.yaw);
        }
    }
    void block(Vector3 pos,Vector3 size,Color col,Surface mat=Plain,float yaw=0) {object(cube,mat,pos,size,col,yaw);}
    void paintSign(const Stop& stop,Font font) {
        if(paintedStop==stop.name)return;
        paintedStop=stop.name;
        if(stopTexture.id)UnloadTexture(stopTexture);
        auto board=GenImageColor(512,96,{37,71,94,255});
        ImageDrawRectangle(&board,0,85,512,11,{129,158,168,255});
        const auto textWidth=MeasureTextEx(font,stop.name.c_str(),42,0).x;
        const float size=std::min(42.0f,42.0f*460/std::max(textWidth,1.0f));
        ImageDrawTextEx(&board,font,stop.name.c_str(),{18,22},size,0,{233,238,231,255});
        stopTexture=LoadTextureFromImage(board);
        UnloadImage(board);
        GenTextureMipmaps(&stopTexture);
        SetTextureFilter(stopTexture,TEXTURE_FILTER_TRILINEAR);
    }
    void pedestrian(Point point,float yaw,int style,float step) {
        struct Wardrobe {
            Color jacket,pants,skin,hair,accent;
            float stature,width;
        };
        static constexpr Wardrobe outfits[]={
            {{179,108,49,255},{75,80,86,255},{193,145,115,255},{78,54,30,255},{249,173,39,255},1.06f,.94f},
            {{101,128,81,255},{78,70,62,255},{212,171,139,255},{105,72,48,255},{176,198,101,255},.95f,1.04f},
            {{91,99,141,255},{54,66,79,255},{147,96,72,255},{50,37,29,255},{213,83,115,255},1.12f,1.05f},
            {{195,124,145,255},{58,70,75,255},{218,174,151,255},{95,48,44,255},{244,211,197,255},.84f,.86f},
            {{63,121,147,255},{59,65,66,255},{203,153,119,255},{63,52,42,255},{218,223,227,255},1.03f,1.03f},
            {{155,87,63,255},{75,78,64,255},{213,171,142,255},{131,114,94,255},{244,196,62,255},.91f,1.12f},
            {{196,186,149,255},{67,86,103,255},{181,123,89,255},{49,39,37,255},{211,75,43,255},1.1f,1.03f},
            {{74,91,117,255},{52,60,78,255},{224,182,147,255},{113,82,41,255},{141,201,178,255},1.00f,.92f},
            {{125,82,131,255},{100,106,108,255},{196,149,116,255},{66,57,51,255},{248,201,102,255},.98f,1.11f},
            {{86,132,108,255},{70,71,81,255},{165,112,87,255},{43,34,32,255},{71,105,73,255},1.08f,1.09f},
        };
        style=std::abs(style)%int(std::size(outfits));
        const auto& o=outfits[style];const auto s=o.stature,w=o.width;
        const Point f{std::sin(yaw),std::cos(yaw)},r{std::cos(yaw),-std::sin(yaw)};
        const float y=height(point)+.045f;
        const float move=step==0?0:std::sin(step)*.145f;
        const float breathing=std::sin(frameTime*1.6f+style*.72f)*.011f;
        auto at=[&](float x,float a,float z){return v3(point+r*(x*w)+f*z,y+a*s);};
        auto piece=[&](float x,float a,float z,Vector3 size,Color c){block(at(x,a,z),size,c,Plain,yaw);};
        auto soft=[&](float x,float a,float z,Vector3 size,Color c){
            object(personHead,Plain,at(x,a,z),size,c,yaw);
        };
        object(roundCube,PaintIvory,at(0,1.16f+breathing,0),{.392f*w,.52f*s,.258f},o.jacket,yaw);
        piece(0,1.45f,.008f,{.127f,.135f*s,.109f},o.skin);
        soft(0,1.594f+breathing,.015f,{.90f,1.09f*s,.89f},o.skin);
        soft(0,1.657f+breathing,-.023f,{1.f,.82f*s,.93f},o.hair);
        piece(.005f,1.582f+breathing,.128f,{.045f,.055f,.036f},o.skin);
        piece(0,1.347f,.132f,{.29f*w,.045f*s,.026f},shift(o.accent,.74f));
        for(float side:{-1.f,1.f}) {
            const float bounce=side*move;
            object(roundCube,Plain,at(side*.094f,.52f,bounce),{.146f*w,.70f*s,.148f},o.pants,yaw,MatrixRotateX(bounce*1.44f));
            object(roundCube,Plain,at(side*.244f,1.144f,-bounce*.72f),{.129f*w,.46f*s,.127f},o.jacket,yaw,MatrixRotateX(-bounce*1.52f));
            soft(side*.244f,.886f,-bounce,{.44f,.56f,.44f},o.skin);
            piece(side*.102f,.087f,bounce*1.8f+.054f,{.156f,.13f,.238f},{50,53,53,255});
        }
        if(style==0||style==5||style==7){
            piece(0,1.15f,-.163f,{.32f,.326f*s,.156f},o.accent);
            piece(0,1.2f,-.252f,{.24f,.171f,.028f},shift(o.accent,.76f));
        }
        if(style==1||style==4||style==9) {
            soft(0,1.705f,.003f,{1.14f,.57f,1.08f},o.accent);
            if(style==9)for(float side:{-1.f,1.f})
                soft(side*.086f,1.756f,.041f,{.39f,.50f,.40f},{124,177,70,255});
            else piece(0,1.658f,.096f,{.25f,.025f,.14f},o.accent);
        }
        if(style==2||style==7)for(float side:{-1.f,1.f}) {
            piece(side*.111f,1.601f,.018f,{.047f,.102f,.071f},o.accent);
        }
        if(style==3) {
            piece(0,1.466f,.067f,{.236f,.096f,.136f},o.accent);
            piece(.067f,1.366f,.137f,{.09f,.166f,.022f},o.accent);
        }
        if(style==6||style==8) {
            piece(.271f,.731f,.028f,{.285f,.338f,.132f},o.accent);
            piece(.271f,.915f,.028f,{.145f,.031f,.07f},shift(o.accent,.71f));
        }
    }
    void canopy(const Trip& trip) {
        auto& s=trip.stop();
        Point forward{std::sin(trip.route.heading(s.at)),std::cos(trip.route.heading(s.at))};
        Point r=rightOf(forward);
        Point platform=s.road+r*std::clamp(std::abs(dot(s.platform-s.road,r)),5.9f,12.5f);
        const float base=height(platform);
        const float yaw=std::atan2(forward.x,forward.z);
        auto p=[&](float x,float y,float z){return v3(platform+r*x+forward*z,base+y);};
        auto part=[&](float x,float y,float z,Vector3 size,Color c,Surface m=Plain){block(p(x,y,z),size,c,m,yaw);};
        const Color steel{57,71,77,255}, glass{144,174,183,255};
        part(.1f,.041f,0,{2.7f,.102f,9.2f},{185,181,160,255},Concrete);
        part(.2f,2.50f,0,{2.0f,.16f,5.5f},steel,Roof);
        for(float end:{-2.55f,2.55f}) {
            part(1.03f,1.21f,end,{.09f,2.44f,.13f},steel);
            part(-.66f,1.21f,end,{.08f,2.44f,.1f},steel);
            part(.43f,1.25f,end,{1.14f,1.52f,.055f},glass,Glass);
        }
        for(float end:{-1.78f,0.f,1.78f}) {
            part(1.f,1.31f,end,{.055f,1.88f,1.62f},glass,Glass);
            part(.97f,1.24f,end,{.08f,2.34f,.06f},steel);
        }
        part(.66f,.49f,-.7f,{.59f,.08f,2.65f},{177,157,120,255},Brick);
        part(-1.07f,1.56f,3.85f,{.09f,3.12f,.09f},steel);
        part(-1.05f,2.91f,3.85f,{.13f,.45f,.40f},{25,95,147,255});
        part(-1.12f,2.91f,3.85f,{.04f,.25f,.235f},{238,241,232,255});
        const auto original=surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture;
        surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture=stopTexture;
        object(signBoard,Plain,p(-.82f,2.71f,0),{3.9f,.61f,1},WHITE,yaw+pi*.5f);
        surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture=original;
        const int total=std::min(10,trip.queued());
        const int count=trip.ready?0:trip.exchanging?std::min(total,int(std::ceil(total*float(trip.remainingOn)/std::max(1,trip.totalOn)))):total;
        for(int i=0;i<count;i++) {
            const bool walking=trip.exchanging&&trip.remainingOff==0&&i==count-1;
            const float stride=walking?std::clamp((.40f-trip.exchangeTimer)*2.5f,0.f,1.f):0.f;
            const float z=-4.15f+i*.91f,x=-.48f+float(i%2)*.31f-stride*2.35f;
            pedestrian(platform+r*x+forward*z,yaw+1.57f,i+trip.index*11,walking?frameTime*9:0);
        }
        if(trip.exchanging&&trip.totalOff>trip.remainingOff) {
            for(int i=0;i<std::min(3,trip.totalOff-trip.remainingOff);i++) {
                const float remaining=std::clamp(trip.exchangeTimer*2.9f,0.f,1.f);
                const auto p0=platform-r*(2.5f+remaining*1.35f-i*.5f)+forward*(3.25f+i*1.16f);
                pedestrian(p0,yaw-1.6f,trip.index*19+i+4,frameTime*9+i);
            }
        }
        for(float side:{-1.f,1.f})for(float along:{-3.8f,3.8f}){
            Point q=s.road+r*1.75f+forward*along+r*side*1.65f;
            block(v3(q,drivingY(q)+.01f),{.10f,.022f,1.18f},{203,230,102,255},Plain,yaw);
        }
    }

    void busSegment(const Trip& trip,Point position,float yaw,float floor,float length,
                    std::span<const float> axles,Mesh skirt,bool cab,bool tail) {
        const Point f{std::sin(yaw),std::cos(yaw)},r=rightOf(f);
        const float nose=length*.5f,half=trip.bus.width*.5f,h=trip.bus.height;
        const Color paint=shift(trip.bus.paint,1-.285f*trip.damage),roof=trip.bus.roof,accent=trip.bus.accent;
        const Color frame{39,48,54,255},glass{156,174,191,255};
        const Surface metal=paint.b>paint.r+30?PaintBlue:PaintIvory;
        auto at=[&](float x,float height,float z){return v3(position+r*x+f*z,floor+height);};
        auto part=[&](float x,float height,float z,Vector3 size,Color color,Surface mat=Plain,float rotation=0) {
            block(at(x,height,z),size,color,mat,yaw+rotation);
        };
        auto round=[&](float y,float z,float w,float height,float depth,Color color,Surface mat) {
            object(roundCube,mat,at(0,y,z),{w,height,depth},color,yaw);
        };
        object(skirt,metal,at(0,0,0),{1.f,1.f,1.f},paint,yaw);
        round(.74f,0,trip.bus.width-.65f,.59f,length-.14f,frame,Plain);
        round(h*.548f,0,trip.bus.width-.095f,.27f,length-.11f,accent,PaintIvory);
        round(h*.751f,0,trip.bus.width-.11f,h*.39f,length-.13f,frame,PaintIvory);
        round(h*.966f,0,trip.bus.width-.071f,.235f,length-.14f,roof,PaintIvory);
        round(h+.099f,-length*.10f,trip.bus.width*.61f,.21f,length*.39f,roof,PaintIvory);
        for(int i=0;i<6;i++)part(0,h+.209f,-length*.19f+i*.145f,{1.14f,.011f,.027f},frame);
        if(cab) {
            part(0,h*.75f,nose-.052f,{trip.bus.width*.852f,h*.336f,.045f},glass,Glass);
            part(0,h*.904f,nose-.018f,{1.85f,.23f,.037f},{39,46,48,255});
            round(.53f,nose-.02f,trip.bus.width-.13f,.19f,.113f,frame,PaintIvory);
            part(0,.927f,nose-.014f,{trip.bus.width-.12f,.46f,.13f},paint,metal);
            part(0,.923f,nose+.075f,{.42f,.11f,.039f},{215,217,197,255});
        }
        if(tail) {
            part(0,h*.747f,-nose+.042f,{trip.bus.width*.819f,h*.28f,.047f},glass,Glass);
            round(.53f,-nose+.022f,trip.bus.width-.14f,.221f,.12f,frame,PaintIvory);
            part(0,1.02f,-nose+.018f,{trip.bus.width-.155f,.66f,.13f},paint,metal);
            part(0,1.261f,-nose-.056f,{.426f,.13f,.022f},{205,209,187,255});
            part(0,h*.883f,-nose-.01f,{.75f,.252f,.018f},{35,38,38,255});
        }
        for(const float side:{-1.f,1.f}) {
            if(cab) {
                part(side*(half-.218f),.964f,nose+.01f,{.37f,.169f,.089f},{244,229,191,255});
                part(side*(half+.08f),h*.839f,nose-.468f,{.23f,.067f,.105f},frame);
                part(side*(half+.218f),h*.80f,nose-.45f,{.164f,.335f,.155f},frame);
                part(side*(half+.219f),h*.799f,nose-.35f,{.137f,.281f,.039f},{167,177,183,255},Glass);
            }
            if(tail) {
                part(side*(half-.224f),.913f,-nose-.059f,{.219f,.246f,.071f},trip.speed<.5f?Color{246,51,42,255}:Color{167,58,50,255});
                part(side*(half-.223f),1.087f,-nose-.056f,{.173f,.065f,.071f},{171,114,52,255});
            }
            const int bays=std::max(3,int(length/1.68f));
            const float spacing=(length-.58f)/bays;
            for(int i=0;i<bays;i++) {
                const float z=-nose+.29f+(i+.5f)*spacing;
                const bool door=side>0&&((cab&&i==bays-1)||(i==bays/2&&length>7)||(tail&&i==0&&length>9.9f));
                if(!door) {
                    part(side*(half-.019f),h*.745f,z,{.043f,h*.313f,spacing-.132f},glass,Glass);
                    part(side*(half+.007f),h*.81f,z,{.014f,.039f,spacing-.228f},frame);
                } else {
                    part(half-.006f,h*.533f,z,{.038f,h*.59f,spacing-.151f},frame);
                    for(float wing:{-1.f,1.f}) {
                        const float angle=wing*trip.doorAnimation*1.12f,w=(spacing-.15f)*.49f;
                        const float leaf=z+wing*w-wing*std::cos(angle)*w*.5f,x=half+std::abs(std::sin(angle))*w*.44f;
                        part(x,h*.548f,leaf,{.063f,h*.563f,w},glass,Glass,-angle);
                        part(x+.032f,h*.40f,leaf,{.029f,.065f,w},accent,Plain,-angle);
                    }
                }
            }
            for(std::size_t i=0;i<axles.size();i++) {
                const bool steer=cab&&i+1==axles.size();
                const float turn=steer?trip.steering:0;
                const float x=side*(half-(steer?.39f:.177f));
                object(wheel,Plain,at(x,.460f,axles[i]),{1,1,1},WHITE,yaw,MatrixMultiply(MatrixRotateX(cachedTire*side),MatrixRotateY(turn)));
            }
        }
        static constexpr const char* digits[]{
            "111101101101111","010110010010111","111001111100111","111001111001111","101101111001001",
            "111100111001111","111100111101111","111001010010010","111101111101111","111101111001111"};
        auto display=[&](float z,float height) {
            const Color amber{251,183,66,255};
            const auto count=trip.route.number.size();
            for(std::size_t i=0;i<count;i++) {
                const int digit=trip.route.number[i]-'0';
                if(digit<0||digit>9)continue;
                const float start=-float(count-1)*.095f+i*.19f-.042f;
                for(int row=0;row<5;row++)for(int col=0;col<3;col++)if(digits[digit][row*3+col]=='1')
                    part((z>0?-1.f:1.f)*(start+col*.043f),height-row*.036f,z,{.028f,.029f,.022f},amber);
            }
        };
        if(cab)display(nose+.013f,h*.934f);
        if(tail)display(-nose-.027f,h*.909f);
        const auto& scars=cab?trip.dents:trip.tailDents;
        for(int zone=0;zone<4;zone++) {
            const float deform=scars[zone];
            if(deform<.04f)continue;
            for(int mark=0;mark<std::min(16,3+int(deform*18));mark++) {
                const auto markSeed=seed({float(mark+2),float(zone+12)});
                const bool flank=zone<2;
                const float side=zone==0||zone==3?-1.f:1.f;
                const float y=.80f+random(markSeed)*(.36f+deform*.29f);
                const float along=(random(markSeed+21)-.5f)*(flank?length*.57f:trip.bus.width*.79f);
                const float extent=.085f+random(markSeed+52)*deform*.46f;
                part(flank?side*(half+.014f):along,y,flank?along:side*(nose+.062f),
                     flank?Vector3{.026f,.018f+deform*.048f,extent}:Vector3{extent,.018f+deform*.048f,.025f},
                     mark%3==0?Color{134,141,148,255}:shift(frame,.64f),Plain);
            }
        }
        groundShadow(position+Point{.34f,.23f},floor-.071f,trip.bus.width*1.48f,length*1.13f,yaw,1.f);
    }
    void bus(const Trip& trip,float floor) {
        const auto id=std::size_t(&trip.bus-buses.data());
        const std::array<float,2> front{trip.bus.rearAxle,trip.bus.rearAxle+trip.bus.wheelbase};
        busSegment(trip,trip.position,trip.yaw,floor,trip.bus.cabLength(),front,skirts[id][0],true,!trip.bus.articulated());
        if(!trip.bus.articulated())return;
        const auto tail=trip.trailerPosition();const float y=drivingY(tail);
        const std::array<float,1> axle{-trip.bus.trailerLength()*.20f};
        busSegment(trip,tail,trip.trailerYaw,y,trip.bus.trailerLength(),axle,skirts[id][1],false,true);
        const auto f1=Point{std::sin(trip.yaw),std::cos(trip.yaw)};
        const auto f2=Point{std::sin(trip.trailerYaw),std::cos(trip.trailerYaw)};
        const auto connection=trip.hitch();
        const auto frontEnd=connection+f1*.42f,rearEnd=connection-f2*.36f;
        const float roll=angleDiff(trip.trailerYaw,trip.yaw);
        for(int i=0;i<9;i++){
            const float t=i/8.f;
            const auto at=rearEnd+(frontEnd-rearEnd)*t;
            block(v3(at,std::lerp(y,floor,t)+trip.bus.height*.577f),
                {trip.bus.width*(i%2?.878f:.919f),trip.bus.height*.774f,.11f},
                i%2?Color{43,49,53,255}:Color{57,63,69,255},Plain,trip.trailerYaw+roll*t);
        }
    }

};

World::World(const Map& map,const Assets& assets):data(std::make_unique<Data>(map,assets)) {}
World::~World()=default;
bool World::cockpit()const{return data->cameraMode==1;}
void World::changeCamera(){
    data->cameraMode=1-data->cameraMode;
    data->viewPitch=0;
    data->snapCamera=true;
}
void World::resetCamera(){
    data->cameraMode=0;data->viewYaw=data->viewPitch=0;
    data->orbitDistance=14.5f;
    data->snapCamera=true;data->entryWarmup=true;data->previousShadow={1e6f,1e6f};
}
void World::look(Vector2 movement,float zoom) {
    auto& d=*data;
    d.viewYaw=std::remainder(d.viewYaw-std::clamp(movement.x,-155.f,155.f)*.0042f,2*pi);
    const auto minimum=d.cameraMode==1?-1.12f:-.91f;
    const auto maximum=d.cameraMode==1?1.12f:.345f;
    d.viewPitch=std::clamp(d.viewPitch-std::clamp(movement.y,-130.f,130.f)*.0035f,minimum,maximum);
    if(!d.cameraMode)d.orbitDistance=std::clamp(d.orbitDistance-zoom*1.35f,8.f,27.f);
}
float World::viewHeading(float busYaw) const {return busYaw+data->viewYaw;}
void World::draw(const Trip& trip,const Traffic& traffic,float dt,float viewDistance,Font signFont,bool highQuality) {
    auto& d=*data;
    d.frameTime+=dt;
    d.cachedTire=std::remainder(d.cachedTire+trip.signedSpeed()*dt/.461f,2*pi);
    const Point forward{std::sin(trip.yaw),std::cos(trip.yaw)};
    const Point right=rightOf(forward);
    const float viewAngle=viewHeading(trip.yaw);
    const Point view{std::sin(viewAngle),std::cos(viewAngle)};
    const auto p=trip.position;
    d.stream(p,view,viewDistance);
    const auto shadowCenter=p+view*13;
    if(highQuality&&length(d.previousShadow-shadowCenter)>6)d.drawShadow({std::round(shadowCenter.x*4)/4,std::round(shadowCenter.z*4)/4});
    const float shadowFlag=highQuality?1.f:0.f;
    SetShaderValue(d.shader,d.shadowsUniform,&shadowFlag,SHADER_UNIFORM_FLOAT);
    SetShaderValueMatrix(d.shader,d.lightUniform,d.lightProjection);
    const bool stopVisible=length(trip.stop().road-p)<105;
    if(stopVisible)d.paintSign(trip.stop(),signFont);

    const float road=d.drivingY(p);
    if(d.snapCamera)d.driveHeight=road;
    else d.driveHeight=std::lerp(d.driveHeight,road,1-std::exp(-dt*12.0f));
    Vector3 eye{},look{};
    if(d.cameraMode==1) {
        const auto seat=p+forward*(trip.bus.cabLength()*.5f-1.10f)-right*(trip.bus.width*.29f);
        eye=v3(seat,d.driveHeight+trip.bus.height*.724f);
        const float reach=28*std::cos(d.viewPitch);
        look=v3(seat+view*reach,eye.y+28*std::sin(d.viewPitch));
    } else {
        const float elevation=std::clamp(.321f-d.viewPitch,.065f,1.22f);
        const auto center=trip.bus.articulated()?p-forward*3.55f:p;
        const float distance=d.orbitDistance+(trip.bus.articulated()?4.05f:0.f);
        const auto eyeGround=center-view*(distance*std::cos(elevation));
        look=v3(center,d.driveHeight+trip.bus.height*.62f);
        eye=v3(eyeGround,std::max(d.height(eyeGround)+.7f,look.y+distance*std::sin(elevation)));
    }
    eye.y+=std::sin(d.frameTime*43.f)*trip.shake*.30f;
    eye.x+=std::sin(d.frameTime*33.f)*trip.shake*.17f;
    const float smooth=d.snapCamera||d.cameraMode==1?1.f:1-std::exp(-dt*22.f);
    d.camera.position=Vector3Lerp(d.camera.position,eye,smooth);
    d.camera.target=Vector3Lerp(d.camera.target,look,smooth);
    d.snapCamera=false;
    SetShaderValue(d.shader,d.cameraUniform,&d.camera.position,SHADER_UNIFORM_VEC3);
    SetShaderValue(d.shader,d.timeUniform,&d.frameTime,SHADER_UNIFORM_FLOAT);

    BeginMode3D(d.camera);
    rlDisableBackfaceCulling();
    auto visible=[&](const ChunkMesh& chunk){
        const Point offset{(chunk.x+.5f)*tileSize-p.x,(chunk.z+.5f)*tileSize-p.z};
        return length(offset)<=viewDistance+tileSize*.58f&&dot(offset,view)>=-tileSize*1.48f;
    };
    for(auto& [key,chunk]:d.chunks) {
        if(!visible(chunk))continue;
        const Vector3 groundInfo{chunk.x*tileSize,chunk.z*tileSize,1.f/tileSize};
        SetShaderValue(d.shader,d.groundUniform,&groundInfo,SHADER_UNIFORM_VEC3);
        SetMaterialTexture(&d.ground,MATERIAL_MAP_DIFFUSE,chunk.ground);
        DrawMesh(chunk.meshes[Grass],d.ground,MatrixIdentity());
    }
    const Vector3 solid{};
    SetShaderValue(d.shader,d.groundUniform,&solid,SHADER_UNIFORM_VEC3);
    for(int i=0;i<SurfaceCount;i++) {
        if(i==Grass)continue;
        d.finish(static_cast<Surface>(i));
        const float water=i==Water?1.f:0.f;
        SetShaderValue(d.shader,d.waterUniform,&water,SHADER_UNIFORM_FLOAT);
        for(auto& [key,chunk]:d.chunks) {
            if(chunk.meshes[i].vertexCount&&visible(chunk))DrawMesh(chunk.meshes[i],d.surface[i],MatrixIdentity());
        }
    }
    const float still=0;
    SetShaderValue(d.shader,d.waterUniform,&still,SHADER_UNIFORM_FLOAT);
    for(const auto& car:traffic.all())if(length(car.position-p)<(car.patrol()?190.f:315.f))d.vehicle(car);
    if(stopVisible)d.canopy(trip);
    if(d.cameraMode!=1)d.bus(trip,d.driveHeight);
    rlEnableBackfaceCulling();
    EndMode3D();
}
