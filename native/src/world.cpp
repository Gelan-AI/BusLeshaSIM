#include "world.hpp"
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
out vec3 worldPos;
out vec3 normal;
out vec2 uv;
out vec4 color;
void main(){
    worldPos=(matModel*vec4(vertexPosition,1.0)).xyz;
    normal=normalize((matNormal*vec4(vertexNormal,0.0)).xyz);
    uv=vertexTexCoord;
    color=vertexColor;
    gl_Position=mvp*vec4(vertexPosition,1.0);
})";
const char* const fragmentShader=R"(#version 330
in vec3 worldPos;
in vec3 normal;
in vec2 uv;
in vec4 color;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 cameraPos;
uniform float water;
uniform float tick;
out vec4 finalColor;
void main(){
    vec2 sampleUv=uv+vec2(.02,.012)*tick*water;
    vec4 texel=texture(texture0,sampleUv)*colDiffuse*color;
    vec3 n=normalize(normal);
    float sunlight=max(dot(n,normalize(vec3(-.57,.79,-.23))),0.0);
    float daylight=.67+sunlight*.43;
    vec3 rgb=texel.rgb*daylight*vec3(1.035,1.019,.992);
    if(water>.5){
        float sparkle=sin(uv.x*12.0+uv.y*8.0+tick*.81)*sin(uv.x*6.0-uv.y*11.0+tick*.72);
        rgb=mix(rgb,vec3(.39,.55,.63), max(0.0,sparkle)*.075);
    }
    float d=distance(cameraPos,worldPos);
    float haze=1.0-exp(-pow(d*.00086,1.42));
    vec3 fog=vec3(.71,.79,.80);
    finalColor=vec4(mix(rgb,fog,clamp(haze,0.0,.95)),texel.a);
})";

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
std::vector<Point> clip(std::vector<Point> polygon,Bounds bounds) {
    if(polygon.size()<3)return {};
    const std::array<float,4> sides{bounds.left,bounds.right,bounds.top,bounds.bottom};
    for(int side=0;side<4&&!polygon.empty();side++) {
        const auto value=[side](Point p){return side<2?p.x:p.z;};
        const auto valid=[&](Point p){return side%2==0?value(p)>=sides[side]:value(p)<=sides[side];};
        std::vector<Point> result;
        Point prev=polygon.back();
        for(Point p:polygon) {
            if(valid(p)!=valid(prev)) {
                const float f=(sides[side]-value(prev))/(value(p)-value(prev));
                result.push_back(prev+(p-prev)*f);
            }
            if(valid(p))result.push_back(p);
            prev=p;
        }
        polygon=std::move(result);
    }
    return polygon;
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
int tile(float coordinate) {return int(std::floor(coordinate/tileSize));}

struct ChunkIndex {
    std::vector<const Feature*> land,water,roads,buildings,props;
};
struct ChunkMesh {
    std::array<Mesh,SurfaceCount> meshes{};
    int x{},z{};
    void release(){for(auto& mesh:meshes)if(mesh.vertexCount)UnloadMesh(mesh);}
};
}

struct World::Data {
    const Map& map;
    Shader shader{};
    std::array<Texture2D,SurfaceCount> textures{};
    std::array<Material,SurfaceCount> surface{};
    int cameraUniform{},waterUniform{},timeUniform{};
    std::unordered_map<std::int64_t,ChunkIndex> index;
    std::unordered_map<std::int64_t,ChunkMesh> chunks;
    Mesh cube{},wheel{},hub{},personHead{},signBoard{};
    Texture2D stopTexture{};
    std::string paintedStop;
    Camera3D camera{};
    bool snapCamera=true;
    int cameraMode{};
    float frameTime{};
    float driveHeight{};
    float cachedTire{}; // wheel roll angle in radians
    bool entryWarmup=true;

    explicit Data(const Map& data,const Assets& root):map(data) {
        shader=LoadShaderFromMemory(vertexShader,fragmentShader);
        cameraUniform=GetShaderLocation(shader,"cameraPos");
        waterUniform=GetShaderLocation(shader,"water");
        timeUniform=GetShaderLocation(shader,"tick");
        shader.locs[SHADER_LOC_MATRIX_MODEL]=GetShaderLocation(shader,"matModel");
        shader.locs[SHADER_LOC_MATRIX_NORMAL]=GetShaderLocation(shader,"matNormal");
        for(int i=0;i<SurfaceCount;i++) {
            surface[i]=LoadMaterialDefault();surface[i].shader=shader;
            if(i==Plain)continue;
            textures[i]=root.texture(std::string(materials[i])+".jpg");
            if(!textures[i].id)continue;
            GenTextureMipmaps(&textures[i]);SetTextureFilter(textures[i],TEXTURE_FILTER_ANISOTROPIC_8X);
            SetTextureWrap(textures[i],TEXTURE_WRAP_REPEAT);
            SetMaterialTexture(&surface[i],MATERIAL_MAP_DIFFUSE,textures[i]);
        }
        Geometry unitCube;box(unitCube,{0,0,0},{1,1,1},WHITE);cube=unitCube.upload();
        wheel=GenMeshCylinder(.47f,.33f,26);
        hub=GenMeshCylinder(.269f,.351f,20);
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
        UnloadMesh(cube);UnloadMesh(wheel);UnloadMesh(hub);UnloadMesh(personHead);
        UnloadMesh(signBoard);
        if(stopTexture.id)UnloadTexture(stopTexture);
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
        if(cell==index.end())return height(p)+.14f;
        const Feature* bridge=nullptr;
        float d=12;
        for(const auto* road:cell->second.roads) {
            if(!road->detail||road->kind==6||!Bounds{road->bounds.left-12,road->bounds.top-12,road->bounds.right+12,road->bounds.bottom+12}.contains(p))continue;
            float candidate=distanceToRoad(p,*road);
            if(candidate<d){d=candidate;bridge=road;}
        }
        return (bridge?deck(p,*bridge):height(p))+.17f;
    }
    void skin(Batch& batch,Surface s,const Feature& shape,Bounds extent,Color color,float level,float repeat) const {
        if(!shape.bounds.touches(extent))return;
        auto clipped=clip(shape.points,extent);
        for(auto t:triangulate(std::move(clipped))) {
            auto pos=[&](Point p){return v3(p,height(p)+level);};
            horizontal(batch[s],pos(t[0]),pos(t[1]),pos(t[2]),color,repeat);
        }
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
            auto shadow=[&](Point q){q=q+Point{.33f*h,.18f*h};return v3(q,height(q)+.025f);};
            horizontal(batch[Plain],shadow(t[0]),shadow(t[1]),shadow(t[2]),{48,52,48,74},1);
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
            for(auto* land:c.land) {
                if(land->kind==1)skin(batch,Grass,*land,b,{179,188,142,255},.069f,4.6f);
                if(land->kind==2)skin(batch,Gravel,*land,b,{147,145,129,255},.018f,9.f);
                if(land->kind==3)skin(batch,Grass,*land,b,{166,170,145,255},.018f,4.1f);
            }
            for(auto* river:c.water)skin(batch,Water,*river,b,{168,198,205,255},.043f,12.f);
            for(auto* road:c.roads)roadMesh(batch,*road,b);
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
                for(auto* f:c.land)if(f->kind==1&&f->bounds.contains(p)&&inside(p,f->points)){green=true;break;}
                if(!green&&i>33)continue;
                if(std::any_of(c.water.begin(),c.water.end(),[&](const Feature* f){return f->bounds.contains(p)&&inside(p,f->points);} ))continue;
                if(std::any_of(c.buildings.begin(),c.buildings.end(),[&](const Feature* f){return f->bounds.contains(p);} ))continue;
                bool near=false;
                for(auto* r:c.roads) {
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
            if(d>range+tileSize*.43f||dot(v,forward)<-tileSize*1.35f||chunks.contains(tileKey(nx,nz)))continue;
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
        auto& m=surface[mat];
        auto transform=MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixScale(scale.x,scale.y,scale.z),rotation),MatrixRotateY(yRotation)),MatrixTranslate(position.x,position.y,position.z));
        m.maps[MATERIAL_MAP_DIFFUSE].color=color;
        DrawMesh(mesh,m,transform);
        m.maps[MATERIAL_MAP_DIFFUSE].color=WHITE;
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
        static constexpr Color coats[]={{77,96,115,255},{113,71,58,255},{89,114,77,255},{71,76,81,255},{115,103,87,255},{69,85,79,255}};
        for(int i=0;i<count;i++) {
            float drift=trip.exchanging&&trip.remainingOff==0 && i==count-1?std::max(0.0f,.38f-trip.exchangeTimer)*2.5f:0;
            float z=-4.15f+i*.91f,x=-.48f+float(i%2)*.31f-drift;
            part(x,1.17f,z,{.39f,.66f,.34f},coats[i%6],PaintIvory);
            part(x-.088f,.54f,z,{.142f,.81f,.15f},{56,63,70,255});
            part(x+.088f,.54f,z,{.142f,.81f,.15f},{56,63,70,255});
            part(x-.088f,.127f,z-.035f,{.151f,.13f,.215f},{45,45,43,255});
            part(x+.088f,.127f,z-.035f,{.151f,.13f,.215f},{45,45,43,255});
            object(personHead,Plain,p(x,1.65f,z),{1.0f,1.13f,1.0f},{205,162,136,255});
        }
        for(float side:{-1.f,1.f})for(float along:{-3.8f,3.8f}){
            Point q=s.road+r*1.75f+forward*along+r*side*1.65f;
            block(v3(q,drivingY(q)+.01f),{.10f,.022f,1.18f},{203,230,102,255},Plain,yaw);
        }
    }
    void bus(const Trip& trip,float y) {
        const Point f{std::sin(trip.yaw),std::cos(trip.yaw)};
        const Point r=rightOf(f);
        const float length=trip.bus.length, nose=length*.5f;
        const Color paint=trip.bus.paint,roof=trip.bus.roof,accent=trip.bus.accent;
        const Color frame{39,48,54,255},silver{155,160,159,255},rubber{34,35,34,255}, glass{145,166,183,255};
        auto p=[&](float x,float h,float z){return v3(trip.position+r*x+f*z,y+h);};
        auto part=[&](float x,float h,float z,Vector3 size,Color col,Surface mat=Plain,float rotation=0) {
            block(p(x,h,z),size,col,mat,trip.yaw+rotation);
        };
        Surface metal=paint.b>paint.r+30?PaintBlue:PaintIvory;
        part(0,.69f,0,{2.37f,.50f,length-.41f},frame);
        part(0,1.03f,0,{2.485f,.77f,length-.13f},paint,metal);
        part(0,1.48f,0,{2.53f,.21f,length-.15f},accent,PaintIvory);
        part(0,2.14f,0,{2.46f,1.18f,length-.24f},frame,PaintIvory);
        part(0,2.825f,0,{2.49f,.255f,length-.25f},roof,PaintIvory);
        part(0,2.986f,-1.2f,{1.75f,.15f,length*.48f},roof,PaintIvory);
        part(0,3.115f,-1.19f,{1.37f,.132f,length*.375f},{149,156,163,255},Roof);
        for(int i=0;i<7;i++)part(0,3.182f,-2.62f+i*.16f,{1.1f,.011f,.027f},frame);
        part(0,2.17f,nose-.10f,{2.164f,1.02f,.042f},glass,Glass);
        part(0,2.17f,-nose+.092f,{2.03f,.87f,.035f},glass,Glass);
        part(0,2.676f,nose-.070f,{1.99f,.30f,.045f},{41,47,45,255});
        part(0,2.585f,-nose+.05f,{.63f,.22f,.055f},{42,44,43,255});
        part(0,.49f,nose-.026f,{2.37f,.22f,.119f},paint,PaintIvory);
        part(0,.53f,-nose+.014f,{2.39f,.245f,.11f},frame);
        part(0,1.455f,nose-.019f,{1.23f,.25f,.064f},frame,PaintIvory);
        part(0,1.27f,-nose+.025f,{1.27f,.32f,.043f},frame,PaintIvory);
        part(0,1.32f,-nose-.015f,{.44f,.12f,.021f},{202,203,174,255});
        part(0,.91f,nose+.019f,{.44f,.12f,.036f},{213,211,183,255});
        for(float side:{-1.f,1.f}) {
            part(side*.97f,.99f,nose+.006f,{.40f,.134f,.076f},{246,234,189,255});
            part(side*1.0f,.923f,-nose-.044f,{.25f,.263f,.065f},trip.speed<.5f?Color{249,43,31,255}:Color{168,42,37,255});
            part(side*.99f,1.104f,-nose-.043f,{.21f,.077f,.069f},{161,103,44,255});
            part(side*1.30f,2.53f,nose-.47f,{.26f,.071f,.10f},frame);
            part(side*1.47f,2.43f,nose-.44f,{.159f,.328f,.165f},frame);
            part(side*1.48f,2.43f,nose-.35f,{.135f,.299f,.039f},silver,Glass);
            const int bays=length<9?5:6;
            const float bay=(length-.56f)/bays;
            for(int i=0;i<bays;i++) {
                const float z=-nose+.28f+(.5f+i)*bay;
                bool door=side>0&&(i==bays-1||i==bays/2||(i==0&&length>10));
                if(!door) {
                    part(side*1.237f,2.155f,z,{.045f,.943f,bay-.127f},glass,Glass);
                    part(side*1.266f,2.32f,z,{.014f,.037f,bay-.235f},frame);
                    if(i%2==0)part(side*1.264f,2.12f,z,{.015f,.899f,.044f},frame);
                } else {
                    part(side*1.251f,1.56f,z,{.05f,1.87f,bay-.131f},frame);
                    for(float wing:{-1.f,1.f}) {
                        float a=wing*trip.doorAnimation*1.11f, width=(bay-.21f)*.48f;
                        float hz=z+wing*width;
                        float hangX=1.25f+std::abs(std::sin(a))*width*.48f;
                        part(hangX,1.61f,hz-wing*std::cos(a)*width*.5f,{.073f,1.73f,width},glass,Glass,-a);
                        part(hangX+.024f,1.13f,hz-wing*std::cos(a)*width*.5f,{.043f,.07f,width},accent,Plain,-a);
                    }
                }
                if(i%2==1)part(side*1.254f,.85f,z,{.022f,.071f,.166f},{218,152,55,255});
            }
            for(float end:{-1.f,1.f}) {
                float z=end*(nose-2.01f),x=side*1.14f;
                part(x,.58f,z,{.35f,.83f,1.01f},frame);
                Matrix turn=MatrixMultiply(MatrixRotateY((end>0?-trip.lane*.055f:0)),MatrixRotateZ(side*pi*.5f));
                object(wheel,Plain,p(x+side*.16f,.445f,z),{1,1,1},rubber,trip.yaw,turn);
                object(hub,Plain,p(x+side*.175f,.445f,z),{1,1,1},silver,trip.yaw,turn);
                for(int i=0;i<5;i++){
                    auto a=cachedTire+2*pi*i/5;
                    part(x+side*.178f,.445f+std::sin(a)*.143f,z+std::cos(a)*.143f,{.028f,.037f,.037f},frame);
                }
            }
        }
        const float digitZ=-nose-.012f;
        const Color orange{253,176,53,255};
        for(std::size_t i=0;i<trip.route.number.size();i++) {
            const float x=-.12f+i*.2f;
            for(int y0=0;y0<5;y0++)for(int x0=0;x0<3;x0++){
                const char d=trip.route.number[i];
                const char* dotmap=d=='7'?"111001010010010":"111100111001111";
                if(dotmap[3*y0+x0]=='1')part(x+.04f*x0,2.648f-.033f*y0,digitZ,{.028f,.029f,.017f},orange);
            }
        }
        Point shadow=trip.position+Point{1.313f,.52f};
        block(v3(shadow,y-.13f),{3.10f,.029f,length+.4f},{33,37,31,83},Plain,trip.yaw);
    }
};

World::World(const Map& map,const Assets& assets):data(std::make_unique<Data>(map,assets)) {}
World::~World()=default;
bool World::cockpit()const{return data->cameraMode==1;}
void World::changeCamera(){data->cameraMode=(data->cameraMode+1)%3;data->snapCamera=true;}
void World::resetCamera(){data->cameraMode=0;data->snapCamera=true;data->entryWarmup=true;}
void World::draw(const Trip& trip,float dt,float viewDistance,Font signFont) {
    auto& d=*data;
    d.frameTime+=dt;
    d.cachedTire+=trip.speed*dt/.445f;
    const Point forward{std::sin(trip.yaw),std::cos(trip.yaw)};
    const Point right=rightOf(forward);
    d.stream(trip.position,forward,viewDistance);
    const bool stopVisible=length(trip.stop().road-trip.position)<105;
    if(stopVisible)d.paintSign(trip.stop(),signFont);
    float floor=d.drivingY(trip.position);
    if(d.snapCamera)d.driveHeight=floor;
    else d.driveHeight=std::lerp(d.driveHeight,floor,1-std::exp(-dt*12.0f));
    const auto p=trip.position;
    auto eye=v3(p-forward*(trip.bus.length*.5f+10)-right*4.6f,d.driveHeight+6.6f);
    auto look=v3(p+forward*14,d.driveHeight+1.72f);
    if(d.cameraMode==1) {
        eye=v3(p+forward*(trip.bus.length*.5f-.26f)-right*.71f,d.driveHeight+2.49f);
        look=v3(p+forward*47,d.driveHeight+.95f);
    } else if(d.cameraMode==2) {
        eye=v3(p-forward*24-right*3,d.driveHeight+41);
        look=v3(p+forward*16,d.driveHeight+1);
    }
    const float lerp=d.snapCamera?1.f:1-std::exp(-dt*(d.cameraMode==1?14:7.2f));
    d.camera.position=Vector3Lerp(d.camera.position,eye,lerp);
    d.camera.target=Vector3Lerp(d.camera.target,look,lerp);
    d.snapCamera=false;
    SetShaderValue(d.shader,d.cameraUniform,&d.camera.position,SHADER_UNIFORM_VEC3);
    SetShaderValue(d.shader,d.timeUniform,&d.frameTime,SHADER_UNIFORM_FLOAT);

    BeginMode3D(d.camera);
    rlDisableBackfaceCulling();
    for(int i=0;i<SurfaceCount;i++) {
        const float water=i==Water?1.f:0.f;
        SetShaderValue(d.shader,d.waterUniform,&water,SHADER_UNIFORM_FLOAT);
        for(auto& [key,chunk]:d.chunks) {
            if(!chunk.meshes[i].vertexCount)continue;
            const Point offset{(chunk.x+.5f)*tileSize-p.x,(chunk.z+.5f)*tileSize-p.z};
            if(length(offset)>viewDistance+tileSize*.58f||dot(offset,forward)<-tileSize*1.22f)continue;
            DrawMesh(chunk.meshes[i],d.surface[i],MatrixIdentity());
        }
    }
    const float still=0;
    SetShaderValue(d.shader,d.waterUniform,&still,SHADER_UNIFORM_FLOAT);
    if(stopVisible)d.canopy(trip);
    if(d.cameraMode!=1)d.bus(trip,d.driveHeight);
    rlEnableBackfaceCulling();
    EndMode3D();
}
