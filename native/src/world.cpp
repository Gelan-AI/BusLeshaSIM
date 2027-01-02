#include "world.hpp"
#include "passengers.hpp"
#include "terrain_surface.hpp"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <numeric>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {
constexpr float tileSize=252;
constexpr int terrainDivisions=12;
constexpr float terrainStep=tileSize/terrainDivisions;
constexpr float pi=3.141592654f;
constexpr float paintHalfWidth=.09f;
constexpr Color edgePaint{227,229,219,255},lanePaint{235,232,218,255};
enum Surface {
    Panel,Plaster,Brickwall,Office,Asphalt,Concrete,Grass,Gravel,Roof,Brick,
    Glass,Leaves,PaintBlue,PaintIvory,RoofDark,Water,
    PhotoStation,PhotoTheatre,PhotoFortress,PhotoMuseum,PhotoCathedral,PhotoMetal,PhotoMetallurgov,PhotoKirova,PhotoRubber,PhotoPalace,PhotoOctober,PhotoMet44,PhotoLocalMuseum,
    Plain,RoadPaint,Luminous,SurfaceCount
};
const char* materials[]={"panel","plaster","brickwall","office","asphalt","concrete","grass","gravel",
                         "roof","brick","glass","leaves","paintblue","paintivory","roofdark","water",
                         "photo-station","photo-theatre","photo-fortress","photo-museum","photo-cathedral",
                         "photo-metal","photo-metallurgov6","photo-kirova","photo-rubber","photo-palace","photo-october","photo-met44","photo-local-museum"};
// Avoid identifiers that GLSL extensions introduce as keywords, such as patch.
constexpr const char* windowMask=R"(float windowEmission(int facade,vec2 facadeUV) {
    vec2 cell=floor(facadeUV*2.0);
    vec2 pane=fract(facadeUV*2.0);
    vec2 minimum=vec2(.24,.25),maximum=vec2(.75,.77);
    if(facade==2){minimum=vec2(.31,.28);maximum=vec2(.66,.79);}
    if(facade==3){minimum=vec2(.23,.20);maximum=vec2(.76,.77);}
    if(facade==4){minimum=vec2(.03,.16);maximum=vec2(.96,.76);}
    vec2 enter=smoothstep(minimum,minimum+vec2(.025),pane);
    vec2 leave=1.0-smoothstep(maximum-vec2(.025),maximum,pane);
    vec2 mask=enter*leave;
    float choice=fract(sin(dot(cell,vec2(17.2,45.1)))*43758.54);
    float mullion=smoothstep(.013,.029,abs(pane.x-.53));
    return mask.x*mask.y*mullion*step(.69,choice)*(.62+.38*choice);
}
)";
const char* const vertexShader=R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform vec4 crush;
uniform vec2 gait;
uniform float seatPose;
uniform vec2 carExtents;
out float localHeight;
out vec3 worldPos;
out vec3 normal;
out vec2 uv;
out vec4 color;
void main(){
    localHeight=vertexPosition.y;
    vec3 displaced=vertexPosition;
    if(gait.x!=0.){
        float arm=smoothstep(.15,.23,abs(displaced.x))*smoothstep(.76,1.,displaced.y);
        float leg=1.-smoothstep(.7,1.,displaced.y);
        float stride=sign(displaced.x)*gait.y;
        displaced.z+=stride*(leg*(.95-displaced.y)*.26-arm*max(0.,1.4-displaced.y)*.19);
        displaced.y+=leg*leg*max(0.,stride)*.082;
    }
    if(carExtents.x>0.){
        vec2 side=vertexPosition.xz/carExtents;
        float crease=.63+.28*sin(vertexPosition.y*13.+vertexPosition.z*4.);
        displaced.x+=crease*(pow(max(0.,-side.x),3.)*crush.x-pow(max(0.,side.x),3.)*crush.y)*.37;
        displaced.z+=crease*(pow(max(0.,-side.y),4.)*crush.w-pow(max(0.,side.y),4.)*crush.z)*.65;
        displaced.y-=crease*max(crush.z,crush.w)*pow(abs(side.y),3.)*.16;
    }
    float thigh=seatPose*(1.-smoothstep(.48,.91,vertexPosition.y));
    displaced.z+=thigh*.43;
    displaced.y+=seatPose*.08*(1.-smoothstep(.2,.62,vertexPosition.y));
    worldPos=(matModel*vec4(displaced,1.0)).xyz;
    normal=normalize((matNormal*vec4(vertexNormal,0.0)).xyz);
    uv=vertexTexCoord;
    color=vertexColor;
    gl_Position=mvp*vec4(displaced,1.0);
})";
const char* const fragmentShader=R"(#version 330
in float localHeight;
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
uniform sampler2D rubberMaterial;
uniform vec3 groundTile;
uniform mat4 sunViewProjection;
uniform vec4 colDiffuse;
uniform vec3 cameraPos;
uniform vec4 headLamp;
uniform vec2 lampDirection;
uniform float rainfall;
uniform vec2 finish;
uniform float water;
uniform float tick;
uniform float shadows;
uniform int roadPaint;
uniform int winter;
uniform int snowSurface;
uniform vec4 daylight;
uniform int lampCount;
uniform vec4 streetLights[22];
uniform int luminous;
uniform int litWindows;
uniform vec4 busPose[2];
uniform vec4 busSize;
uniform vec2 gait;
uniform int foliage;
out vec4 finalColor;
float headlight(){
    if(headLamp.w<.5)return 0.;
    vec2 delta=worldPos.xz-headLamp.xz;
    float forward=dot(delta,lampDirection);
    float side=abs(dot(delta,vec2(-lampDirection.y,lampDirection.x)));
    if(forward<.3)return 0.;
    return smoothstep(.3,1.3,forward)*(1.-smoothstep(8.,50.,forward))*
        (1.-smoothstep(.75+forward*.10,1.6+forward*.24,side))*
        (1.-smoothstep(.9,4.0,abs(worldPos.y-headLamp.y)));
}
float visibility(vec3 n) {
    if(shadows<.5) return 1.;
    vec4 projected=sunViewProjection*vec4(worldPos+n*.035,1.);
    vec3 at=projected.xyz/projected.w*.5+.5;
    if(any(lessThan(at,vec3(.007)))||any(greaterThan(at,vec3(.993)))) return 1.;
    float depth=at.z-(.00048+.00165*(1.-max(0.,dot(n,daylight.xyz))));
    vec2 stepSize=1./vec2(textureSize(shadowMap,0));
    float lit=0.;
    const vec2 taps[5]=vec2[](vec2(0),vec2(-1,-1),vec2(1,-1),vec2(-1,1),vec2(1,1));
    for(int i=0;i<5;i++){
        vec2 sampleDepth=texture(shadowMap,at.xy+taps[i]*stepSize).rg;
        lit+=float(depth<=dot(sampleDepth,vec2(1.,1./255.)));
    }
    float edge=max(abs(at.x*2.-1.),abs(at.y*2.-1.));
    return mix(lit*.2,1.,smoothstep(.72,.975,edge));
}
float busOcclusion(vec4 pose,float halfLength) {
    if(halfLength<=0.)return 0.;
    vec2 p=worldPos.xz-pose.xy;
    vec2 across=vec2(-pose.w,pose.z);
    vec2 local=vec2(dot(p,across),dot(p,pose.zw));
    vec2 extent=vec2(busSize.z,halfLength);
    vec2 ray=vec2(dot(daylight.xz,across),dot(daylight.xz,pose.zw))/max(.24,daylight.y);
    vec2 nearSide=(-extent-local)/(ray+.00001);
    vec2 farSide=(extent-local)/(ray+.00001);
    vec2 enter=min(nearSide,farSide),leave=max(nearSide,farSide);
    float span=min(busSize.w,min(leave.x,leave.y))-max(.26,max(enter.x,enter.y));
    return smoothstep(-.05,.24,span);
}
vec3 filmic(vec3 x){return clamp((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14),0.,1.);}
vec3 groundColor(int cover,vec2 p,vec2 mx,vec2 my) {
    if(cover<=1){
        vec3 lawn=textureGrad(grassMaterial,p/6.,mx/6.,my/6.).rgb;
        float grassVariation=textureGrad(grassMaterial,p.yx/29.,mx.yx/29.,my.yx/29.).g;
        return lawn*vec3(.69,1.,.72)*(.63+grassVariation*.65);
    }
    if(cover==2||cover==5)return textureGrad(gravelMaterial,p/8.,mx/8.,my/8.).rgb*(cover==2?.55:.66);
    if(cover==3){
        vec3 stone=textureGrad(asphaltMaterial,p/7.,mx/7.,my/7.).rgb;
        float wear=textureGrad(asphaltMaterial,p.yx/28.,mx.yx/28.,my.yx/28.).r;
        return stone*vec3(.60,.62,.65)*(.67+wear*.54);
    }
    if(cover==4)return textureGrad(sidewalkMaterial,p/4.2,mx/4.2,my/4.2).rgb*.72;
    if(cover==7)return textureGrad(rubberMaterial,p/2.5,mx/2.5,my/2.5).rgb*.71;
    return textureGrad(waterMaterial,p/13.+vec2(.019,.011)*tick,mx/13.,my/13.).rgb*vec3(.63,.76,.83);
}
int groundId(ivec2 cell,ivec2 size) {
    return int(floor(texelFetch(texture0,clamp(cell,ivec2(0),size-1),0).r*255.+.5));
}
void main(){
    float liquid=water;
    float d=distance(cameraPos,worldPos);
    float lod=clamp(d*.0021-.14,0.,.53);
    vec2 sampleUv=uv+vec2(.02,.012)*tick*liquid;
    vec4 texel;
    vec2 properties=finish;
    float pavement=step(.803,finish.y)*step(finish.y,.82);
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
        pavement=cover==3?1.:0.;
        if(pavement>.5)properties=vec2(.055,.81);
        if(cover==6){liquid=1.;properties=vec2(.47,.35);}
    } else {
        texel=texture(texture0,sampleUv,lod)*colDiffuse*color;
    }
    if(gait.x!=0. && uv.x>.5 && uv.y<.75 && localHeight>.95){
        // Recolour the repeated blue fabrics while retaining the stitched details.
        if(texel.b>texel.r*1.35 && texel.b>texel.g*1.12){
            if(gait.x==2.)texel.rgb=texel.bgr*vec3(.88,.7,.82);
            if(gait.x==6.)texel.rgb=texel.brg*vec3(.85,.85,.77);
            if(gait.x==8.)texel.rgb=texel.rbg*vec3(.83,.63,.74);
        }
    }
    if(gait.x<0. && localHeight<1.53 && localHeight>.11)
        texel.rgb=vec3(.12,.18,.26)*(.63+dot(texel.rgb,vec3(.21,.72,.07))*.69);
    if(foliage==1 || gait.x!=0.){
        if(texel.a<(foliage==1?.38:.31))discard;
        texel.a=1.;
    }
    if(winter==1 && roadPaint==0 && gait.x==0.){
        vec2 snowPoint=worldPos.xz;
        float snowVariation=.55*sin(snowPoint.x*.068+sin(snowPoint.y*.087)*1.8)+
                    .45*sin(snowPoint.y*.135-snowPoint.x*.023);
        float ripples=sin(snowPoint.x*1.83+sin(snowPoint.y*.87))*sin(snowPoint.y*1.38+sin(snowPoint.x*.68));
        float crystals=.95+.029*ripples*(1.-smoothstep(24.,150.,length(cameraPos-worldPos)));
        float ice=smoothstep(.23,.72,snowVariation);
        if(groundTile.z>0. || snowSurface!=0 || foliage==1) {
            float road=max(pavement,snowSurface==2?1.:0.);
            float snow=road>.5?.14+ice*.37:foliage==1?.62:snowSurface==1?.84:.88;
            texel.rgb=mix(texel.rgb,vec3(.83,.88,.94)*crystals,snow);
            if(road>.5)texel.rgb+=vec3(.16,.19,.23)*ice*.30;
        }
        if(liquid>.5)texel.rgb=mix(texel.rgb,vec3(.67,.77,.84)*crystals,.85);
    }
    vec3 n=normalize(normal);
    if(foliage==1)n=normalize(vec3(normal.x*.3,1.,normal.z*.3));
    vec3 v=normalize(cameraPos-worldPos);
    vec3 h=normalize(v+daylight.xyz);
    float ndl=max(dot(n,daylight.xyz),0.);
    float direct=visibility(n);
    if(groundTile.z>0. && daylight.w<1.5 && d<70.){
        float shade=max(busOcclusion(busPose[0],busSize.x),busOcclusion(busPose[1],busSize.y));
        direct*=1.-shade;
        texel.rgb*=1.-.17*shade;
    }
    float facing=max(.03,dot(n,v));
    vec3 base=pow(max(texel.rgb,vec3(.001)), vec3(2.15));
    vec3 sky=mix(vec3(.277,.292,.302),vec3(.535,.571,.639),n.y*.5+.5);
    if(foliage==1)direct=.31+.49*direct;
    float sr=mix(99.,9.,properties.y);
    float hot=pow(max(0.,dot(n,h)),sr)*properties.x*(.12+direct*.69);
    float rim=pow(1.-facing,4.)*properties.x;
    vec3 reflected=mix(vec3(.04,.07,.095),vec3(.37,.51,.68),smoothstep(-.25,.84,reflect(-v,n).y));
    if(properties.x>.68){
        vec3 ray=reflect(-v,n);
        vec2 glassUV=vec2(atan(ray.x,ray.z)*.58,clamp(.65-ray.y*.9,.02,.98));
        vec3 scene=texture(texture0,glassUV).rgb;
        base=mix(base,scene*scene,.55);
    }
    float dark=step(1.5,daylight.w),evening=step(.5,daylight.w)*(1.-dark);
    vec3 ambient=sky*mix(mix(vec3(1.),vec3(.69,.61,.75),evening),vec3(.105,.142,.248),dark);
    vec3 beamColor=mix(mix(vec3(1.,.928,.81),vec3(1.08,.56,.27),evening),vec3(.055,.078,.135),dark);
    vec3 colorLinear=base*(ambient+(direct*.99+.06)*ndl*beamColor)+
        (reflected*(rim*.34+properties.x*.105)+hot*vec3(1.,.9,.76))*(1.-dark*.88);
    if(liquid>.5&&winter==0){
        vec2 p=worldPos.xz;
        float waves=sin(dot(p,vec2(1.3,.73))+tick*2.15)*.64+
                    sin(dot(p,vec2(-.52,2.4))-tick*1.27)*.36;
        float fresnel=pow(1.-clamp(dot(n,v),0.,1.),4.);
        vec3 reflection=mix(mix(vec3(.114,.23,.33),vec3(.30,.14,.12),evening),vec3(.010,.019,.042),dark);
        colorLinear=mix(colorLinear,reflection,fresnel*.68);
        colorLinear+=vec3(.043,.079,.098)*max(0.,waves)*(.25+.75*fresnel)*(1.-dark*.89);
    }
    colorLinear*=1.-rainfall*.29;
    if(rainfall>.01&&pavement>.5){
        vec2 wet=worldPos.xz;
        float patches=smoothstep(.35,.76,sin(wet.x*.74+sin(wet.y*.53))*.32+sin(wet.y*1.17-wet.x*.43)*.27+.54);
        float grazing=pow(1.-facing,3.);
        colorLinear=mix(colorLinear,colorLinear*.62+vec3(.106,.13,.16)*grazing,patches*rainfall*.72);
    }
    colorLinear+=base*headlight()*vec3(.92,.79,.64)*(1.+dark*1.6+rainfall*pavement*.39);
    for(int i=0;i<lampCount;++i) {
        vec3 delta=streetLights[i].xyz-worldPos;
        float distance2=dot(delta,delta);
        float light=(1.-smoothstep(32.,620.,distance2))*streetLights[i].w;
        colorLinear+=base*light*(.28+.72*max(0.,dot(n,normalize(delta))))*vec3(.92,.62,.34);
    }
    if(litWindows>0&&groundTile.z<=0.&&dark+evening>0.) {
        float glow=windowEmission(litWindows,uv);
        float textureDetail=.73+.27*dot(texel.rgb,vec3(.22,.71,.07));
        colorLinear+=vec3(.39,.20,.067)*glow*textureDetail*(.36*evening+dark);
    }
    vec3 rgb=pow(filmic(colorLinear),vec3(.4545));
    float haze=1.-exp(-pow(d*.00148,1.18));
    vec3 fog=mix(mix(vec3(.674,.757,.802),vec3(.62,.42,.42),evening),vec3(.061,.083,.15),dark);
    fog=mix(fog,fog*vec3(.68,.75,.81),rainfall);
    if(roadPaint==1&&groundTile.z<=0.)texel.a*=1.-smoothstep(100.,180.,d);
    if(luminous==1)rgb=mix(rgb,texel.rgb,.87);
    finalColor=vec4(mix(rgb,fog,clamp(haze,0.,.97)),texel.a);
})";
// Keep the same terrain-mask format in the compatibility renderer. One sample
// per fragment avoids derivative and integer-fetch paths on older drivers.
const char* const compatibleFragment=R"(#version 330
in float localHeight;
in vec3 worldPos;
in vec3 normal;
in vec2 uv;
in vec4 color;
uniform sampler2D texture0;
uniform sampler2D grassMaterial;
uniform sampler2D asphaltMaterial;
uniform sampler2D sidewalkMaterial;
uniform sampler2D gravelMaterial;
uniform sampler2D waterMaterial;
uniform sampler2D rubberMaterial;
uniform vec3 groundTile;
uniform vec4 colDiffuse;
uniform vec3 cameraPos;
uniform vec4 headLamp;
uniform vec2 lampDirection;
uniform float rainfall;
uniform vec2 gait;
uniform int foliage;
uniform float water;
uniform float tick;
uniform int roadPaint;
uniform int winter;
uniform int snowSurface;
uniform vec4 daylight;
uniform int lampCount;
uniform vec4 streetLights[22];
uniform int luminous;
uniform int litWindows;
out vec4 finalColor;
void main(){
    vec4 texel;
    float pavement=0.0;
    float liquid=water;
    if(groundTile.z>0.0){
        vec2 p=worldPos.xz;
        float cover=floor(texture(texture0,(p-groundTile.xy)*groundTile.z).r*255.0+0.5);
        vec3 base;
        pavement=cover==3.0?1.0:0.0;
        if(cover==6.0)liquid=1.0;
        if(cover<2.0)base=texture(grassMaterial,p/6.0).rgb*vec3(.69,1.0,.72);
        else if(cover==2.0||cover==5.0)base=texture(gravelMaterial,p/8.0).rgb*.66;
        else if(cover==4.0)base=texture(sidewalkMaterial,p/4.2).rgb*.8;
        else if(cover==6.0)base=texture(waterMaterial,p/13.0+vec2(.019,.011)*tick).rgb*.8;
        else if(cover==7.0)base=texture(rubberMaterial,p/2.5).rgb*.71;
        else base=texture(asphaltMaterial,p/7.0).rgb*.66;
        texel=vec4(base,1.0);
    } else {
        texel=texture(texture0,uv+vec2(.02,.012)*tick*water)*color*colDiffuse;
    }
    if(foliage==1||gait.x!=0.0){
        if(texel.a<.36)discard;
        texel.a=1.0;
    }
    if(gait.x<0.0&&localHeight<1.53&&localHeight>.11)
        texel.rgb=vec3(.12,.18,.26)*(.63+dot(texel.rgb,vec3(.21,.72,.07))*.69);
    if(winter==1 && roadPaint==0 && gait.x==0.){
        vec2 snowPoint=worldPos.xz;
        float snowVariation=.55*sin(snowPoint.x*.068+sin(snowPoint.y*.087)*1.8)+
                    .45*sin(snowPoint.y*.135-snowPoint.x*.023);
        float ripples=sin(snowPoint.x*1.83+sin(snowPoint.y*.87))*sin(snowPoint.y*1.38+sin(snowPoint.x*.68));
        float crystals=.95+.029*ripples*(1.-smoothstep(24.,150.,length(cameraPos-worldPos)));
        float ice=smoothstep(.23,.72,snowVariation);
        if(groundTile.z>0. || snowSurface!=0 || foliage==1) {
            float road=max(pavement,snowSurface==2?1.:0.);
            float snow=road>.5?.14+ice*.37:foliage==1?.62:snowSurface==1?.84:.88;
            texel.rgb=mix(texel.rgb,vec3(.83,.88,.94)*crystals,snow);
            if(road>.5)texel.rgb+=vec3(.16,.19,.23)*ice*.30;
        }
        if(liquid>.5)texel.rgb=mix(texel.rgb,vec3(.67,.77,.84)*crystals,.85);
    }
    vec3 n=normalize(normal);
    if(foliage==1)n=vec3(0.0,1.0,0.0);
    float dark=step(1.5,daylight.w),evening=step(.5,daylight.w)*(1.0-dark);
    float lighting=.67+.43*max(dot(n,daylight.xyz),0.0);
    float haze=smoothstep(100.0,1150.0,length(cameraPos-worldPos));
    vec2 delta=worldPos.xz-headLamp.xz;
    float front=dot(delta,lampDirection);
    float side=abs(dot(delta,vec2(-lampDirection.y,lampDirection.x)));
    float beam=headLamp.w*smoothstep(.3,1.3,front)*(1.-smoothstep(8.,50.,front))*
        (1.-smoothstep(1.+max(0.,front)*.12,2.+max(0.,front)*.24,side))*(1.-smoothstep(.9,4.,abs(worldPos.y-headLamp.y)));
    vec3 mood=mix(mix(vec3(1.),vec3(.91,.70,.63),evening),vec3(.15,.20,.32),dark);
    vec3 lit=texel.rgb*(lighting*mood*(1.-rainfall*.30)+beam*vec3(.82,.71,.53)*(1.+dark*1.4));
    for(int i=0;i<lampCount;++i) {
        vec3 toLamp=streetLights[i].xyz-worldPos;
        float pool=(1.0-smoothstep(32.,620.,dot(toLamp,toLamp)))*streetLights[i].w;
        lit+=texel.rgb*pool*vec3(.85,.58,.34);
    }
    if(litWindows>0&&groundTile.z<=0.&&dark+evening>0.) {
        float glow=windowEmission(litWindows,uv);
        float textureDetail=.73+.27*dot(texel.rgb,vec3(.22,.71,.07));
        lit+=vec3(.78,.56,.27)*glow*textureDetail*(.36*evening+dark);
    }
    if(luminous==1)lit=mix(lit,texel.rgb,.87);
    if(roadPaint==1&&groundTile.z<=0.0)texel.a*=1.-smoothstep(100.,180.,length(cameraPos-worldPos));
    vec3 fog=mix(mix(vec3(.674,.757,.802),vec3(.62,.42,.42),evening),vec3(.061,.083,.15),dark);
    finalColor=vec4(mix(lit,mix(fog,fog*vec3(.68,.75,.81),rainfall),haze),texel.a);
})";

// This pair keeps the fallback independent of the full city's lighting and terrain shaders.
constexpr const char* portableVertex=R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 mvp;
uniform vec2 gait;
uniform float seatPose;
out vec2 uv;
out vec4 color;
void main(){
    vec3 p=vertexPosition;
    float stepAmount=gait.y*sign(p.x);
    float leg=1.0-smoothstep(0.65,0.96,p.y);
    float arm=smoothstep(0.15,0.26,abs(p.x))*smoothstep(0.75,1.05,p.y);
    p.z+=stepAmount*(leg*0.19-arm*0.11);
    p.y+=leg*max(0.0,stepAmount)*0.043;
    p.z+=seatPose*.43*(1.-smoothstep(.48,.91,vertexPosition.y));
    p.y+=seatPose*.08*(1.-smoothstep(.2,.62,vertexPosition.y));
    gl_Position=mvp*vec4(p,1.0);
    uv=vertexTexCoord;
    color=vertexColor;
})";
constexpr const char* portableFragment=R"(#version 330
in vec2 uv;
in vec4 color;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform int foliage;
uniform vec2 gait;
uniform int litWindows;
uniform float windowTime;
out vec4 finalColor;
void main(){
    vec4 pixel=texture(texture0,uv)*color*colDiffuse;
    if(foliage==1||gait.x!=0.0){
        if(pixel.a<0.37)discard;
        pixel.a=1.0;
    }
    if(litWindows>0)pixel.rgb+=vec3(.69,.46,.23)*windowEmission(litWindows,uv)*windowTime;
    finalColor=pixel;
})";

Shader loadCityShader(const char* vertex,const char* fragment) {
    std::string source(fragment);
    source.insert(source.find("void main(){"),windowMask);
    return LoadShaderFromMemory(vertex,source.c_str());
}

bool customShaderValid(Shader shader) {
    return IsShaderValid(shader)&&shader.id!=rlGetShaderIdDefault();
}

const char* const depthVertex=R"(#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
in vec2 vertexTexCoord;
out vec2 uv;
void main(){
    uv=vertexTexCoord;
    gl_Position=mvp*vec4(vertexPosition,1.);
}
)";
const char* const depthFragment=R"(#version 330
out vec4 finalColor;
in vec2 uv;
uniform sampler2D texture0;
void main(){
    if(texture(texture0,uv).a<.4)discard;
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
struct PaintPolygon {
    std::array<Point,10> points{};
    std::size_t count{};
};
PaintPolygon clipPaint(const PaintPolygon& shape,Point normal,float limit) {
    PaintPolygon result;
    if(shape.count<3)return result;
    Point start=shape.points[shape.count-1];
    float before=limit-dot(normal,start);
    for(std::size_t i=0;i<shape.count;++i) {
        const Point end=shape.points[i];
        const float after=limit-dot(normal,end);
        if((before<0.f)!=(after<0.f))
            result.points[result.count++]=start+(end-start)*(before/(before-after));
        if(after>=0.f)result.points[result.count++]=end;
        start=end;
        before=after;
    }
    return result;
}
Point paintJoin(Point incoming,Point outgoing) {
    const Point miter=rightOf(incoming+outgoing);
    const float scale=1.f+dot(incoming,outgoing);
    return scale>.7f?miter*(1.f/scale):rightOf(outgoing);
}
void paintDashes(float first,float last,float pathAt,auto emit) {
    constexpr float period=11.f,dashLength=4.f;
    for(float dash=std::floor((pathAt+first)/period)*period-pathAt;dash<last;dash+=period) {
        const float a=std::max(first,dash),b=std::min(last,dash+dashLength);
        if(b>a+.001f)emit(a,b);
    }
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
void metalSpan(Geometry& mesh,Vector3 start,Vector3 end,float half,Color color) {
    const auto axis=Vector3Subtract(end,start);
    const auto across=Vector3Scale(Vector3Normalize(Vector3CrossProduct(axis,{0,1,0})),half);
    const Vector3 rise{0,half,0};
    const auto a=Vector3Subtract(start,across),b=Vector3Add(start,across);
    const auto c=Vector3Add(end,across),d=Vector3Subtract(end,across);
    mesh.quad(a,b,c,d,color);
    mesh.quad(a,d,Vector3Subtract(d,rise),Vector3Subtract(a,rise),color);
    mesh.quad(b,c,Vector3Subtract(c,rise),Vector3Subtract(b,rise),color);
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
std::array<Mesh,CarParts> makeCar(VehicleKind kind,const VehicleSpec& spec,int model=-1) {
    std::array<Geometry,CarParts> car;
    auto& paint=car[Shell];
    auto& glass=car[Windows];
    auto& dark=car[Details];
    auto& light=car[Lamps];
    const auto len=spec.length,w=spec.width*.5f,h=spec.height;
    const auto n=len*.5f;
    const bool cargo=kind==VehicleKind::Truck||kind==VehicleKind::Flatbed||kind==VehicleKind::FireEngine;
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
        const float roofFront=tall?front-.27f:front-(model>=0?.37f+float(model%5)*.069f:.52f);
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
        if(kind==VehicleKind::FireEngine) {
            box(light,{0,h+.09f,n-1.25f},{1.20f,.13f,.24f},{70,106,173,255});
            for(float side:{-1.f,1.f})for(int level=0;level<5;++level)
                box(dark,{side*(w+.025f),1.53f+.18f*level,-1.f},{.035f,.09f,len*.42f},{165,169,170,255});
        }
        if(model>=0&&!tall)for(int bar=0;bar<1+model%4;++bar)
            box(dark,{0,.55f+bar*.036f,n+.046f},{w*(.41f+float(model%6)*.075f),.016f,.031f},steel);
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
constexpr auto& roadW=roadWidths;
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
Mesh busSkirt(float length,float width,float height,std::span<const float> axles,bool cab,bool tail) {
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
            bool opening=false;
            if(side<0)for(int bay=0;bay<doorBayCount(length);++bay)
                if(doorBay(length,cab,tail,bay)&&std::abs((a+b)*.5f-doorBayCenter(length,bay))<frontDoorWidth(length)*.5f)
                    opening=true;
            if(opening)continue;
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

// Local axes let the architectural details follow the surveyed footprint.
struct Facade {
    Batch& batch;
    Point center,along,outward;
    float base;
    Vector3 at(float x,float y,float depth)const {
        return v3(center+along*x+outward*depth,base+y);
    }
    void slab(float x,float y,float z,float width,float height,float depth,Color color,Surface material=Plain)const {
        auto& mesh=batch[material];
        const float l=x-width/2,r=x+width/2,b=y-height/2,t=y+height/2;
        const float front=z+depth/2,back=z-depth/2;
        auto a=at(l,b,front),c=at(r,b,front),d=at(r,t,front),e=at(l,t,front);
        auto f=at(l,b,back),g=at(r,b,back),h=at(r,t,back),i=at(l,t,back);
        const bool realSurface=material>=PhotoStation&&material<=PhotoRubber;
        const float u=realSurface?std::max(.35f,width/2.8f):1.f;
        const float v=realSurface?std::max(.35f,height/2.1f):1.f;
        const float w=realSurface?std::max(.35f,depth/2.8f):1.f;
        mesh.quad(a,c,d,e,color,u,v);
        mesh.quad(g,f,i,h,color,u,v);
        mesh.quad(f,a,e,i,color,w,v);
        mesh.quad(c,g,h,d,color,w,v);
        mesh.quad(e,d,h,i,color);
        mesh.quad(f,g,c,a,shift(color,.63f));
    }
    void gable(float half,float y,float rise,float depth,Color wall,Color roof)const {
        auto& stone=batch[Plain];
        for(float sign:{-1.f,1.f}){
            auto a=at(-half,y,depth*sign),b=at(half,y,depth*sign),peak=at(0,y+rise,depth*sign);
            stone.tri(a,b,peak,{},{},{},wall);
            stone.quad(at(half*sign,y,-depth),at(half*sign,y,depth),
                       at(0,y+rise,depth),at(0,y+rise,-depth),roof);
        }
    }
};

void cupola(Batch& batch,Point point,float base,float radius,float height,bool onion) {
    constexpr Color gold{218,166,63,255},light{244,204,108,255};
    constexpr std::array<float,7> y{0,.17f,.35f,.57f,.76f,.89f,1.f};
    constexpr std::array<float,7> bell{.91f,1.f,.94f,.74f,.51f,.35f,.26f};
    constexpr std::array<float,7> bulb{.72f,.93f,1.f,.88f,.60f,.30f,.10f};
    const auto& profile=onion?bulb:bell;
    for(int segment=0;segment<24;++segment) {
        const auto vertex=[&](int side,int row) {
            const float theta=2*pi*side/24.f;
            return v3(point+Point{std::cos(theta),std::sin(theta)}*(radius*profile[row]),base+y[row]*height);
        };
        for(std::size_t row=1;row<y.size();++row)
            batch[PaintIvory].quad(vertex(segment,row-1),vertex(segment+1,row-1),
                                   vertex(segment+1,row),vertex(segment,row),segment%3==0?light:gold);
    }
    const float top=base+height;
    ellipsoid(batch[PaintIvory],v3(point,top+.38f),{.40f,.48f,.40f},gold);
    box(batch[PaintIvory],v3(point,top+1.48f),{.15f,2.0f,.15f},light);
    box(batch[PaintIvory],v3(point,top+1.73f),{1.15f,.14f,.15f},light);
}

void churchUpper(Batch& batch,Point origin,float base,float width,float depth,Point along,bool redChurch) {
    const auto side=rightOf(along);
    const Color wall=redChurch?Color{228,227,217,255}:Color{231,197,135,255};
    const Color trim=redChurch?Color{141,44,37,255}:Color{246,234,203,255};
    const Color roof=redChurch?Color{63,106,155,255}:Color{103,111,113,255};
    const Point hall=origin+along*(width*.13f), bell=origin-along*(width*.31f);
    const auto drum=[&](Point center,float bottom,float diameter,float h) {
        const Facade frame{batch,center,along,side,bottom};
        frame.slab(0,h*.50f,0,diameter,h,diameter,redChurch?wall:Color{242,232,218,255},
                   redChurch?Plain:PhotoCathedral);
        frame.slab(0,h-.19f,0,diameter*1.10f,.38f,diameter*1.10f,trim);
        frame.slab(0,.27f,0,diameter*1.055f,.45f,diameter*1.055f,roof);
        for(Point outward:{along,along*-1.f,side,side*-1.f}) {
            const Facade front{batch,center,rightOf(outward),outward,bottom};
            for(float position:{-.26f,0.f,.26f}) {
                front.slab(position*diameter,h*.49f,diameter*.503f,diameter*.14f,h*.58f,.096f,trim);
                front.slab(position*diameter,h*.46f,diameter*.514f,diameter*.095f,h*.46f,.11f,{55,70,80,255},Glass);
            }
        }
    };
    const float main=std::min(depth*.58f,width*.34f);
    const float tier=redChurch?10.4f:8.8f;
    drum(hall,base,main,tier);
    cupola(batch,hall,base+tier,main*.51f,redChurch?8.6f:5.7f,redChurch);
    const float tower=std::min(depth*.28f,width*.155f);
    drum(bell,base-8.3f,tower*1.14f,8.35f);
    drum(bell,base,tower*1.24f,8.0f);
    drum(bell,base+8.f,tower,7.1f);
    drum(bell,base+15.1f,tower*.75f,3.8f);
    cupola(batch,bell,base+18.9f,tower*.45f,4.7f,redChurch);
    for(float a:{-.43f,.43f})for(float b:{-.42f,.42f}) {
        const auto point=hall+along*(a*main)+side*(b*main);
        drum(point,base+tier*.64f,main*.20f,3.8f);
        cupola(batch,point,base+tier*.64f+3.8f,main*.12f,2.7f,redChurch);
    }
}

void fortressGate(Batch& batch,Point point,float floor) {
    const auto facing=unit(Point{-.83f,.56f}), axis=rightOf(facing);
    const Facade f{batch,point,axis,facing,floor};
    const Color plaster{232,224,202,255},stone{136,112,88,255},roof{123,55,43,255};
    for(float side:{-1.f,1.f})f.slab(side*3.1f,2.32f,0,3.00f,4.64f,6.8f,plaster);
    f.slab(0,4.10f,0,3.24f,1.15f,6.8f,plaster);
    f.gable(5.1f,4.65f,2.6f,3.40f,plaster,roof);
    f.slab(0,7.74f,0,4.3f,3.0f,4.3f,stone,Brick);
    f.slab(0,9.20f,0,4.64f,.24f,4.64f,plaster);
    f.slab(0,9.79f,0,2.6f,1.24f,2.6f,stone,Brick);
    ellipsoid(batch[RoofDark],v3(point,floor+10.9f),{1.75f,.91f,1.75f},roof,14,7);
    f.slab(0,12.1f,0,.13f,1.60f,.13f,stone);
}

void railwayStation(Batch& batch,Point center,float base) {
    constexpr Color ochre{219,160,91,255},cream{245,230,197,255},red{134,50,45,255};
    constexpr Color stone{76,70,62,255},glass{134,145,151,255};
    const auto axis=unit(Point{.83f,.56f});
    const Facade hall{batch,center,axis,rightOf(axis)*-1,base};
    hall.slab(0,4.f,0,103,12.f,19,{255,246,236,255},PhotoStation);
    hall.slab(0,.35f,0,103.3f,1.35f,19.5f,stone);
    hall.slab(0,9.7f,0,104,.82f,20.3f,cream);
    hall.slab(0,10.3f,0,104,.45f,20.6f,red);
    for(float side:{-1.f,1.f}) {
        batch[Plain].quad(hall.at(-51,10.45f,10*side),hall.at(51,10.45f,10*side),
                          hall.at(51,13,0),hall.at(-51,13,0),red);
        for(float end:{-1.f,1.f}) {
            for(int i=0;i<8;i++) {
                float x=end*(16.4f+4.49f*i);
                hall.slab(x,5,side*9.61f,2.38f,8.05f,.24f,glass,Glass);
                hall.slab(x,5,side*9.79f,.075f,8.05f,.13f,stone);
                for(float y:{2.8f,5.2f,7.6f})
                    hall.slab(x,y,side*9.82f,2.42f,.11f,.15f,stone);
                hall.slab(x+end*2.15f,5,side*9.84f,.67f,8.1f,.68f,cream);
            }
        }
        hall.slab(0,7.55f,side*11,26,15.1f,6,{252,242,227,255},PhotoStation);
        hall.slab(0,8.5f,side*14.1f,18,11,.4f,glass,Glass);
        for(int i=-4;i<=4;i++)hall.slab(i*2,8.5f,side*14.4f,.12f,11,.21f,stone);
        hall.slab(0,3.8f,side*15.25f,22,.58f,3.6f,cream);
        for(int i=-4;i<=4;i++)hall.slab(i*2.25f,1.7f,side*14.15f,2.02f,3.42f,.4f,glass,Glass);
        for(float x:{-11.f,-9.6f,9.6f,11.f}){
            hall.slab(x,7.5f,side*14.65f,.92f,15.f,1.1f,cream);
            hall.slab(x,1.6f,side*14.65f,1.12f,3.2f,1.26f,stone);
        }
        hall.slab(0,14.95f,side*14,28,1.f,3.4f,cream);
    }
    hall.gable(14.25f,15.45f,4.7f,15.7f,cream,red);
    hall.slab(0,19.7f,0,10,6.65f,10,ochre);
    for(float side:{-1.f,1.f}){
        for(int i=-4;i<=4;i++)hall.slab(i*2.25f,1.7f,side*14.46f,.11f,3.42f,.13f,cream);
        for(float end:{-1.f,1.f}) {
            hall.slab(50.5f*end,5.f,side*9.85f,.95f,9.3f,.92f,cream);
            hall.slab(49.f*end,10.92f,side*9.85f,5.1f,1.19f,1.15f,cream);
            hall.slab(49.f*end,11.51f,side*9.85f,5.4f,.19f,1.25f,red);
        }
    }
    hall.slab(0,22.86f,0,11,.62f,11,cream);
    for(float side:{-1.f,1.f})for(float x:{-3.f,0.f,3.f}){
        hall.slab(x,20.97f,side*5.04f,1.62f,3.06f,.19f,glass,Glass);
        hall.slab(side*5.04f,20.97f,x,.19f,3.06f,1.62f,glass,Glass);
    }
    const auto apex=hall.at(0,26,0);
    for(float side:{-1.f,1.f}){
        batch[Plain].tri(hall.at(-5.65f,23,side*5.65f),hall.at(5.65f,23,side*5.65f),apex,{},{},{},red);
        batch[Plain].tri(hall.at(side*5.65f,23,-5.65f),hall.at(side*5.65f,23,5.65f),apex,{},{},{},red);
    }
    for(float side:{-1.f,1.f}) {
        for(int i=-2;i<=2;++i) {
            hall.slab(0,4.1f+i*1.72f,side*14.64f,17.92f,.12f,.1f,stone);
        }
        hall.slab(0,15.08f,side*15.78f,20.44f,.24f,.13f,red);
        for(float end:{-1.f,1.f}) {
            hall.slab(32.4f*end,8.94f,side*10.15f,37.57f,.37f,.33f,cream);
            hall.slab(32.4f*end,9.3f,side*10.15f,37.57f,.16f,.55f,red);
        }
    }
    hall.slab(0,28.5f,0,.33f,7,.33f,cream);
    hall.slab(0,33,0,.12f,3,.12f,stone);
}

void dramaTheatre(Batch& batch,Point center,float base) {
    constexpr Color cream{229,204,163,255},stone{168,142,107,255},trim{245,226,194,255};
    const Facade front{batch,center,{0,1},{-1,0},base};
    front.slab(0,6.4f,0,39.8f,17.2f,76,{248,243,235,255},PhotoTheatre);
    front.slab(0,17,-16,28,8,31,{224,217,208,255},PhotoTheatre);
    front.slab(0,21,-16,28.7f,.6f,32,trim);
    for(int i=0;i<6;i++)front.slab(0,.13f+i*.21f,42,40-i*.35f,.24f,11-i*.8f,stone);
    for(int i=-3;i<=3;i++){
        front.slab(i*4.44f,6.6f,38.1f,3.1f,10.8f,.42f,{134,116,94,255},Glass);
        front.slab(i*4.44f,4.5f,38.4f,3.2f,.34f,.42f,trim);
    }
    for(int i=0;i<8;i++) {
        const float x=(i-3.5f)*4.65f;
        front.slab(x,1.6f,43,2.15f,.85f,2.15f,stone);
        front.slab(x,13.3f,43,2.15f,.76f,2.15f,trim);
        for(int j=0;j<20;j++){
            auto edge=[&](int angle,float y,float r){
                return front.at(x+r*std::cos(angle*pi/10),y,43+r*std::sin(angle*pi/10));
            };
            batch[Plain].quad(edge(j,1.96f,.86f),edge(j+1,1.96f,.86f),
                              edge(j+1,13,.72f),edge(j,13,.72f),shift(cream,j%2?.91f:1.f));
        }
    }
    front.slab(0,14.64f,41,38,2.2f,8,{254,248,241,255},PhotoTheatre);
    front.slab(0,15.96f,41,39,.52f,8.7f,trim);
    front.slab(0,13.74f,41,38.3f,.23f,8.24f,stone);
    for(int j=-18;j<=18;j++)front.slab(float(j),15.57f,45.14f,.38f,.34f,.3f,trim);
    for(int j=-3;j<=3;j++){
        front.slab(j*4.44f,6.6f,38.37f,.09f,10.8f,.14f,stone);
        front.slab(j*4.44f,8.7f,38.37f,3.2f,.14f,.14f,stone);
    }
    const Facade portico{batch,center+Point{-41,0},{0,1},{-1,0},base};
    portico.gable(19,16.22f,4.2f,4.35f,cream,stone);
    for(float side:{-1.f,1.f})for(int i=0;i<15;i++)
        front.slab(side*19.98f,7.35f,i*4.7f-33,.29f,8.65f,2.5f,{153,156,147,255},Glass);
}

void theatreFountain(Batch& batch,Point center,float base,float radius) {
    constexpr Color granite{143,91,74,255},bronze{54,66,61,255};
    constexpr int sides=72;
    auto at=[&](int i,float r,float y){
        float angle=i*2*pi/sides;
        return v3(center+Point{std::sin(angle),std::cos(angle)}*r,base+y);
    };
    for(int i=0;i<sides;i++){
        auto band=[&](float r0,float y0,float r1,float y1,Color color){
            batch[Plain].quad(at(i,r0,y0),at(i+1,r0,y0),at(i+1,r1,y1),at(i,r1,y1),color);
        };
        band(radius,-1,radius,.68f,granite);
        band(radius+.08f,.68f,radius+.08f,.82f,granite);
        band(radius+.08f,.82f,radius-.38f,.82f,shift(granite,1.22f));
        band(radius-.38f,.82f,radius-.38f,.51f,granite);
        horizontal(batch[Water],at(i,0,.59f),at(i,radius-.37f,.59f),at(i+1,radius-.37f,.59f),WHITE,4);
        band(3.1f,.45f,3.1f,1.21f,granite);
        band(3.1f,1.21f,1.26f,1.26f,granite);
        band(1.26f,1.24f,2.52f,3.64f,shift(bronze,i%2?.84f:1.04f));
        band(2.52f,3.64f,2.46f,3.98f,bronze);
        band(2.46f,3.98f,0,3.92f,bronze);
        if(i%3==0){
            const auto foot=at(i,8.5f,.62f);
            box(batch[Plain],foot,{.22f,.33f,.22f},bronze);
            const float jet=1.55f+random(i)*.67f;
            box(batch[Water],Vector3Add(foot,{0,jet*.5f,0}),{.047f,jet,.047f},{153,201,218,165});
        }
        const float jet=3.45f+random(i+1)*1.21f;
        box(batch[Water],at(i,1.69f,3.94f+jet*.5f),{.067f,jet,.067f},{183,213,225,164});
    }
}

struct ChunkIndex {
    std::vector<const Feature*> land,water,roads,buildings,props,baseLand,baseWater,baseRoads;
    std::vector<const Feature*> walkways,grounds,extraRoads;
    std::vector<const StreetSign*> signs;
    std::vector<const Feature*> rails,trolleyWires;
    std::vector<std::size_t> parking;
};
struct Snowbank { Point center,along; float halfLength,halfWidth,height; };
std::int64_t snowbankKey(Point p) { return tileKey(int(std::lround(p.x*100.f)),int(std::lround(p.z*100.f))); }
struct PropMesh {
    const Feature* source{};
    Vector3 pivot{};
    std::vector<std::pair<Surface,Mesh>> parts;
};
struct ChunkMesh {
    std::array<Mesh,SurfaceCount> meshes{};
    int x{},z{};
    Texture2D ground{};
    Mesh snowbanks{};
    bool snowDirty{};
    std::vector<Snowbank> drifts;
    std::vector<PropMesh> props;
    std::vector<Vector3> lamps;
    void release(){
        for(auto& mesh:meshes)if(mesh.vertexCount)UnloadMesh(mesh);
        if(ground.id)UnloadTexture(ground);
        if(snowbanks.vertexCount)UnloadMesh(snowbanks);
        for(auto& prop:props)for(auto& part:prop.parts)UnloadMesh(part.second);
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
    int dentUniform{},extentUniform{},shadowsUniform{},lightUniform{},finishUniform{},groundUniform{},roadPaintUniform{},currentFinish=-1;
    std::array<Texture2D,SurfaceCount> textures{};
    std::array<Material,SurfaceCount> surface{};
    int cameraUniform{},waterUniform{},timeUniform{},headLampUniform{},lampDirectionUniform{},rainUniform{};
    int daylightUniform{},lightsUniform{},lampCountUniform{},luminousUniform{},windowsUniform{},windowTimeUniform{-1};
    DayPhase phase=DayPhase::Day;
    bool winter=false,basicGraphics=false,libraryShader=false;
    static constexpr int groundSampleSize=64;
    std::array<std::array<Color,groundSampleSize*groundSampleSize>,8> groundSamples{};
    int winterUniform{},snowSurfaceUniform{};
    std::unordered_map<std::int64_t,ChunkIndex> index;
    std::unordered_map<std::int64_t,ChunkMesh> chunks;
    Passengers passengers;
    int gaitUniform{},seatUniform{},foliageUniform{},poseUniform{},busSizeUniform{};
    Mesh cube{},roundCube{},wheel{},signBoard{},shadowPlane{};
    std::array<BusSkirts,buses.size()> skirts{};
    Texture2D contactShadow{};
    Texture2D smokeTexture{};
    struct Puff { Vector3 center; float size{},opacity{},depth{}; };
    std::vector<Puff> smokePuffs;
    std::array<std::array<Mesh,CarParts>,std::size_t(VehicleKind::Count)> carShapes{};
    std::vector<std::array<Mesh,CarParts>> modelShapes;
    struct ParkingSpace { Point center; float yaw; int index; };
    std::vector<ParkingSpace> parking;
    std::array<std::array<Mesh,3>,2> electricMeshes{};
    Texture2D stationName{},theatreName{};
    std::vector<StreetSign> houseSigns;
    std::unordered_map<std::string,Texture2D> stopSigns;
    std::unordered_map<std::string,Texture2D> placeSigns;
    Camera3D camera{};
    bool snapCamera=true;
    int cameraMode{};
    float viewYaw{},viewPitch{},orbitDistance=14.5f;
    struct SnowBurst { Point center, heading; float started, size; };
    std::unordered_set<std::int64_t> brokenBanks;
    std::vector<SnowBurst> snowBursts;
    float frameTime{};
    float driveHeight{};
    float cachedTire{}; // wheel roll angle in radians
    bool entryWarmup=true;

    explicit Data(const Map& data,const Assets& root,bool compatibility,bool basic):map(data),passengers(root) {
        if(!basic&&!compatibility) {
            TraceLog(LOG_INFO,"NKZ: Compiling the primary city shaders");
            shader=loadCityShader(vertexShader,fragmentShader);
            if(customShaderValid(shader))TraceLog(LOG_INFO,"NKZ: Primary city shaders linked");
        }
        if(!basic&&!customShaderValid(shader)) {
            compatibility=true;
            TraceLog(LOG_WARNING,"Using the compatible city renderer");
            shader=loadCityShader(vertexShader,compatibleFragment);
            if(customShaderValid(shader))TraceLog(LOG_INFO,"NKZ: Compatible city shaders linked");
        }
        basicGraphics=!customShaderValid(shader);
        if(basicGraphics) {
            TraceLog(LOG_WARNING,"Using the lightweight textured city renderer");
            shader=loadCityShader(portableVertex,portableFragment);
        }
        libraryShader=!customShaderValid(shader);
        if(libraryShader) {
            TraceLog(LOG_WARNING,"Using raylib's built-in renderer for the city");
            // Keep the library's shared shader locations immutable.
            shader={rlGetShaderIdDefault(),rlGetShaderLocsDefault()};
            if(!IsShaderValid(shader))
                throw std::runtime_error("Не удалось запустить базовую отрисовку OpenGL.");
        }
        const auto location=[&](std::string_view name) {
            if(libraryShader||(basicGraphics&&name!="gait"&&name!="foliage"&&name!="seatPose"&&name!="litWindows"&&name!="windowTime"))return -1;
            return GetShaderLocation(shader,name.data());
        };
        cameraUniform=location("cameraPos");
        headLampUniform=location("headLamp");
        lampDirectionUniform=location("lampDirection");
        rainUniform=location("rainfall");
        daylightUniform=location("daylight");
        lightsUniform=location("streetLights[0]");
        lampCountUniform=location("lampCount");
        luminousUniform=location("luminous");
        windowsUniform=location("litWindows");
        if(basicGraphics)windowTimeUniform=location("windowTime");
        gaitUniform=location("gait");seatUniform=location("seatPose");
        poseUniform=location("busPose[0]");
        busSizeUniform=location("busSize");
        foliageUniform=location("foliage");
        waterUniform=location("water");
        timeUniform=location("tick");
        shadowsUniform=location("shadows");
        dentUniform=location("crush");
        extentUniform=location("carExtents");
        lightUniform=location("sunViewProjection");
        finishUniform=location("finish");
        groundUniform=location("groundTile");
        roadPaintUniform=location("roadPaint");
        winterUniform=location("winter");
        snowSurfaceUniform=location("snowSurface");
        if(!basicGraphics) {
            shader.locs[SHADER_LOC_MATRIX_MODEL]=location("matModel");
            shader.locs[SHADER_LOC_MATRIX_NORMAL]=location("matNormal");
            shader.locs[SHADER_LOC_MAP_EMISSION]=location("shadowMap");
            shader.locs[SHADER_LOC_MAP_METALNESS]=location("grassMaterial");
            shader.locs[SHADER_LOC_MAP_NORMAL]=location("asphaltMaterial");
            shader.locs[SHADER_LOC_MAP_ROUGHNESS]=location("sidewalkMaterial");
            shader.locs[SHADER_LOC_MAP_OCCLUSION]=location("gravelMaterial");
            shader.locs[SHADER_LOC_MAP_HEIGHT]=location("waterMaterial");
            shader.locs[SHADER_LOC_MAP_BRDF]=location("rubberMaterial");
        }
        if(!compatibility&&!basicGraphics) {
            depth=LoadShaderFromMemory(depthVertex,depthFragment);
            if(customShaderValid(depth)) {
                caster=LoadMaterialDefault();caster.shader=depth;
                shadow=LoadRenderTexture(2048,2048);
                if(shadow.id) {
                    SetTextureFilter(shadow.texture,TEXTURE_FILTER_POINT);
                    SetTextureWrap(shadow.texture,TEXTURE_WRAP_CLAMP);
                }
            } else {
                TraceLog(LOG_WARNING,"Dynamic shadows unavailable on this graphics driver");
            }
        }
        for(int i=0;i<SurfaceCount;i++) {
            surface[i]=LoadMaterialDefault();
            if(!basicGraphics||i==Leaves)surface[i].shader=shader;
            SetMaterialTexture(&surface[i],MATERIAL_MAP_EMISSION,shadow.texture);
            if(i==Plain||i==RoadPaint||i==Luminous)continue;
            textures[i]=root.texture(i==Leaves?"trees.png":std::string(materials[i])+".jpg");
            if(!textures[i].id)continue;
            GenTextureMipmaps(&textures[i]);
            SetTextureFilter(textures[i],TEXTURE_FILTER_TRILINEAR);
            if(!basicGraphics)SetTextureFilter(textures[i],TEXTURE_FILTER_ANISOTROPIC_16X);
            SetTextureWrap(textures[i],TEXTURE_WRAP_REPEAT);
            SetMaterialTexture(&surface[i],MATERIAL_MAP_DIFFUSE,textures[i]);
        }
        if(basicGraphics) {
            constexpr std::array<const char*,8> names{{"grass.jpg","grass.jpg","gravel.jpg","asphalt.jpg",
                "concrete.jpg","gravel.jpg","water.jpg","photo-rubber.jpg"}};
            for(std::size_t i=0;i<names.size();++i) {
                const auto bytes=root.read(names[i]);
                auto image=LoadImageFromMemory(".jpg",bytes.data(),int(bytes.size()));
                if(!IsImageValid(image)) {
                    groundSamples[i].fill(WHITE);
                    continue;
                }
                ImageResize(&image,groundSampleSize,groundSampleSize);
                auto* pixels=LoadImageColors(image);
                std::copy_n(pixels,groundSamples[i].size(),groundSamples[i].begin());
                UnloadImageColors(pixels);
                UnloadImage(image);
            }
        }
        ground=LoadMaterialDefault();
        if(!basicGraphics) {
            ground.shader=shader;
            SetMaterialTexture(&ground,MATERIAL_MAP_METALNESS,textures[Grass]);
            SetMaterialTexture(&ground,MATERIAL_MAP_NORMAL,textures[Asphalt]);
            SetMaterialTexture(&ground,MATERIAL_MAP_ROUGHNESS,textures[Concrete]);
            SetMaterialTexture(&ground,MATERIAL_MAP_OCCLUSION,textures[Gravel]);
            SetMaterialTexture(&ground,MATERIAL_MAP_HEIGHT,textures[Water]);
            SetMaterialTexture(&ground,MATERIAL_MAP_BRDF,textures[PhotoRubber]);
            SetMaterialTexture(&ground,MATERIAL_MAP_EMISSION,shadow.texture);
        }
        Geometry unitCube;box(unitCube,{0,0,0},{1,1,1},WHITE);cube=unitCube.upload();
        Geometry rounded;
        bodySweep(rounded,{{-.5f,.460f,-.46f,.46f,.033f},{-.46f,.5f,-.50f,.50f,.045f},{.46f,.5f,-.50f,.50f,.045f},{.5f,.46f,-.46f,.46f,.033f}},WHITE);
        roundCube=rounded.upload();
        for(std::size_t i=0;i<carShapes.size();i++) {
            const auto kind=static_cast<VehicleKind>(i);
            carShapes[i]=makeCar(kind,vehicleSpec(kind));
        }
        for(const auto& model:trafficModels())modelShapes.push_back(makeCar(model.kind,model.sizes,int(modelShapes.size())));
        shadowPlane=GenMeshPlane(1,1,1,1);
        auto soft=GenImageGradientRadial(96,96,.19f,{25,32,38,151},{25,32,38,0});
        contactShadow=LoadTextureFromImage(soft);UnloadImage(soft);
        SetTextureFilter(contactShadow,TEXTURE_FILTER_BILINEAR);
        auto cloud=GenImageGradientRadial(96,96,.12f,{255,255,255,210},{255,255,255,0});
        smokeTexture=LoadTextureFromImage(cloud);UnloadImage(cloud);
        SetTextureFilter(smokeTexture,TEXTURE_FILTER_BILINEAR);
        wheel=busTire();
        const auto parkingBytes=root.read("parking-osm.txt");
        std::istringstream parkingRows(std::string(parkingBytes.begin(),parkingBytes.end()));
        ParkingSpace slot{};
        while(parkingRows>>slot.center.x>>slot.center.z>>slot.yaw>>slot.index) {
            index[tileKey(tile(slot.center.x),tile(slot.center.z))].parking.push_back(parking.size());
            parking.push_back(slot);
        }
        electricMeshes[0]=makeElectricMesh(false);
        electricMeshes[1]=makeElectricMesh(true);
        for(std::size_t i=0;i<buses.size();i++) {
            const Bus& bus=buses[i];
            const std::array<float,2> fronts{bus.rearAxle,bus.rearAxle+bus.wheelbase};
            skirts[i][0]=busSkirt(bus.cabLength(),bus.width,bus.height,fronts,true,!bus.articulated());
            if(bus.articulated()) {
                const std::array<float,1> tail{-bus.trailerLength()*.20f};
                skirts[i][1]=busSkirt(bus.trailerLength(),bus.width,bus.height,tail,false,true);
            }
        }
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
        insert(map.props,&ChunkIndex::props);
        insert(map.walkways,&ChunkIndex::walkways);
        insert(map.grounds,&ChunkIndex::grounds);
        insert(map.extraRoads,&ChunkIndex::extraRoads);
        insert(map.rails,&ChunkIndex::rails);
        insert(map.trolleyWires,&ChunkIndex::trolleyWires);
        for(auto& [key,cell]:index)if(!cell.extraRoads.empty()) {
            if(cell.roads.empty())cell.roads=cell.baseRoads;
            cell.roads.insert(cell.roads.end(),cell.extraRoads.begin(),cell.extraRoads.end());
        }
        for(int file=0;file<10;++file) {
            const auto payload=root.read("house-signs-"+std::to_string(file)+".txt");
            std::istringstream addresses(std::string(payload.begin(),payload.end()));
            StreetSign sign{};
            sign.height=2.58f;sign.width=2.12f;sign.mounted=true;sign.theme=4;
            while(addresses>>sign.point.x>>sign.point.z>>sign.yaw) {
                std::getline(addresses>>std::ws,sign.name);
                houseSigns.push_back(sign);
            }
        }
        for(const auto& sign:houseSigns)index[tileKey(tile(sign.point.x),tile(sign.point.z))].signs.push_back(&sign);
        for(const auto& sign:map.signs)index[tileKey(tile(sign.point.x),tile(sign.point.z))].signs.push_back(&sign);
        camera.fovy=58;camera.up={0,1,0};camera.projection=CAMERA_PERSPECTIVE;
    }
    ~Data() {
        for(auto& [key,chunk]:chunks)chunk.release();
        for(auto& material:surface)MemFree(material.maps);
        for(auto& texture:textures)if(texture.id)UnloadTexture(texture);
        UnloadMesh(cube);UnloadMesh(wheel);
        for(auto& sections:skirts)for(auto& mesh:sections)if(mesh.vertexCount)UnloadMesh(mesh);
        UnloadMesh(signBoard);
        UnloadMesh(roundCube);UnloadMesh(shadowPlane);UnloadTexture(contactShadow);UnloadTexture(smokeTexture);
        for(auto& car:carShapes)for(auto& mesh:car)if(mesh.vertexCount)UnloadMesh(mesh);
        for(auto& car:modelShapes)for(auto& mesh:car)if(mesh.vertexCount)UnloadMesh(mesh);
        for(auto& car:electricMeshes)for(auto& mesh:car)if(mesh.vertexCount)UnloadMesh(mesh);
        for(const auto& [name,sign]:stopSigns)UnloadTexture(sign);
        for(const auto& [name,sign]:placeSigns)UnloadTexture(sign);
        if(stationName.id)UnloadTexture(stationName);
        if(theatreName.id)UnloadTexture(theatreName);
        if(shadow.id)UnloadRenderTexture(shadow);
        MemFree(caster.maps);MemFree(ground.maps);
        if(customShaderValid(depth))UnloadShader(depth);
        if(!libraryShader)UnloadShader(shader);
    }
    float height(Point p)const{
        constexpr float cell=terrainStep;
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
    float roadSupport(Point p,bool& onDeck) const {
        const float groundLevel=height(p)+.028f;
        onDeck=false;
        const auto cell=index.find(tileKey(tile(p.x),tile(p.z)));
        if(cell==index.end())return groundLevel;
        float raised=groundLevel;
        const auto& roads=cell->second.roads.empty()?cell->second.baseRoads:cell->second.roads;
        for(const auto* road:roads) {
            if(!road->detail||road->kind==6)continue;
            const auto half=roadW[std::min(5,int(road->kind))]*.5f+(road->kind?1.52f:0.f);
            if(!Bounds{road->bounds.left-half,road->bounds.top-half,road->bounds.right+half,road->bounds.bottom+half}.contains(p))continue;
            const auto distance=distanceToRoad(p,*road);
            if(distance>half)continue;
            const float floor=deck(p,*road)+.130f+std::min(5,int(road->kind))*.004f;
            if(floor>raised)raised=floor;
        }
        onDeck=raised-groundLevel>.60f;
        return raised;
    }
    float drivingY(Point p) const {
        bool onDeck=false;
        return roadSupport(p,onDeck);
    }
    // Hardscape of the station forecourt and the theatre square, in map metres.
    static constexpr std::array<Point,4> stationSquare{{{-1207,1998},{-1155,1928},{-1040,1998},{-1080,2061}}};
    static constexpr std::array<Point,4> theatreSquare{{{-1067,823},{-966,823},{-966,887},{-1067,887}}};
    Texture2D bakeGround(Bounds bounds,const ChunkIndex* cell) const {
        GroundMask mask(bounds);
        if(cell) {
            const auto& land=cell->land.empty()?cell->baseLand:cell->land;
            const auto& water=cell->water.empty()?cell->baseWater:cell->water;
            const auto& roads=cell->roads.empty()?cell->baseRoads:cell->roads;
            for(const auto* shape:land)mask.polygon(shape->points,shape->kind==1?Ground::Park:shape->kind==2?Ground::Industrial:Ground::Grass);
            for(const auto* shape:cell->grounds)
                mask.polygon(shape->points,shape->detail?Ground::Rubber:
                             shape->kind==1?Ground::Park:shape->kind==2?Ground::Industrial:Ground::Sidewalk);
            for(const auto* path:cell->walkways) {
                if(path->kind==2)continue;
                for(std::size_t i=1;i<path->points.size();++i)
                    mask.road(path->points[i-1],path->points[i],path->height*.5f,
                              path->kind==1?Ground::Rail:Ground::Sidewalk);
            }
            mask.polygon(stationSquare,Ground::Sidewalk);
            mask.polygon(theatreSquare,Ground::Sidewalk);
            for(const auto* shape:water)mask.polygon(shape->points,Ground::Water);
            const auto segments=[&](auto action) {
                for(const auto* road:roads) {
                    if(road->detail)continue;
                    for(std::size_t i=1;i<road->points.size();++i) {
                        auto a=road->points[i-1],b=road->points[i];
                        if(length(a-b)>.075f)action(std::clamp(int(road->kind),0,6),a,b);
                    }
                }
            };
            segments([&](int kind,Point a,Point b) {
                if(kind==6)mask.road(a,b,roadW[kind]*.5f,Ground::Rail);
                else mask.road(a,b,roadW[kind]*.5f+(kind>0?1.2f:0),Ground::Sidewalk);
            });
            segments([&](int kind,Point a,Point b){
                if(kind>0&&kind<6)mask.road(a,b,roadW[kind]*.5f,Ground::Asphalt);
            });
        }
        if(basicGraphics) {
            constexpr std::array<Color,8> summer{{
                {107,131,82,255},{90,122,75,255},{151,142,121,255},{94,98,105,255},
                {165,163,151,255},{128,119,106,255},{66,112,137,255},{143,102,92,255}}};
            constexpr std::array<Color,8> snow{{
                {222,230,240,255},{215,225,235,255},{199,207,220,255},{127,135,148,255},
                {204,213,225,255},{180,191,205,255},{167,196,219,255},{191,185,192,255}}};
            const auto& palette=winter?snow:summer;
            constexpr int size=GroundMask::resolution;
            // Each tile spans an integer number of material repeats, including at negative map coordinates.
            constexpr std::array<int,8> repeats{{35,35,28,36,49,28,18,42}};
            std::array<std::array<std::uint8_t,size>,repeats.size()> coordinates{};
            for(std::size_t material=0;material<repeats.size();++material)
                for(int i=0;i<size;++i)
                    coordinates[material][i]=(i*repeats[material]*groundSampleSize/size)%groundSampleSize;
            std::vector<Color> colors(mask.bytes().size());
            for(int y=0;y<size;++y)for(int x=0;x<size;++x) {
                const auto offset=std::size_t(y)*size+x;
                const auto cover=mask.bytes()[offset];
                const int u=coordinates[cover][x],v=coordinates[cover][y];
                const auto detail=groundSamples[cover][v*groundSampleSize+u];
                const auto base=palette[cover];
                const float contrast=winter?.27f:.58f;
                const auto channel=[&](unsigned char value,unsigned char texel) {
                    return static_cast<unsigned char>(std::clamp(int(value+(int(texel)-128)*contrast),0,255));
                };
                colors[offset]={channel(base.r,detail.r),channel(base.g,detail.g),channel(base.b,detail.b),255};
            }
            Image image{colors.data(),size,size,1,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            auto texture=LoadTextureFromImage(image);
            GenTextureMipmaps(&texture);
            SetTextureFilter(texture,TEXTURE_FILTER_TRILINEAR);
            SetTextureWrap(texture,TEXTURE_WRAP_CLAMP);
            return texture;
        }
        Image image{const_cast<std::uint8_t*>(mask.bytes().data()),GroundMask::resolution,GroundMask::resolution,1,PIXELFORMAT_UNCOMPRESSED_GRAYSCALE};
        Texture2D tex=LoadTextureFromImage(image);
        SetTextureFilter(tex,TEXTURE_FILTER_POINT);
        SetTextureWrap(tex,TEXTURE_WRAP_CLAMP);
        return tex;
    }
    void terrain(Batch& batch,Bounds b) const {
        auto shade=[](Point p) {
            auto n=.82f+std::sin(p.x*.027f+p.z*.016f)*.04f+std::cos(p.x*.012f-p.z*.021f)*.09f;
            return shift({168,165,148,255},n);
        };
        for(int z=0;z<terrainDivisions;z++)for(int x=0;x<terrainDivisions;x++) {
            Point a{b.left+x*terrainStep,b.top+z*terrainStep};
            Point b0{a.x+terrainStep,a.z},c{a.x+terrainStep,a.z+terrainStep},d{a.x,a.z+terrainStep};
            auto p=[&](Point q){return v3(q,height(q));};
            if(basicGraphics) {
                auto uv=[&](Point q){return Vector2{(q.x-b.left)/tileSize,(q.z-b.top)/tileSize};};
                batch[Grass].tri(p(a),p(d),p(c),uv(a),uv(d),uv(c),WHITE,true);
                batch[Grass].tri(p(a),p(c),p(b0),uv(a),uv(c),uv(b0),WHITE,true);
            } else {
                horizontal(batch[Grass],p(a),p(d),p(c),shade(a),4.4f);
                horizontal(batch[Grass],p(a),p(c),p(b0),shade(a),4.4f);
            }
        }
    }
    void terrainPaint(Geometry& out,Bounds tileBounds,Point a,Point b,Point sideA,Point sideB,Color tint) const {
        const PaintPolygon ribbon{{a-sideA,b-sideB,b+sideB,a+sideA},4};
        Bounds box{a.x,a.z,a.x,a.z};
        for(std::size_t i=0;i<ribbon.count;++i) {
            const auto v=ribbon.points[i];
            box={std::min(box.left,v.x),std::min(box.top,v.z),std::max(box.right,v.x),std::max(box.bottom,v.z)};
        }
        if(!box.touches(tileBounds))return;
        const auto raised=[&](Point p){return v3(p,height(p)+.028f);};
        // Clip against both triangles of each terrain cell, so paint follows the surface even on a crest.
        for(float x=std::floor(std::max(box.left,tileBounds.left)/terrainStep)*terrainStep;
            x<std::min(box.right,tileBounds.right);x+=terrainStep) {
            const auto column=clipPaint(clipPaint(ribbon,{-1.f,0.f},-x),{1.f,0.f},x+terrainStep);
            for(float z=std::floor(std::max(box.top,tileBounds.top)/terrainStep)*terrainStep;
                z<std::min(box.bottom,tileBounds.bottom);z+=terrainStep) {
                const auto cell=clipPaint(clipPaint(column,{0.f,-1.f},-z),{0.f,1.f},z+terrainStep);
                for(float sign:{-1.f,1.f}) {
                    const auto half=clipPaint(cell,{sign,-sign},sign*(x-z));
                    for(std::size_t i=2;i<half.count;++i)
                        horizontal(out,raised(half.points[0]),raised(half.points[i-1]),raised(half.points[i]),tint,1.f);
                }
            }
        }
    }
    float carriagewaySeparation(const Feature& road,Point center,Point direction,
                                const std::vector<const Feature*>& roads) const {
        if(lanesPerDirection(road.kind)!=2)return 0.f;
        const auto across=rightOf(direction);
        float nearest=17.f;
        for(const auto* other:roads) {
            if(other==&road||other->detail!=road.detail||lanesPerDirection(other->kind)!=2)continue;
            const auto area=other->bounds;
            if(!Bounds{area.left-17.f,area.top-17.f,area.right+17.f,area.bottom+17.f}.contains(center))continue;
            for(std::size_t edge=1;edge<other->points.size();++edge) {
                const auto a=other->points[edge-1],delta=other->points[edge]-a;
                const float span=length(delta);
                if(span<6.f)continue;
                const auto axis=delta*(1.f/span);
                if(std::abs(dot(axis,direction))<.983f)continue;
                const auto along=dot(center-a,axis);
                if(along<.7f||along>span-.7f)continue;
                const auto offset=std::abs(dot(a+axis*along-center,across));
                if(offset>4.65f&&offset<nearest)nearest=offset;
            }
        }
        return nearest<17.f?nearest:0.f;
    }
    void groundPaint(Geometry& out,Bounds extent,const ChunkIndex& cell,const std::vector<const Feature*>& roads) const {
        for(const auto* road:roads) {
            if(road->detail||road->kind<3||road->kind>5)continue;
            const auto& points=road->points;
            const float edge=roadW[road->kind]*.5f-.5f;
            float pathAt=0.f;
            for(std::size_t i=1;i<points.size();++i) {
                const Point a=points[i-1],b=points[i];
                const float distance=length(b-a);
                const float at=pathAt;
                pathAt+=distance;
                if(distance<.075f||!Bounds{std::min(a.x,b.x)-12.f,std::min(a.z,b.z)-12.f,
                   std::max(a.x,b.x)+12.f,std::max(a.z,b.z)+12.f}.touches(extent))continue;
                const Point direction=(b-a)*(1.f/distance);
                const Point normal=rightOf(direction);
                const Point begin=i>1?paintJoin(unit(a-points[i-2]),direction):normal;
                const Point end=i+1<points.size()?paintJoin(direction,unit(points[i+1]-b)):normal;
                const auto duplicate=[&](Point point) {
                    for(const auto* other:roads) {
                        if(other==road||other->detail||other->kind<road->kind)continue;
                        if(other->kind==road->kind&&
                           (other->points.size()<road->points.size()||
                            (other->points.size()==road->points.size()&&!std::less<const Feature*>{}(other,road))))continue;
                        const auto bounds=other->bounds;
                        const float tolerance=lanesPerDirection(road->kind)==2&&lanesPerDirection(other->kind)==2?
                            4.65f:2.6f;
                        if(!Bounds{bounds.left-tolerance,bounds.top-tolerance,bounds.right+tolerance,bounds.bottom+tolerance}.contains(point))continue;
                        for(std::size_t j=1;j<other->points.size();++j) {
                            const auto p=other->points[j-1],axis=other->points[j]-p;
                            const float span=length(axis);
                            if(span<.06f)continue;
                            const auto tangent=axis*(1.f/span);
                            const float seek=dot(point-p,tangent);
                            if(seek>=-.25f&&seek<=span+.25f&&std::abs(dot(tangent,direction))>.95f&&
                               std::abs(dot(point-p,rightOf(tangent)))<tolerance)return true;
                        }
                    }
                    return false;
                };
                const auto stripe=[&](float from,float to,float offset,Color tint){
                    const Point fromSide=from<.001f?begin:normal;
                    const Point toSide=to>distance-.001f?end:normal;
                    terrainPaint(out,extent,a+direction*from+fromSide*offset,a+direction*to+toSide*offset,
                                 fromSide*paintHalfWidth,toSide*paintHalfWidth,tint);
                };
                for(float from=0.f;from<distance;from+=5.f) {
                    const float to=std::min(from+5.f,distance);
                    const auto center=a+direction*((from+to)*.5f);
                    if(!Bounds{extent.left-14.f,extent.top-14.f,extent.right+14.f,extent.bottom+14.f}.contains(center)||
                       duplicate(center))continue;
                    const float separation=carriagewaySeparation(*road,center,direction,roads);
                    const float border=separation>0.f?std::min(edge,separation*.5f-.28f):edge;
                    for(float side:{-border,border})stripe(from,to,side,edgePaint);
                    const bool wide=lanesPerDirection(road->kind)==2&&separation==0.f;
                    if(wide)for(float side:{-.15f,.15f})stripe(from,to,side,edgePaint);
                    for(int line=0;line<(wide?2:1);++line){
                        const float offset=wide?laneWidth(road->kind)*(line?1.f:-1.f):0.f;
                        paintDashes(from,to,at,[&](float first,float last){stripe(first,last,offset,lanePaint);});
                    }
                }
            }
        }
        for(const auto* crossing:cell.props) {
            if(crossing->kind!=2&&crossing->kind!=3)continue;
            const Point point=crossing->points.front();
            float nearest=5.f,halfWidth=0.f;
            Point axis{},center{};
            for(const auto* road:roads) {
                if(road->kind<1||road->kind>5||road->detail)continue;
                for(std::size_t i=1;i<road->points.size();++i) {
                    const Point a=road->points[i-1],edge=road->points[i]-a;
                    if(dot(edge,edge)<.001f)continue;
                    const Point p=a+edge*std::clamp(dot(point-a,edge)/dot(edge,edge),0.f,1.f);
                    const float distance=length(p-point);
                    if(distance>=nearest)continue;
                    nearest=distance;axis=unit(edge);halfWidth=roadW[road->kind]*.5f;center=p;
                }
            }
            const Point across=rightOf(axis);
            for(float x=.6f-halfWidth;x<halfWidth-.33f;x+=1.04f) {
                const Point p=center+across*x;
                terrainPaint(out,extent,p-axis*1.72f,p+axis*1.72f,across*.26f,across*.26f,edgePaint);
            }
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
    void streetLamp(Batch& batch,std::vector<Vector3>& lights,Point p,float h,float side=1) const {
        float y=height(p);
        box(batch[Plain],v3(p,y+h*.5f),{.13f,h,.13f},{117,122,116,255});
        box(batch[Plain],{p.x,y+h-.12f,p.z+side*.54f},{.08f,.1f,1.21f},{127,134,128,255});
        box(batch[Plain],{p.x,y+h-.23f,p.z+side*1.08f},{.25f,.095f,.46f},{204,205,186,255});
        const Vector3 lamp{p.x,y+h-.291f,p.z+side*1.08f};
        box(batch[Luminous],lamp,{.225f,.028f,.41f},{255,219,159,255});
        lights.push_back(lamp);
    }
    void streetFurniture(Batch& batch,const Feature& item) const {
        const auto p=item.points.front();
        const auto kind=item.kind;
        const float floor=height(p);
        const auto piece=[&](float x,float y,float z,float w,float h,float d,Color paint,Surface material=Plain) {
            box(batch[material],{p.x+x,floor+y,p.z+z},{w,h,d},paint);
        };
        constexpr Color steel{74,87,89,255},stone{152,141,121,255},orange{209,97,51,255};
        if(kind==4) {
            box(batch[Brick],v3(p,floor+.46f),{1.72f,.08f,.48f},{153,100,68,255});
            box(batch[Brick],{p.x,floor+.73f,p.z+.22f},{1.72f,.31f,.07f},{153,100,68,255});
            for(float x:{-.57f,.57f})box(batch[Plain],{p.x+x,floor+.21f,p.z},{.10f,.42f,.42f},{54,62,64,255});
        } else if(kind==5) {
            box(batch[Plain],v3(p,floor+.38f),{.46f,.76f,.45f},{63,86,80,255});
            box(batch[Plain],v3(p,floor+.78f),{.50f,.055f,.48f},{53,56,57,255});
        } else if(kind==6||kind==7) {
            for(float x:{-.62f,0.f,.62f})box(batch[Plain],{p.x+x,floor+.34f,p.z},{.08f,.68f,.44f},{120,131,136,255});
        } else if(kind==8||kind==9||kind==19) {
            const Color tint=kind==9?Color{179,50,37,255}:steel;
            piece(0,.35f,0,.22f,.70f,.22f,tint);
            piece(0,.69f,0,.29f,.10f,.29f,kind==8?Color{224,217,187,255}:tint);
            if(kind!=8)piece(.13f,.62f,0,.26f,.13f,.10f,tint);
        } else if(kind==10) {
            piece(0,.11f,0,1.8f,.22f,1.58f,stone,Concrete);
            piece(0,.69f,0,1.15f,1.0f,.84f,stone,Concrete);
            piece(0,1.44f,0,.83f,.48f,.65f,{119,112,102,255},Concrete);
            piece(0,1.36f,.333f,.57f,.32f,.048f,{57,55,49,255});
        } else if(kind==12) {
            ellipsoid(batch[Concrete],v3(p,floor+.20f),{1.7f,.28f,1.7f},stone);
            ellipsoid(batch[Water],v3(p,floor+.40f),{1.48f,.09f,1.48f},{95,147,164,255});
            piece(0,.55f,0,.19f,.90f,.19f,{186,209,211,255},Water);
        } else if(kind==13) {
            piece(0,1.30f,0,3.05f,2.60f,2.35f,{206,215,220,255},PhotoMetal);
            piece(0,2.62f,0,3.24f,.18f,2.56f,{105,116,117,255},RoofDark);
            piece(-.43f,1.49f,1.19f,1.66f,1.12f,.09f,{149,174,183,255},Glass);
            piece(-.43f,.93f,1.28f,1.82f,.12f,.31f,{193,198,193,255},PhotoMetal);
            piece(.90f,1.13f,1.20f,.75f,2.16f,.12f,{104,124,134,255},PhotoMetal);
        } else if(kind==14) {
            const float h=std::clamp(item.height,9.f,90.f);
            if(item.detail) {
                piece(0,h*.5f,0,1.8f,h,1.8f,{152,121,99,255},Brick);
                piece(0,h-.3f,0,2.1f,.72f,2.1f,stone);
            } else {
                for(float x:{-.38f,.38f})for(float z:{-.38f,.38f})
                    piece(x,h*.5f,z,.14f,h,.14f,steel);
                for(float y=3.f;y<h;y+=3.f)piece(0,y,0,1.1f,.13f,1.1f,steel);
                piece(0,h*.82f,0,2.6f,.13f,.15f,steel);
            }
        } else if(kind==17||kind==20||kind==27) {
            const bool container=kind!=20;
            piece(0,.63f,0,container?1.32f:.84f,1.26f,.69f,
                  container?Color{103,162,117,255}:Color{145,156,169,255},PhotoMetal);
            piece(0,1.10f,.35f,.48f,.13f,.025f,{36,47,51,255});
            if(container)piece(0,1.26f,0,1.4f,.12f,.76f,{76,107,87,255},PhotoMetal);
        } else if(kind==21) {
            for(float x:{-1.10f,1.10f})for(float z:{-.46f,.46f})piece(x,1.04f,z,.08f,2.08f,.083f,orange);
            piece(0,2.08f,0,2.55f,.08f,.08f,orange);
            for(float x:{-.25f,.25f})piece(x,1.24f,0,.020f,1.53f,.020f,steel);
            piece(0,.46f,0,.57f,.09f,.29f,steel);
        } else if(kind==22) {
            const Facade playground{batch,p,{1,0},{0,1},floor};
            for(float z:{-.33f,.33f})piece(0,.72f,z,.10f,1.44f,.10f,orange);
            for(int step=0;step<9;++step)
                playground.slab(step*.20f,1.43f-step*.14f,0,.28f,.13f,.55f,{92,145,174,255});
        } else if(kind>=23&&kind<=25) {
            piece(0,.66f,0,1.32f,.16f,1.23f,orange);
            for(float x:{-.64f,.64f})for(float z:{-.57f,.57f})piece(x,.69f,z,.08f,1.38f,.08f,steel);
            piece(0,1.36f,0,1.32f,.10f,1.21f,{163,184,99,255});
        } else if(kind==26) {
            fortressGate(batch,p,floor);
        } else if(kind==28||kind==30) {
            const bool large=kind==30;
            const float size=large?3.2f:1.15f;
            for(float sign:{-1.f,1.f})piece(sign*size*.43f,.82f,0,.075f,1.64f,.089f,steel);
            piece(0,1.63f,0,size,large?1.49f:.82f,.10f,{124,151,154,255},PhotoMetal);
            piece(0,1.63f,.056f,size*.94f,large?1.38f:.73f,.011f,{183,194,182,255});
        } else if(kind==29) {
            for(float x:{-1.08f,1.08f})for(float z:{-.76f,.76f})piece(x,1.12f,z,.090f,2.24f,.10f,steel);
            piece(0,2.26f,0,2.58f,.13f,1.84f,{120,141,143,255},PhotoMetal);
            piece(0,1.25f,.76f,2.1f,1.35f,.08f,{145,167,173,255},Glass);
        }
    }
    void barrier(Batch& batch,const Feature& item,Bounds extent) const {
        const float h=std::clamp(item.height,.45f,5.f);
        for(std::size_t i=1;i<item.points.size();++i) {
            const auto start=item.points[i-1],end=item.points[i];
            const auto size=length(end-start);
            if(size<.14f)continue;
            const auto axis=unit(end-start);
            const float step=item.detail==0?2.45f:6.f;
            for(float t=0;t<size;t+=step) {
                const float endAt=std::min(t+step,size);
                const auto center=start+axis*((t+endAt)*.5f);
                if(!extent.contains(center))continue;
                const float width=endAt-t;
                const Facade wall{batch,center,axis,rightOf(axis),height(center)-.09f};
                if(item.detail==0) {
                    constexpr Color iron{75,82,80,255};
                    wall.slab(0,.16f,0,width,.32f,.22f,{145,139,123,255},Concrete);
                    wall.slab(0,h-.13f,0,width,.058f,.044f,iron);
                    wall.slab(0,h*.45f,0,width,.039f,.041f,iron);
                    for(float x=-width*.49f;x<width*.48f;x+=.31f)wall.slab(x,h*.57f,0,.031f,h*.89f,.035f,iron);
                    wall.slab(-width*.49f,h*.50f,0,.09f,h,.09f,iron);
                } else wall.slab(0,h*.49f,0,width+.035f,h,item.detail==2?.59f:.38f,
                                 item.detail==2?Color{98,136,74,255}:Color{156,144,122,255},item.detail==2?Plain:Brickwall);
            }
        }
    }
    void roadMesh(Batch& batch,const Feature& f,Bounds extent,const std::vector<const Feature*>& roads) const {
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
                const Point center=(a+c)*.5f;
                if(center.x<extent.left||center.x>=extent.right||center.z<extent.top||center.z>=extent.bottom)continue;
                float floor=.085f+kind*.004f+(f.detail?.045f:0);
                if(kind!=0&&kind!=6) {
                    for(float side:{-1.f,1.f})
                        roadStrip(batch[Concrete],a,c,.78f,.78f,(width+.77f)*side,{172,173,163,255},floor-.017f,f,4);
                }
                const auto surfaceKind=kind==6?Gravel:kind==0?Concrete:Asphalt;
                Color pavement=kind==0?Color{161,155,145,255}:kind==6?Color{161,154,147,255}:Color{102,105,109,255};
                roadStrip(batch[surfaceKind],a,c,width,width,0,pavement,floor,f,9);
                if((kind>2||f.detail)&&kind>0&&kind<6) {
                    const Point lateral=rightOf(direction);
                    const float limit=std::min(distance,b+16.f);
                    const float yA=deck(a,f)+floor+.025f,yB=deck(c,f)+floor+.025f;
                    const auto stripe=[&](float start,float end,float offset,Color tint) {
                        const auto point=[&](float along,float side) {
                            const float height=std::lerp(yA,yB,(along-b)/(limit-b));
                            return v3(previous+direction*along+lateral*(offset+side),height);
                        };
                        const auto a0=point(start,-paintHalfWidth),a1=point(start,paintHalfWidth);
                        const auto b0=point(end,-paintHalfWidth),b1=point(end,paintHalfWidth);
                        horizontal(batch[RoadPaint],a0,b0,b1,tint,1.f);
                        horizontal(batch[RoadPaint],a0,b1,a1,tint,1.f);
                    };
                    const float separation=carriagewaySeparation(f,center,direction,roads);
                    const float border=separation>0.f?std::min(width-.46f,separation*.5f-.28f):width-.46f;
                    for(float side:{-1.f,1.f}) {
                        stripe(b,limit,border*side,edgePaint);
                        if(f.detail)roadStrip(batch[Concrete],a,c,.097f,.097f,(width+1.40f)*side,{150,154,158,255},floor+.105f,f,4);
                    }
                    if(lanesPerDirection(kind)==2&&separation==0.f){
                        for(float side:{-1.f,1.f}){
                            stripe(b,limit,side*.15f,edgePaint);
                            paintDashes(b,limit,pathAt,[&](float from,float to){stripe(from,to,laneWidth(kind)*side,lanePaint);});
                        }
                    } else paintDashes(b,limit,pathAt,[&](float from,float to){stripe(from,to,0.f,lanePaint);});
                }
                if(kind==6)for(float side:{-.73f,.73f})
                    roadStrip(batch[Plain],a,c,.06f,.06f,side,{123,120,112,255},floor+.065f,f,1);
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
        if(label==5)return railwayStation(batch,center,base);
        if(label==6)return dramaTheatre(batch,center,base);
        if(label==7)return theatreFountain(batch,center,base,(f.bounds.right-f.bounds.left)*.5f);
        // OpenStreetMap way 89534000, Metallurgov Avenue 20.
        const bool palace=length(center-Point{-1008.48f,945.21f})<.45f;
        const bool october=length(center-Point{-1009.90f,221.57f})<.45f;
        const bool met44=length(center-Point{-1024.85f,146.89f})<.45f;
        const bool localMuseum=length(center-Point{-1169.93f,496.88f})<.45f;
        h=palace?15.7f:october?14.1f:met44?17.1f:std::min(h,110.f);
        const auto wall=label==8?PhotoCathedral:label==9?Plain:label==12?PhotoFortress:label==1||label==11?Plaster:
            label==2||label==14?Brickwall:label==3?Office:label==4?Brick:label==10?PhotoMuseum:
            label==13?PhotoMetal:label==15?PhotoKirova:Panel;
        const auto roof=label==4||label==10||label==11?Roof:RoofDark;
        Color tint=shift({227,223,210,255},.88f+random(hash+7)*.14f);
        if(label==8)tint={247,242,230,255};
        if(label==9||label==11)tint={237,228,207,255};
        if(label==10)tint={255,244,227,255};
        if(label==12)tint={240,233,221,255};
        if(label==15)tint={242,240,217,255};
        Point along{1.f,0.f};
        float longest=0.f;
        for(std::size_t i=1;i<f.points.size();++i) {
            const auto edge=f.points[i]-f.points[i-1];
            if(length(edge)>longest){longest=length(edge);along=unit(edge);}
        }
        if(along.x<0.f)along=along*(-1.f);
        const auto side=rightOf(along);
        float width=0,depth=0;
        for(const auto point:f.points) {
            width=std::max(width,std::abs(dot(point-center,along))*2.f);
            depth=std::max(depth,std::abs(dot(point-center,side))*2.f);
        }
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
            if(wall==Panel||wall==Plaster||wall==Brickwall||wall==Office) {
                // Integer offsets keep the same photo repeat and give each face its own lit panes.
                const auto faceSeed=seed((a+b)*.5f);
                const float x=float(faceSeed%97),y=float((faceSeed/97)%97);
                auto& facade=batch[wall];
                facade.tri(av,bv,v3(b,base+h),{x,y+v},{x+u,y+v},{x+u,y},tint);
                facade.tri(av,v3(b,base+h),v3(a,base+h),{x,y+v},{x+u,y},{x,y},tint);
            } else {
                batch[wall].quad(av,bv,v3(b,base+h),v3(a,base+h),tint,u,v);
            }
            const auto facePhoto=[&](Surface source,Point left,Point right,float bottom,float top) {
                batch[source].quad(v3(left,base+bottom),v3(right,base+bottom),
                    v3(right,base+top),v3(left,base+top),WHITE);
            };
            if(october&&len>21.f&&a.x<-1034.f&&b.x<-1034.f) {
                const auto near=a.z<b.z?a:b,far=a.z<b.z?b:a;
                facePhoto(PhotoOctober,near+Point{-.14f,0},far+Point{-.14f,0},.20f,h-.10f);
            }
            if(met44&&len>59.f&&a.z>170.f&&b.z>170.f) {
                const auto west=a.x<b.x?a:b,east=a.x<b.x?b:a;
                facePhoto(PhotoMet44,west+Point{0,.15f},east+Point{0,.15f},.12f,h-.12f);
            }
            if(localMuseum&&len>21.f&&a.x>-1128.f&&b.x>-1128.f) {
                const auto north=a.z<b.z?a:b,south=a.z<b.z?b:a;
                facePhoto(PhotoLocalMuseum,south+Point{.15f,0},north+Point{.15f,0},.22f,4.0f);
            }
            if(palace&&len>72.f&&std::abs(a.z-921.75f)<.45f&&std::abs(b.z-921.75f)<.45f) {
                const Point front{0.f,-.12f};
                const auto left=Point{std::max(a.x,b.x)-11.0f,921.75f}+front;
                const auto right=Point{std::min(a.x,b.x)+11.0f,921.75f}+front;
                batch[PhotoPalace].quad(v3(left,base+.25f),v3(right,base+.25f),
                    v3(right,base+h-.05f),v3(left,base+h-.05f),WHITE);
            }
            if(label==14&&len>21.f&&dot(rightOf(unit(b-a)),Point{-1,0})>.85f) {
                const Point offset=rightOf(unit(b-a))*.065f;
                const auto left=a+offset,right=b+offset;
                const float bottom=base+h*.48f,top=base+h*.958f;
                batch[PhotoMetallurgov].quad(v3(left,bottom),v3(right,bottom),v3(right,top),v3(left,top),WHITE);
            }
            if(label==13&&len>2.65f) {
                const auto axis=unit(b-a);
                const Facade counter{batch,(a+b)*.5f,axis,rightOf(axis),base};
                counter.slab(0,1.59f,.085f,len*.62f,1.13f,.11f,{143,168,181,255},Glass);
                counter.slab(0,1.03f,.217f,len*.67f,.11f,.30f,{205,212,214,255},PhotoMetal);
            }
            if(((label>=8&&label<=11)||label==15)&&len>2.9f) {
                const auto axis=unit(b-a);
                const Facade face{batch,(a+b)*.5f,axis,rightOf(axis),base};
                const Color trim=label==9?Color{150,63,48,255}:
                    label==10?Color{143,100,66,255}:Color{245,232,199,255};
                face.slab(0,h-.19f,.065f,len+.08f,.30f,.23f,trim);
                face.slab(0,.37f,.076f,len,.85f,.25f,{141,131,116,255},Concrete);
                if(label==8||label==9) {
                    face.slab(0,5.08f,.085f,len,.28f,.18f,trim);
                    for(float end:{-1.f,1.f})face.slab(end*(len*.5f-.20f),h*.51f,.11f,.27f,h-.35f,.2f,trim);
                }
                const float spacing=label==10?2.45f:4.2f;
                const int bays=std::max(1,int(len/spacing));
                for(int bay=0;bay<bays;++bay) {
                    const float x=((bay+.5f)/bays-.5f)*len;
                    const float y=label==10?2.28f:3.28f;
                    const float w=label==10?.89f:1.04f;
                    face.slab(x,y,.09f,w+.24f,2.1f,.14f,trim);
                    face.slab(x,y,.17f,w,1.88f,.11f,{69,93,108,255},Glass);
                    face.slab(x,y,.24f,.08f,1.88f,.05f,trim);
                    face.slab(x,y-.04f,.24f,w,.075f,.05f,trim);
                    if(label==8||label==9) {
                        face.slab(x,7.36f,.10f,w+.18f,2.13f,.13f,trim);
                        face.slab(x,7.29f,.19f,w,1.76f,.09f,{67,88,102,255},Glass);
                        face.slab(x,8.50f,.15f,w*.72f,.24f,.13f,trim);
                    }
                }
            }
            if(len>8&&h>4&&label!=4&&label<8) {
                const Point axis=unit(b-a);
                const Facade face{batch,(a+b)*.5f,axis,rightOf(axis),base};
                constexpr Color curb{148,142,130,255},trim{213,211,196,255};
                face.slab(0,.12f,.045f,len,1.12f,.13f,curb);
                face.slab(0,h-.14f,.075f,len+.22f,.33f,.36f,trim);
                if(len>14) {
                    const float entry=len*.18f;
                    face.slab(entry,1.38f,.085f,2.1f,2.76f,.19f,{68,71,68,255});
                    face.slab(entry,1.68f,.2f,1.84f,1.72f,.09f,{177,180,185,255},Glass);
                    face.slab(entry,1.28f,.255f,.09f,2.57f,.055f,curb);
                    face.slab(entry,2.86f,.69f,3.4f,.19f,1.56f,trim);
                }
                if(len>17&&h>7&&wall!=Office) {
                    const int bays=int(u*2);
                    const int floors=std::min(16,int(v*2));
                    const float spacing=len/bays;
                    for(int bay=1;bay<bays;bay+=4) {
                        float x=(bay+.5f)*spacing-len*.5f;
                        for(int floor=1;floor<floors;floor++) {
                            float y=h-(floors-floor)*(h+.55f)/floors;
                            face.slab(x,y,.49f,2.71f,.16f,1.08f,trim);
                            const Color balcony=shift(curb,.76f+random(hash+floor+bay)*.5f);
                            face.slab(x,y+.54f,1,2.68f,.94f,.065f,balcony);
                            for(float side:{-1.f,1.f})
                                face.slab(x+side*1.29f,y+.54f,.5f,.06f,.94f,1.f,balcony);
                            face.slab(x,y+1.05f,1,2.72f,.052f,.094f,{68,76,80,255});
                        }
                    }
                }
            }
            if(len>5) {
                auto p0=v3(a,base+h-.09f),p1=v3(b,base+h-.09f);
                const Point down=rightOf(unit(b-a))*.15f;
                batch[Concrete].quad(p0,p1,v3(b+down,base+h+.065f),v3(a+down,base+h+.065f),{199,190,170,255},u,.16f);
            }
        }
        if(label==8||label==9)churchUpper(batch,center,base+h,std::max(width,depth),std::min(width,depth),
                                         width>=depth?along:side,label==9);
        if(label==10||label==11||label==15||((f.detail==1||f.detail==2)&&area<1450)) {
            const Facade top{batch,center,along,side,base};
            const float length=width*.5f+.13f, run=depth*.5f+.13f;
            const float rise=std::clamp(run*(label==10?.27f:.43f),1.05f,4.2f);
            top.gable(length,h,rise,run,label==10?tint:Color{218,216,198,255},
                      label==10?Color{67,73,71,255}:Color{116,132,107,255});
        }
        if(label<5&&f.detail!=1&&f.detail!=2&&area>310&&area<1800&&random(hash+723)<.67f&&inside(center,f.points)) {
            box(batch[Concrete],v3(center,base+h+.53f),{2.25f,1.06f,3.8f},{166,162,150,255});
            box(batch[Roof],v3(center,base+h+1.075f),{2.49f,.13f,4.14f},{174,174,169,255});
        }
    }
    void tree(Batch& batch,Point p,float h,std::uint32_t hash)const {
        const float floor=height(p)-.08f;
        if(hash%12==1||(winter&&hash%12<4)) {
            box(batch[Plain],v3(p,floor+h*.39f),{.18f,h*.78f,.18f},{91,81,62,255});
            for(int tier=0;tier<5;++tier) {
                const auto color=shift(winter?Color{138,159,153,255}:Color{53,79,64,255},.84f+random(hash+tier)*.23f);
                const float y=floor+h*(.15f+tier*.16f);
                const float radius=h*(.24f-tier*.036f);
                const Vector3 apex=v3(p,y+h*.32f);
                for(int face=0;face<9;++face) {
                    const auto rim=[&](int side,float lift,float scale) {
                        const float angle=side*pi*2.f/9.f;
                        return v3(p+Point{std::cos(angle),std::sin(angle)}*(radius*scale),y+lift);
                    };
                    batch[Plain].tri(rim(face,0.f,1.f),rim(face+1,0.f,1.f),apex,{0,0},{1,0},{.5f,1},color);

                }
            }
            return;
        }
        const bool birch=hash%3==0;
        const float half=h*(birch?.31f:.411f);
        const float u0=birch?.556f:.002f,u1=birch?.99f:.551f;
        const Color tint=shift({181,183,187,255},.85f+random(hash+6)*.30f);
        auto& leaves=batch[Leaves];
        for(int i=0;i<3;i++){
            const float angle=pi*(random(hash+3)+i/3.f);
            const Point width=Point{std::cos(angle),std::sin(angle)}*half;
            const auto a=v3(p-width,floor),b=v3(p+width,floor);
            const auto c=v3(p+width,floor+h),d=v3(p-width,floor+h);
            leaves.tri(a,b,c,{u0,.995f},{u1,.995f},{u1,.002f},tint);
            leaves.tri(a,c,d,{u0,.995f},{u1,.002f},{u0,.002f},tint);
        }
    }
    void rebuildSnow(ChunkMesh& chunk) const {
        Geometry banks;
        for(const auto& bank:chunk.drifts) {
            const bool broken=brokenBanks.contains(snowbankKey(bank.center));
            const float top=broken?.075f:bank.height;
            const auto across=rightOf(bank.along);
            const auto crest=v3(bank.center,height(bank.center)+top);
            const auto ring=[&](int i,float scale,float rise) {
                const float angle=i*pi/6.f;
                const auto p=bank.center+(bank.along*(std::cos(angle)*bank.halfLength)+
                    across*(std::sin(angle)*bank.halfWidth))*scale;
                return v3(p,height(p)+rise);
            };
            for(int i=0;i<12;++i) {
                const auto l=ring(i,.57f,top*.56f),r=ring(i+1,.57f,top*.56f);
                horizontal(banks,crest,l,r,{222,233,248,255},1.f);
                horizontal(banks,l,ring(i,1.f,.04f),ring(i+1,1.f,.04f),{157,174,197,255},1.f);
                horizontal(banks,l,ring(i+1,1.f,.04f),r,{168,185,208,255},1.f);
            }
        }
        if(chunk.snowbanks.vertexCount)UnloadMesh(chunk.snowbanks);
        chunk.snowbanks=banks.upload();
        chunk.snowDirty=false;
    }
    void electricInfrastructure(Geometry& mesh,const Feature& line,int x,int z,bool tram) const {
        constexpr Color railSteel{126,127,128,255},wire{63,65,66,255},post{120,132,131,255};
        float distance=0.f;
        for(std::size_t edge=1;edge<line.points.size();++edge) {
            const Point first=line.points[edge-1],last=line.points[edge];
            const float size=length(last-first);
            if(size<.04f)continue;
            const auto direction=(last-first)*(1.f/size),across=rightOf(direction);
            const auto miter=[&](Point point,std::size_t i,float offset) {
                if(i==0||i+1==line.points.size())return point+across*offset;
                const auto before=unit(point-line.points[i-1]),after=unit(line.points[i+1]-point);
                return point+paintJoin(before,after)*offset;
            };
            for(float pos=0.f;pos<size;pos+=8.f) {
                const float end=std::min(pos+8.f,size);
                const auto mid=first+direction*((pos+end)*.5f);
                if(tile(mid.x)!=x||tile(mid.z)!=z)continue;
                const auto from=first+direction*pos,to=first+direction*end;
                const auto span=[&](float offset,float lift,float thickness,Color tint) {
                    const auto a=pos==0.f?miter(first,edge-1,offset):from+across*offset;
                    const auto b=end==size?miter(last,edge,offset):to+across*offset;
                    metalSpan(mesh,v3(a,drivingY(a)+lift),v3(b,drivingY(b)+lift),thickness,tint);
                };
                if(tram) {
                    span(-.762f,.128f,.054f,railSteel);
                    span(.762f,.128f,.054f,railSteel);
                    span(0.f,contactWireHeight,.030f,wire);
                } else for(int dir=0;dir<2;++dir) {
                    if(!(line.kind&(1<<dir)))continue;
                    const float lane=trolleyLane*(dir==0?1.f:-1.f);
                    span(lane-.28f,contactWireHeight,.026f,wire);
                    span(lane+.28f,contactWireHeight,.026f,wire);
                }
            }
            const float spacing=tram?49.f:57.f;
            for(float at=spacing*.45f+spacing*std::ceil((distance-spacing*.45f)/spacing);at<distance+size;at+=spacing) {
                const auto center=first+direction*(at-distance);
                if(tile(center.x)!=x||tile(center.z)!=z)continue;
                const auto pole=center+across*(tram?3.8f:10.1f);
                const float floor=drivingY(pole);
                const auto anchor=v3(center-across*(tram?.95f:2.55f),drivingY(center)+contactWireHeight+.15f);
                box(mesh,v3(pole,floor+3.f),{.13f,6.f,.13f},post);
                metalSpan(mesh,v3(pole,floor+5.9f),anchor,.032f,post);
            }
            distance+=size;
        }
    }
    ChunkMesh build(int x,int z) const {
        const Bounds b{x*tileSize,z*tileSize,(x+1)*tileSize,(z+1)*tileSize};
        Batch batch;
        ChunkMesh result{};result.x=x;result.z=z;
        terrain(batch,b);
        const auto cell=index.find(tileKey(x,z));
        if(cell!=index.end()) {
            const auto& c=cell->second;
            const auto& land=c.land.empty()?c.baseLand:c.land;
            const auto& water=c.water.empty()?c.baseWater:c.water;
            const auto& roads=c.roads.empty()?c.baseRoads:c.roads;
            groundPaint(batch[RoadPaint],b,c,roads);
            for(const auto* line:c.rails)electricInfrastructure(batch[Plain],*line,x,z,true);
            for(const auto* line:c.trolleyWires)electricInfrastructure(batch[Plain],*line,x,z,false);
            for(const auto* road:roads) {
                if(road->detail) {
                    roadMesh(batch,*road,b,roads);
                } else if(road->kind>=4&&road->kind<6) {
                    for(std::size_t i=1;i<road->points.size();++i) {
                        const auto a=road->points[i-1],next=road->points[i];
                        const float distance=length(next-a);
                        if(distance<18)continue;
                        const Point direction=(next-a)*(1/distance);
                        for(float at=23;at<distance;at+=43) {
                            const Point lamp=a+direction*at+rightOf(direction)*(roadW[road->kind]*.5f+1.15f);
                            if(b.contains(lamp)&&std::none_of(roads.begin(),roads.end(),[&](const Feature* other) {
                                const auto area=other->bounds;
                                return other->kind>=1&&other->kind<=5&&
                                    Bounds{area.left-9,area.top-9,area.right+9,area.bottom+9}.contains(lamp)&&
                                    distanceToRoad(lamp,*other)<roadW[other->kind]*.5f+.45f;
                            })&&std::none_of(c.props.begin(),c.props.end(),[&](const Feature* shape) {
                                return shape->kind==1&&length(shape->points.front()-lamp)<24.f;
                            }))streetLamp(batch,result.lamps,lamp,7.6f);
                        }
                    }
                }
            }
            if(winter)for(const auto* road:roads) {
                if(road->kind<1||road->kind>5||road->detail||road->points.size()<2)continue;
                const auto pattern=seed(road->points.front());
                const float spacing=23.f+random(pattern+77)*12.f;
                float nextBank=5.f+random(pattern+98)*11.f;
                for(std::size_t edge=1;edge<road->points.size();++edge) {
                    const auto from=road->points[edge-1],to=road->points[edge];
                    const float span=length(to-from);
                    if(span<.001f)continue;
                    const auto along=(to-from)*(1.f/span);
                    for(;nextBank<span;nextBank+=spacing) {
                        const auto roadside=from+along*nextBank;
                        const float side=seed(roadside)%2?1.f:-1.f;
                        const auto across=rightOf(along)*side;
                        const auto sizeSeed=seed(roadside);
                        const float halfLength=1.05f+random(sizeSeed+24)*4.15f;
                        const float halfWidth=.49f+random(sizeSeed+37)*1.17f;
                        const float bankHeight=.18f+random(sizeSeed+51)*1.27f;
                        const auto center=roadside+across*(roadW[road->kind]*.5f+.72f+halfWidth*.8f);
                        if(tile(center.x)!=x||tile(center.z)!=z)continue;
                        if(std::any_of(result.drifts.begin(),result.drifts.end(),[&](const Snowbank& earlier) {
                            return length(center-earlier.center)<5.f;
                        }))continue;
                        if(std::any_of(c.buildings.begin(),c.buildings.end(),[&](const Feature* other) {
                            const auto box=other->bounds;
                            return Bounds{box.left-1.1f,box.top-1.1f,box.right+1.1f,box.bottom+1.1f}.contains(center);
                        }))continue;
                        if(std::any_of(roads.begin(),roads.end(),[&](const Feature* other) {
                            const auto box=other->bounds;
                            return other!=road&&other->kind>0&&other->kind<6&&!other->detail&&
                                Bounds{box.left-10,box.top-10,box.right+10,box.bottom+10}.contains(center)&&
                                distanceToRoad(center,*other)<roadW[other->kind]*.5f+1.20f;
                        }))continue;
                        result.drifts.push_back({center,along,halfLength,halfWidth,bankHeight});

                    }
                    nextBank-=span;
                }
            }
            for(auto* f:c.buildings)building(batch,*f);
            for(auto* prop:c.props) {
                const auto p=prop->points.front();
                if(prop->kind==15){barrier(batch,*prop,b);continue;}
                if(tile(p.x)!=x||tile(p.z)!=z)continue;
                if(movableProp(*prop)) {
                    Batch pieces;
                    if(prop->kind==1)streetLamp(pieces,result.lamps,p,prop->height);
                    else streetFurniture(pieces,*prop);
                    PropMesh body{prop,v3(p,height(p)),{}};
                    for(int i=0;i<SurfaceCount;++i) {
                        auto mesh=pieces[i].upload();
                        if(mesh.vertexCount)body.parts.emplace_back(static_cast<Surface>(i),mesh);
                    }
                    result.props.push_back(std::move(body));
                    continue;
                }
                if(prop->kind==0)tree(batch,p,std::clamp(prop->height,3.0f,24.0f),seed(p));
                else if(prop->kind==1)streetLamp(batch,result.lamps,p,prop->height);
                else if(prop->kind>=4)streetFurniture(batch,*prop);
            }
            int plants=0;
            auto hash=seed(midpoint(b));
            for(int i=0;i<350&&plants<84;i++) {
                const Point p{b.left+random(hash+i*7)*tileSize,b.top+random(hash+i*7+1)*tileSize};
                if(Bounds{-1068,821,-964,890}.contains(p)||Bounds{-1207,1928,-1040,2061}.contains(p))continue;
                if(std::any_of(c.buildings.begin(),c.buildings.end(),[&](const Feature* f){
                    const auto area=f->bounds;
                    return f->kind>=8&&f->kind<=12&&Bounds{area.left-14,area.top-14,area.right+14,area.bottom+14}.contains(p);
                }))continue;
                bool green=false;
                for(auto* f:land)if(f->kind==1&&f->bounds.contains(p)&&inside(p,f->points)){green=true;break;}
                for(auto* f:c.grounds)if(f->kind==1&&f->bounds.contains(p)&&inside(p,f->points)){green=true;break;}
                if(!green&&i>72)continue;
                if(std::any_of(c.grounds.begin(),c.grounds.end(),[&](const Feature* f){return f->kind!=1&&f->bounds.contains(p)&&inside(p,f->points);} ))continue;
                if(std::any_of(c.walkways.begin(),c.walkways.end(),[&](const Feature* f){
                    return Bounds{f->bounds.left-2.5f,f->bounds.top-2.5f,f->bounds.right+2.5f,f->bounds.bottom+2.5f}.contains(p)
                        &&distanceToRoad(p,*f)<2.5f;
                }))continue;
                if(std::any_of(water.begin(),water.end(),[&](const Feature* f){return f->bounds.contains(p)&&inside(p,f->points);} ))continue;
                if(std::any_of(c.buildings.begin(),c.buildings.end(),[&](const Feature* f){return f->bounds.contains(p);} ))continue;
                bool near=false;
                for(auto* r:roads) {
                    const auto rb=r->bounds;
                    if(!Bounds{rb.left-12,rb.top-12,rb.right+12,rb.bottom+12}.contains(p))continue;
                    if(distanceToRoad(p,*r)<roadW[std::min(6,int(r->kind))]*.5f+2.2f) {near=true;break;}
                }
                if(near)continue;
                tree(batch,p,green?7.2f+random(hash+i*3)*10.f:6.f+random(hash+i*3)*6.f,hash+i);
                ++plants;
            }
        }
        rebuildSnow(result);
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
        const auto budget=std::min<std::size_t>(entryWarmup?4:1,requests.size());
        std::partial_sort(requests.begin(),requests.begin()+budget,requests.end(),
                          [](auto a,auto b){return a.priority<b.priority;});
        for(std::size_t i=0;i<budget;++i) {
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
        if(libraryShader||currentFinish==material)return;
        currentFinish=material;
        int foliage=material==Leaves;
        SetShaderValue(shader,foliageUniform,&foliage,SHADER_UNIFORM_INT);
        const int painted=material==RoadPaint;
        SetShaderValue(shader,roadPaintUniform,&painted,SHADER_UNIFORM_INT);
        const int snow=material==Roof?1:material==Asphalt?2:0;
        SetShaderValue(shader,snowSurfaceUniform,&snow,SHADER_UNIFORM_INT);
        const int emissive=material==Luminous;
        const int windows=material==Panel?1:material==Plaster?2:material==Brickwall?3:material==Office?4:0;
        SetShaderValue(shader,luminousUniform,&emissive,SHADER_UNIFORM_INT);
        SetShaderValue(shader,windowsUniform,&windows,SHADER_UNIFORM_INT);
        if(basicGraphics&&windows>0&&!libraryShader) {
            surface[material].shader=phase==DayPhase::Day?Shader{rlGetShaderIdDefault(),rlGetShaderLocsDefault()}:shader;
        }
        Vector2 value{.027f,.91f};
        if(material==Glass)value={.75f,.15f};
        else if(material==PaintBlue||material==PaintIvory)value={.31f,.29f};
        else if(material==Asphalt)value={.085f,.81f};
        else if(material==Water)value={.55f,.34f};
        else if(material==Roof)value={.15f,.58f};
        SetShaderValue(shader,finishUniform,&value,SHADER_UNIFORM_VEC2);
    }
    void drawShadow(Point center,Vector3 sunDirection) {
        Camera3D sun{};
        const auto target=v3(center,height(center)+4.0f);
        sun.position=Vector3Add(target,Vector3Scale(sunDirection,115.f));
        sun.target=target;sun.up={0,1,0};sun.fovy=148;sun.projection=CAMERA_ORTHOGRAPHIC;
        BeginTextureMode(shadow);
        ClearBackground(WHITE);
        BeginMode3D(sun);
        lightProjection=MatrixMultiply(rlGetMatrixModelview(),rlGetMatrixProjection());
        rlDisableBackfaceCulling();
        for(const auto& [key,chunk]:chunks) {
            const auto offset=Point{(chunk.x+.5f)*tileSize,(chunk.z+.5f)*tileSize}-center;
            if(length(offset)>250)continue;
            const auto plain=caster.maps[MATERIAL_MAP_DIFFUSE].texture;
        for(Surface s:{Panel,Plaster,Brickwall,Office,Roof,Brick,RoofDark,Concrete,Plain,PhotoStation,
                       PhotoTheatre,PhotoFortress,PhotoMuseum,PhotoCathedral,PhotoMetal,PhotoMetallurgov,PhotoKirova,Leaves}) {
                if(s==Leaves)SetMaterialTexture(&caster,MATERIAL_MAP_DIFFUSE,textures[Leaves]);
                if(chunk.meshes[s].vertexCount)DrawMesh(chunk.meshes[s],caster,MatrixIdentity());
            }
            SetMaterialTexture(&caster,MATERIAL_MAP_DIFFUSE,plain);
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
        rlDisableDepthMask();
        object(shadowPlane,Plain,v3(center,floor+.045f),{width,1,length},{255,255,255,static_cast<unsigned char>(std::clamp(int(217*intensity),0,255))},yaw);
        rlEnableDepthMask();
        diffuse.texture=old;
    }
    void smoke(Point origin,float floor,float damage,Point velocity) {
        if(damage<.53f)return;
        const auto forward=Vector3Normalize(Vector3Subtract(camera.target,camera.position));
        for(int i=0;i<11;++i) {
            const float age=std::fmod(frameTime*.64f+i/11.f,1.f);
            const Point drift=(Point{.65f,.24f}-velocity*.23f)*age;
            const Point at=origin+drift+Point{std::sin(age*8+i),std::cos(age*6+i)}*(age*.39f);
            const float size=.36f+age*1.45f;
            const auto center=v3(at,floor+age*2.8f);
            const auto offset=Vector3Subtract(center,camera.position);
            const float depth=Vector3DotProduct(offset,forward);
            if(depth<=.30f)continue;
            const float nearFade=std::clamp((Vector3Length(offset)-size*.48f)/1.8f,0.f,1.f);
            const float opacity=(1.f-age)*std::min(136.f,(damage-.4f)*238.f)*nearFade;
            if(opacity>=1.f)smokePuffs.push_back({center,size,opacity,depth});
        }
    }
    void drawSmoke() {
        if(smokePuffs.empty())return;
        std::sort(smokePuffs.begin(),smokePuffs.end(),[](auto a,auto b){return a.depth>b.depth;});
        auto& diffuse=surface[Plain].maps[MATERIAL_MAP_DIFFUSE];
        const auto old=diffuse.texture;
        diffuse.texture=smokeTexture;
        // Transparent particles still respect opaque objects, but never block another draw in the depth buffer.
        rlDisableDepthMask();
        for(const auto& puff:smokePuffs) {
            const auto aim=Vector3Subtract(camera.position,puff.center);
            const float yaw=std::atan2(aim.x,aim.z);
            const float pitch=-std::atan2(aim.y,std::hypot(aim.x,aim.z));
            object(signBoard,Plain,puff.center,{puff.size,puff.size,1},
                   {83,86,87,static_cast<unsigned char>(puff.opacity)},yaw,MatrixRotateX(pitch));
        }
        rlEnableDepthMask();
        diffuse.texture=old;
        smokePuffs.clear();
    }
    void vehicle(const Vehicle& traffic,bool doorOpen,bool close) {
        const auto& spec=vehicleSpec(traffic);
        const float y=traffic.road?height(traffic.position)+.028f:drivingY(traffic.position);
        if(close)groundShadow(traffic.position+Point{.33f,.21f},y,spec.width*1.7f,spec.length*1.3f,traffic.yaw,.75f);
        const auto& parts=traffic.model<0?carShapes[std::size_t(traffic.kind)]:modelShapes[std::size_t(traffic.model)];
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
        if(close)object(parts[Lamps],Plain,origin,{1,1,1},WHITE,traffic.yaw,roll);
        const Vector2 normalMesh{};
        SetShaderValue(shader,extentUniform,&normalMesh,SHADER_UNIFORM_VEC2);
        const Point forward{std::sin(traffic.yaw),std::cos(traffic.yaw)}, right=rightOf(forward);
        if(close&&phase!=DayPhase::Day&&!traffic.detached)for(float side:{-1.f,1.f}) {
            const auto front=traffic.position+forward*(spec.length*.5f+.052f)+right*(side*spec.width*.36f);
            const auto rear=traffic.position-forward*(spec.length*.5f+.044f)+right*(side*spec.width*.38f);
            block(v3(front,y+.686f),{.17f,.076f,.048f},{252,235,199,255},Luminous,traffic.yaw);
            block(v3(rear,y+.682f),{.12f,.067f,.051f},{207,42,38,255},Luminous,traffic.yaw);
        }
        if(close&&traffic.braking&&!traffic.detached)for(float side:{-1.f,1.f}) {
            auto lamp=traffic.position-forward*(spec.length*.5f+.027f)+right*(side*spec.width*.37f);
            block(v3(lamp,y+.696f),{.16f,.068f,.067f},{252,54,30,255},Plain,traffic.yaw);
        }
        if(close)smoke(traffic.position+forward*(spec.length*.33f),y+spec.height*.59f,traffic.damage,
                     traffic.detached?traffic.momentum:forward*traffic.speed);
        if(doorOpen) {
            const auto openDoor=traffic.position-right*1.14f+forward*.42f;
            block(v3(openDoor,y+.78f),{.068f,.69f,.95f},{217,222,221,255},PaintIvory,traffic.yaw+1.01f);
            block(v3(openDoor,y+1.23f),{.049f,.27f,.87f},{105,135,153,255},Glass,traffic.yaw+1.01f);
        }
        if(traffic.chaseFlash>0.f&&close) {
            const float side=traffic.audioId%2?1.f:-1.f;
            const auto window=traffic.position+right*(side*(spec.width*.52f))+forward*.22f;
            object(roundCube,Plain,v3(window,y+spec.height*.78f),{.27f,.32f,.27f},{54,64,78,255},traffic.yaw);
            object(roundCube,Plain,v3(window+right*(side*.10f),y+spec.height*.94f),
                   {.17f,.19f,.17f},{162,138,117,255},traffic.yaw);
            block(v3(window+right*(side*.45f),y+spec.height*.76f),
                  {.31f,.17f,.28f},{255,202,72,255},Luminous,traffic.yaw);
        }
        if((traffic.patrol()||traffic.emergency())&&!traffic.detached&&traffic.departure<=0.f)for(int i=0;i<2;i++) {
            const bool pulse=int(frameTime*8)%2==i;
            const Color tint=(i==0||traffic.emergency())?(pulse?Color{60,179,255,255}:Color{31,64,127,255}):
                                  (pulse?Color{255,54,41,255}:Color{98,25,24,255});
            const auto p=traffic.position+right*(i==0?-.24f:.24f);
            block(v3(p,y+spec.height+.104f),{.34f,.09f,.19f},tint,pulse?Luminous:Plain,traffic.yaw);
        }
    }
    void block(Vector3 pos,Vector3 size,Color col,Surface mat=Plain,float yaw=0) {object(cube,mat,pos,size,col,yaw);}
    void landmarkNames(Point player,Font font) {
        auto label=[&](Texture2D& texture,const char* text,Point center,Point face,float elevation,
                       float width,float heightMeters,Color ink) {
            if(length(center-player)>290)return;
            if(!texture.id){
                auto image=GenImageColor(1024,84,BLANK);
                const auto size=std::min(70.f,69000.f/MeasureTextEx(font,text,70,2).x);
                const float left=(1024-MeasureTextEx(font,text,size,2).x)*.5f;
                ImageDrawTextEx(&image,font,text,{left,5},size,2,ink);
                texture=LoadTextureFromImage(image);
                UnloadImage(image);
                GenTextureMipmaps(&texture);
                SetTextureFilter(texture,TEXTURE_FILTER_TRILINEAR);
            }
            auto& mapTexture=surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture;
            const auto old=mapTexture;
            mapTexture=texture;
            object(signBoard,Plain,v3(center+face,height(center)+elevation-.15f),
                   {width,heightMeters,1},WHITE,std::atan2(face.x,face.z));
            mapTexture=old;
        };
        label(stationName,"Н О В О К У З Н Е Ц К",{-1144.495f,2028.925f},
              unit(Point{.56f,-.83f})*15.95f,16.53f,19,1.66f,{123,43,33,255});
        label(theatreName,"Д Р А М А Т И Ч Е С К И Й   Т Е А Т Р",{-930.21f,857.875f},
              {-45.15f,0},14.6f,30,1.75f,{105,70,36,255});
    }
    Texture2D stopSign(const Stop& stop,Font font) {
        if(auto sign=stopSigns.find(stop.name);sign!=stopSigns.end())return sign->second;
        auto board=GenImageColor(512,96,{37,71,94,255});
        ImageDrawRectangle(&board,0,85,512,11,{129,158,168,255});
        const auto textWidth=MeasureTextEx(font,stop.name.c_str(),42,0).x;
        const float size=std::min(42.0f,42.0f*460/std::max(textWidth,1.0f));
        ImageDrawTextEx(&board,font,stop.name.c_str(),{18,22},size,0,{233,238,231,255});
        auto stopTexture=LoadTextureFromImage(board);
        UnloadImage(board);
        GenTextureMipmaps(&stopTexture);
        SetTextureFilter(stopTexture,TEXTURE_FILTER_TRILINEAR);
        stopSigns.emplace(stop.name,stopTexture);
        return stopTexture;
    }
    Texture2D placeSign(const StreetSign& place,Font font) {
        const auto key=std::to_string(place.theme)+place.name;
        if(auto sign=placeSigns.find(key);sign!=placeSigns.end())return sign->second;
        if(placeSigns.size()>=180) {
            for(const auto& [label,texture]:placeSigns)UnloadTexture(texture);
            placeSigns.clear();
        }
        constexpr std::array<Color,5> panels{{{38,59,70,255},{134,52,48,255},{46,90,109,255},{58,83,68,255},{30,65,112,255}}};
        constexpr std::array<Color,5> edges{{{136,180,185,255},{241,172,111,255},{161,211,217,255},{196,199,139,255},{213,222,235,255}}};
        const auto theme=std::min<std::size_t>(place.theme,panels.size()-1);
        auto board=GenImageColor(480,104,panels[theme]);
        ImageDrawRectangle(&board,0,0,480,5,edges[theme]);
        ImageDrawRectangle(&board,0,97,480,7,edges[theme]);
        const auto* name=place.name.c_str();
        const auto textWidth=MeasureTextEx(font,name,59,1).x;
        const float size=std::min(59.f,59.f*448.f/std::max(textWidth,1.0f));
        const float width=MeasureTextEx(font,name,size,1).x;
        ImageDrawTextEx(&board,font,name,{(480-width)*.5f,(104-size)*.48f},size,1,{251,244,218,255});
        auto texture=LoadTextureFromImage(board);
        UnloadImage(board);
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture,TEXTURE_FILTER_TRILINEAR);
        placeSigns.emplace(key,texture);
        return texture;
    }
    void streetSigns(Point player,Font font) {
        constexpr float range=155.f;
        const Point eye{camera.position.x,camera.position.z};
        auto& texture=surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture;
        const auto original=texture;
        for(int x=tile(player.x-range);x<=tile(player.x+range);++x)
            for(int z=tile(player.z-range);z<=tile(player.z+range);++z) {
                const auto cell=index.find(tileKey(x,z));
                if(cell==index.end())continue;
                for(const auto* sign:cell->second.signs) {
                    if(length(sign->point-player)>(sign->theme==4?85.f:range))continue;
                    const float floor=height(sign->point);
                    const Point forward{std::sin(sign->yaw),std::cos(sign->yaw)};
                    const bool front=dot(eye-sign->point,forward)>0.f;
                    if(sign->mounted&&!front)continue;
                    const float yaw=sign->yaw+(front?0.f:pi);
                    texture=original;
                    const float signHeight=sign->theme==4?.47f:std::clamp(sign->width*.22f,.62f,1.08f);
                    if(!sign->mounted) {
                        block(v3(sign->point,floor+sign->height*.5f),{.13f,sign->height,.13f},{77,82,85,255});
                        block(v3(sign->point,floor+sign->height),{sign->width,signHeight,.07f},{56,66,69,255},Plain,yaw);
                    }
                    texture=placeSign(*sign,font);
                    object(signBoard,Plain,v3(sign->point+forward*(front?.04f:-.04f),floor+sign->height),
                           {sign->width,signHeight,1},WHITE,yaw);
                }
            }
        texture=original;
    }
    void pedestrian(Point point,float yaw,int style,float step,float lift=0.f,float tilt=0.f,bool officer=false,StreetActivity activity=StreetActivity::Walk) {
        static constexpr Color outfits[]={{62,90,121,255},{127,69,55,255},{74,98,72,255},
            {163,131,62,255},{109,76,121,255},{164,167,174,255},{118,142,147,255},{146,84,108,255}};
        const bool seated=activity==StreetActivity::Sit;
        const bool dance=activity==StreetActivity::Dance;
        const bool breaker=activity==StreetActivity::Breakdance;
        const float routine=std::fmod(frameTime+float(unsigned(style)%29)*.41f,8.f);
        const float floorMove=breaker?std::clamp(std::min(routine-1.6f,6.8f-routine)*2.f,0.f,1.f):0.f;
        const float spin=breaker?std::clamp(routine-2.1f,0.f,4.2f)*5.5f:0.f;
        const float freeze=breaker?std::clamp(std::min(routine-5.0f,6.25f-routine)*3.f,0.f,1.f):0.f;
        const bool leaning=activity==StreetActivity::Lean;
        const float beat=frameTime*(style%2==0?5.4f:7.3f)+style;
        const float stride=(dance||breaker)?(.66f+floorMove*.28f)*std::sin(beat):std::sin(step);
        if(leaning)tilt-=.14f;
        const float scale=.93f+random(style+128)*.13f;
        const float floor=height(point)+.095f+lift-(seated?.46f:0.f)+(dance?.075f*std::abs(std::sin(beat)):0.f);
        const float idle=std::sin(frameTime*1.3f+style)*.026f+(dance?.32f*std::sin(beat*.5f):0.f);
        groundShadow(point,floor,.74f,1.08f,yaw,.86f);
        finish(Plain);
        const float walkingLean=libraryShader?stride*.042f:0.f;
        const auto bodyPose=MatrixMultiply(MatrixRotateX(tilt+walkingLean+floorMove*1.35f),
                                           MatrixRotateZ(freeze*.73f));
        const auto rotation=MatrixMultiply(bodyPose,MatrixRotateY(yaw+idle+spin));
        const auto translation=MatrixTranslate(point.x,floor+.018f*std::abs(stride),point.z);
        const auto transform=MatrixMultiply(MatrixMultiply(MatrixScale(scale,scale,scale),rotation),translation);
        const Vector2 gait{officer?-1.f:float(style%10+1),stride},rest{};
        SetShaderValue(shader,gaitUniform,&gait,SHADER_UNIFORM_VEC2);
        const float seat=seated?1.f:0.f;
        SetShaderValue(shader,seatUniform,&seat,SHADER_UNIFORM_FLOAT);
        auto& material=surface[Plain];
        const auto opaqueShader=material.shader;
        material.shader=shader;
        if(libraryShader)rlDisableDepthMask();
        passengers.draw(style,material,transform);
        if(libraryShader)rlEnableDepthMask();
        material.shader=opaqueShader;
        SetShaderValue(shader,gaitUniform,&rest,SHADER_UNIFORM_VEC2);
        const float standing=0.f;
        SetShaderValue(shader,seatUniform,&standing,SHADER_UNIFORM_FLOAT);
        if(!officer) {
            const Color coat=outfits[(unsigned(style)/10)%std::size(outfits)];
            const auto clothing=[&](float y,Vector3 size,Color tint) {
                const auto center=Vector3Transform({0.f,y,0},transform);
                object(roundCube,Plain,center,Vector3Scale(size,scale),tint,yaw+idle+spin,bodyPose);
            };
            if(winter) {
                clothing(1.235f,{.405f,.53f,.273f},coat);
                clothing(1.49f,{.28f,.105f,.236f},{147,96,76,255});
                clothing(1.759f,{.238f,.17f,.245f},coat);
            } else if(style%3!=0) {
                clothing(1.17f,{.375f,.32f,.242f},coat);
            }
            if(style%37==0)clothing(1.87f,{.31f,.19f,.32f},{207,155,47,255});
            const auto accessory=[&](Vector3 local,Vector3 size,Color tint) {
                block(Vector3Transform(local,transform),size,tint,Plain,yaw+idle);
            };
            if(activity==StreetActivity::Carry) {
                accessory({.27f,.64f,.11f+stride*.065f},{.19f,.28f,.16f},{153,118,74,255});
            } else if(activity==StreetActivity::Phone) {
                accessory({.18f,1.23f,.25f},{.074f,.13f,.018f},{61,94,121,255});
            } else if(activity==StreetActivity::Smoke) {
                accessory({.105f,1.58f,.113f},{.06f,.012f,.018f},{204,201,187,255});
            } else if(activity==StreetActivity::Photo) {
                accessory({.09f,1.51f,.28f},{.16f,.083f,.073f},{42,44,46,255});
            } else if(activity==StreetActivity::Umbrella) {
                accessory({.25f,1.57f,.17f},{.022f,.69f,.022f},{55,54,59,255});
                object(roundCube,Plain,Vector3Transform({.25f,1.95f,.17f},transform),
                       {.68f,.13f,.64f},coat,yaw+idle);
            } else if(activity==StreetActivity::Talk) {
                accessory({.30f,1.14f+.065f*std::sin(beat),.13f},{.095f,.125f,.096f},{189,145,111,255});
            }
        }
    }
    void dog(Point p,float yaw,float step,unsigned style) {
        const Point forward{std::sin(yaw),std::cos(yaw)},side=rightOf(forward);
        const float floor=height(p);
        const auto place=[&](float x,float y,float z){return v3(p+side*x+forward*z,floor+y);};
        const Color fur=style%2?Color{153,114,79,255}:Color{97,88,83,255};
        object(roundCube,Plain,place(0,.37f,0),{.27f,.24f,.56f},fur,yaw);
        object(roundCube,Plain,place(0,.49f,.31f),{.22f,.22f,.25f},fur,yaw);
        block(place(0,.43f,.445f),{.11f,.095f,.13f},{59,48,44,255},Plain,yaw);
        for(float x:{-.095f,.095f})for(float z:{-.20f,.20f})
            block(place(x,.17f,z+std::sin(step*1.7f)*std::copysign(.075f,x*z)),{.058f,.30f,.065f},fur,Plain,yaw);
        object(cube,Plain,place(0,.49f,-.35f),{.05f,.06f,.25f},fur,yaw+std::sin(step)*.45f,MatrixRotateX(.56f));
    }
    static std::array<Mesh,3> makeElectricMesh(bool tram) {
        std::array<Geometry,3> model;
        const float half=tram?7.55f:5.95f,w=tram?1.26f:1.28f;
        const Color paint=tram?Color{153,51,46,255}:Color{61,107,153,255};
        constexpr Color cream{213,211,198,255},rim{36,45,49,255},glass{92,126,150,255};
        box(model[0],{0,1.79f,0},{w*1.98f,2.52f,half*1.99f},cream);
        box(model[0],{0,.92f,0},{w*2.02f,.71f,half*1.98f},paint);
        box(model[0],{0,3.06f,0},{w*1.8f,.21f,half*1.88f},cream);
        for(float x:{-w,w}) {
            for(int i=0;i<7;++i) {
                const float z=(i-3)*half*.265f;
                const bool doors=x==w&&(i==1||i==4||i==6);
                box(model[0],{x,doors?1.67f:2.07f,z},{.036f,doors?1.82f:.77f,half*(doors?.19f:.21f)},rim);
                box(model[1],{x*1.017f,2.11f,z},{.025f,.61f,half*(doors?.16f:.18f)},glass);
            }
            for(float z:{-half*.62f,half*.62f}) {
                const auto color=tram?Color{86,84,86,255}:Color{28,30,31,255};
                ellipsoid(model[0],{x*.8f,.36f,z},{.165f,.355f,.355f},color,8,6);
                if(tram)ellipsoid(model[0],{x*.8f,.36f,z-.72f},{.15f,.345f,.345f},color,8,6);
            }
        }
        for(float sign:{-1.f,1.f}) {
            box(model[1],{0,2.15f,half*sign},{w*1.6f,.87f,.035f},glass);
            box(model[0],{0,2.69f,half*sign},{.86f,.22f,.054f},rim);
            for(float x:{-.77f,.77f})
                box(model[2],{x,1.04f,(half+.035f)*sign},{.23f,.16f,.076f},
                    sign>0.f?Color{244,227,180,255}:Color{193,54,46,255});
        }
        const float wire=contactWireHeight-(tram?.12f:0.f);
        if(tram) {
            metalSpan(model[0],{0,3.14f,-1.7f},{0,4.35f,.48f},.036f,rim);
            metalSpan(model[0],{0,4.35f,.48f},{0,wire,-.89f},.036f,rim);
            metalSpan(model[0],{-.74f,wire,-.89f},{.74f,wire,-.89f},.036f,rim);
        } else for(float x:{-.28f,.28f})
            metalSpan(model[0],{x,3.16f,.14f},{x,wire,-4.65f},.036f,rim);
        return {model[0].upload(),model[1].upload(),model[2].upload()};
    }
    void electricVehicle(const ElectricVehicle& car,bool close) {
        const auto& body=car.body;
        const bool tram=car.tram();
        const float floor=drivingY(body.position)+(tram?.12f:0.f);
        if(close)groundShadow(body.position,floor,body.halfWidth*2.7f,body.halfLength*2.13f,body.yaw,.9f);
        const auto origin=v3(body.position,floor);
        const auto& [shell,windows,lamps]=electricMeshes[tram];
        object(shell,Plain,origin,{1,1,1},WHITE,body.yaw);
        object(windows,Glass,origin,{1,1,1},WHITE,body.yaw);
        object(lamps,phase==DayPhase::Day?Plain:Luminous,origin,{1,1,1},WHITE,body.yaw);
    }
    void parkedTraffic(Point player) {
        for(int x=tile(player.x-168.f);x<=tile(player.x+168.f);++x)
            for(int z=tile(player.z-168.f);z<=tile(player.z+168.f);++z) {
                const auto cell=index.find(tileKey(x,z));
                if(cell==index.end())continue;
                for(const auto slot:cell->second.parking)parkedVehicle(parking[slot],player);
            }
    }
    void parkedVehicle(const ParkingSpace& slot,Point player) {
        if(length(slot.center-player)>168.f)return;
        const auto signature=seed(slot.center);
        if(slot.index!=0&&signature%5==1)return;
        const float clock=std::fmod(frameTime+signature%120,126.f);
        const Point heading{std::sin(slot.yaw),std::cos(slot.yaw)};
        const auto aisle=slot.center-heading*5.2f;
        Vehicle car;
        car.model=int(signature%26);
        car.kind=trafficModels()[std::size_t(car.model)].kind;
        car.paint=shift(Color{128,153,158,255},.76f+random(signature)*.57f);
        if(signature%4==0)car.paint={134,77,65,255};
        car.yaw=slot.yaw;
        car.position=slot.center;
        if(slot.index==0) {
            if(clock>=53.f&&clock<59.f) {
                const float u=std::clamp((clock-53.f)/6.f,0.f,1.f);
                car.position=slot.center+(aisle-slot.center)*(u*u*(3.f-2.f*u));
                car.braking=u>.65f;
            } else if(clock>=59.f&&clock<63.f) {
                car.position=aisle;
            } else if(clock>=63.f&&clock<69.f) {
                const float u=std::clamp((clock-63.f)/6.f,0.f,1.f);
                car.position=aisle+(slot.center-aisle)*(u*u*(3.f-2.f*u));
                car.braking=u>.65f;
            }
            if((clock>48.f&&clock<53.f)||(clock>69.f&&clock<74.f)) {
                const bool leaving=clock>69.f;
                const float time=leaving?clock-69.f:53.f-clock;
                const auto beside=slot.center+rightOf(heading)*1.1f;
                const auto path=heading*(-time*.89f);
                pedestrian(beside+path,slot.yaw+(leaving?pi:0.f),int(signature%1000),time*5.f);
            }
        }
        vehicle(car,false,length(car.position-player)<85.f);
    }
    void policeOfficer(const PoliceOfficer& officer) {
        constexpr int style=2;
        const auto p=officer.position;
        const auto front=Point{std::sin(officer.yaw),std::cos(officer.yaw)};
        const float floor=height(p)+.095f;
        const float scale=.96f+random(style+128)*.09f;
        pedestrian(p,officer.yaw,style,officer.step,0.f,0.f,true);
        object(roundCube,Plain,v3(p,floor+1.73f*scale),{.237f,.099f,.254f},{37,52,70,255},officer.yaw);
        block(v3(p+front*.076f,floor+1.70f*scale),{.207f,.027f,.244f},{23,30,40,255},Plain,officer.yaw);
        if(officer.writing) {
            const auto pad=p+front*.26f-rightOf(front)*.095f;
            object(cube,Plain,v3(pad,floor+1.14f),{.205f,.031f,.271f},{235,226,194,255},officer.yaw,MatrixRotateX(-.37f));
        }
    }
    void canopy(const Trip& trip,const Stop& s,const Traffic& traffic,Font font) {
        Point forward{std::sin(trip.route.heading(s.at)),std::cos(trip.route.heading(s.at))};
        Point r=rightOf(forward);
        const Point platform=s.shelter(forward);
        const float base=height(platform);
        const float yaw=std::atan2(forward.x,forward.z);
        auto p=[&](float x,float y,float z){return v3(platform+r*x+forward*z,base+y);};
        auto part=[&](float x,float y,float z,Vector3 size,Color c,Surface m=Plain){block(p(x,y,z),size,c,m,yaw);};
        const Color steel{57,71,77,255}, glass{144,174,183,255};
        float roadEdge=4.7f,nearest=6;
        const auto cell=index.find(tileKey(tile(s.road.x),tile(s.road.z)));
        if(cell!=index.end()) {
            const auto& roads=cell->second.roads.empty()?cell->second.baseRoads:cell->second.roads;
            for(const auto* road:roads){
                if(road->kind<1||road->kind>5)continue;
                const float distance=distanceToRoad(s.road,*road);
                if(distance>=nearest)continue;
                nearest=distance;
                roadEdge=roadW[road->kind]*.5f;
            }
        }
        const float gap=length(platform-s.road);
        const float apron=std::max(2.85f,gap+1.43f-roadEdge);
        part(1.43f-apron*.5f,-.151f,0,{apron,.484f,10.8f},{223,222,215,255},Concrete);
        part(1.49f-apron,.095f,0,{.13f,.043f,10.8f},{193,185,163,255});
        for(int i=0;i<18;i++)part(1.78f-apron,.098f,i*.56f-4.8f,{.29f,.024f,.545f},{209,165,73,255});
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
        for(int i=0;i<4;i++)part(.4f+i*.145f,.49f,-.7f,{.13f,.068f,2.65f},{148,100,61,255});
        for(float end:{-1.82f,.42f})part(.62f,.27f,end,{.34f,.45f,.069f},steel);
        part(.87f,1.53f,1.84f,{.09f,1.3f,.93f},{231,231,211,255});
        part(.81f,2.01f,1.84f,{.06f,.21f,.85f},{42,82,117,255});
        for(int i=0;i<10;i++)part(.81f,1.81f-i*.082f,1.84f,{.06f,.023f,.75f},steel);
        part(-1.07f,1.56f,3.85f,{.09f,3.12f,.09f},steel);
        part(-1.05f,2.91f,3.85f,{.13f,.45f,.40f},{25,95,147,255});
        part(-1.12f,2.91f,3.85f,{.04f,.25f,.235f},{238,241,232,255});
        const auto original=surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture;
        surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture=stopSign(s,font);
        object(signBoard,Plain,p(-.82f,2.71f,0),{3.9f,.61f,1},WHITE,yaw+pi*.5f);
        surface[Plain].maps[MATERIAL_MAP_DIFFUSE].texture=original;
        const auto crowd=seed(s.road);
        if(length(s.road-trip.position)<86.f) {
            const Point dancer=platform+r*1.52f-forward*3.25f;
            if((crowd%4==0||&s==&trip.route.stops.front())&&!traffic.onCarriageway(dancer)) {
                pedestrian(dancer,yaw-.7f,int(crowd%1000),0.f,0.f,0.f,false,
                           crowd%8==0||&s==&trip.route.stops.front()?StreetActivity::Breakdance:StreetActivity::Dance);
                const Point friendSpot=dancer-forward*1.3f+r*.22f;
                if(crowd%2==0&&!traffic.onCarriageway(friendSpot))
                    pedestrian(friendSpot,yaw,int((crowd+93)%1000),0.f,0.f,0.f,false,
                               crowd%8==0?StreetActivity::Dance:StreetActivity::Photo);
            }
            const Point visitor=platform+r*1.43f+forward*3.2f;
            if(crowd%3==0&&!traffic.onCarriageway(visitor))
                pedestrian(visitor,yaw+.9f,int((crowd+31)%1000),0.f,0.f,0.f,false,
                           crowd%2==0?StreetActivity::Talk:StreetActivity::Phone);
        }
        if(&s!=&trip.stop()||length(s.road-trip.position)>=105.f)return;
        if(!trip.exchanging&&!trip.ready) {
            if(trip.queued()>2)pedestrian(platform+r*.61f-forward*.74f,yaw-pi*.5f,
                                         trip.index*17+42,0.f,.10f,0.f,false,StreetActivity::Sit);
            if(trip.queued()>4)pedestrian(platform+r*.74f+forward*.47f,yaw-pi*.5f,
                                         trip.index*13+62,0.f,.08f,0.f,false,StreetActivity::Lean);
        }
        if(!trip.exchanging&&!trip.ready)
            for(int i=(trip.queued()>4?2:trip.queued()>2?1:0);i<trip.queued();++i) {
                const bool walking=trip.approachRemaining(i)>0.f;
                pedestrian(traffic.stopFootway(trip,trip.waitingRider(i)),yaw+(walking?(i%2==0?pi:0.f):1.57f),
                           i+trip.index*11,walking?frameTime*9.f:0.f);
            }
        for(float side:{-1.f,1.f})for(float along:{-3.8f,3.8f}){
            Point q=s.road+r*1.75f+forward*along+r*side*1.65f;
            block(v3(q,drivingY(q)+.01f),{.10f,.022f,1.18f},{203,230,102,255},Plain,yaw);
        }
    }

    void walkingRiders(const Trip& trip) {
        for(const auto& rider:trip.riders) {
            const float age=trip.elapsed-rider.start;
            Point from,to;
            float fraction=0, lift=0;
            if(rider.leaving) {
                if(age<0)continue;
                if(age<.75f) {
                    from=rider.inside;to=rider.door;
                    fraction=age/.75f;lift=.47f*(1.f-fraction*.48f);
                } else {
                    const float walkTime=length(rider.shelter-rider.door)/1.8f;
                    if(age<.75f+walkTime) {
                        from=rider.door;to=rider.shelter;fraction=(age-.75f)/std::max(.1f,walkTime);
                        lift=.24f*(1.f-fraction);
                    } else {
                        from=rider.shelter;to=rider.street;
                        fraction=std::clamp((age-.75f-walkTime)*1.5f/std::max(.1f,length(to-from)),0.f,1.f);
                    }
                }
            } else {
                const float walkTime=rider.duration-.65f;
                if(age<walkTime) {
                    const float first=length(rider.shelter-rider.platform);
                    const float total=first+length(rider.platform-rider.door);
                    const float travel=std::clamp(age/walkTime,0.f,1.f)*total;
                    if(travel<first) {
                        from=rider.shelter;to=rider.platform;fraction=travel/first;
                    } else {
                        from=rider.platform;to=rider.door;fraction=(travel-first)/std::max(.01f,total-first);
                    }
                } else {
                    from=rider.door;to=rider.inside;fraction=std::clamp((age-walkTime)/.65f,0.f,1.f);
                    lift=.47f*fraction;
                }
            }
            const auto direction=to-from;
            const float stride=age>0&&fraction<1?age*(rider.leaving?7.3f:7.8f):0.f;
            pedestrian(from+direction*fraction,std::atan2(direction.x,direction.z),rider.style,stride,lift);
        }
    }
    void signal(const Crossing& crossing,float time) {
        if(!crossing.controlled)return;
        const auto across=rightOf(crossing.along);
        const float yaw=std::atan2(crossing.along.x,crossing.along.z);
        const bool red=crossing.red(time),walk=crossing.walk(time);
        for(float side:{-1.f,1.f}) {
            const auto pole=crossing.center+across*(crossing.halfWidth+.68f)*side+crossing.along*crossing.stopOffset*side;
            const float floor=height(pole);
            constexpr Color dark{42,48,50,255};
            block(v3(pole,floor+1.86f),{.10f,3.72f,.10f},{111,116,117,255},Plain,yaw);
            block(v3(pole,floor+3.46f),{.34f,.78f,.21f},dark,Plain,yaw);
            const auto face=pole+crossing.along*.121f*side;
            block(v3(face,floor+3.72f),{.19f,.17f,.035f},red?Color{252,49,35,255}:Color{82,38,33,255},Plain,yaw);
            block(v3(face,floor+3.48f),{.19f,.17f,.035f},{100,77,32,255},Plain,yaw);
            block(v3(face,floor+3.24f),{.19f,.17f,.035f},red?Color{36,69,51,255}:Color{62,248,134,255},Plain,yaw);
            if(!crossing.pedestrian)continue;
            const auto pedestrianFace=pole+across*(-.12f*side);
            block(v3(pole,floor+2.25f),{.22f,.43f,.27f},dark,Plain,yaw);
            block(v3(pedestrianFace,floor+2.35f),{.033f,.13f,.16f},walk?Color{80,39,34,255}:Color{255,54,38,255},Plain,yaw);
            block(v3(pedestrianFace,floor+2.15f),{.033f,.13f,.16f},walk?Color{65,255,124,255}:Color{35,70,53,255},Plain,yaw);
        }
    }
    void busSegment(const Trip& trip,Point position,float yaw,float floor,float slope,float length,
                    std::span<const float> axles,Mesh skirt,bool cab,bool tail,bool preview) {
        const Point f{std::sin(yaw),std::cos(yaw)},r=rightOf(f);
        const float nose=length*.5f,half=trip.bus.width*.5f,h=trip.bus.height;
        const Color paint=shift(trip.bus.paint,1-.285f*trip.damage),roof=trip.bus.roof,accent=trip.bus.accent;
        const Color frame{39,48,54,255},glass{156,174,191,255};
        const Surface metal=paint.b>paint.r+30?PaintBlue:PaintIvory;
        const bool van=cab&&trip.bus.body==BusBody::Minibus;
        const float pitch=std::atan(slope);
        const float sine=std::sin(pitch),cosine=std::cos(pitch);
        const float sideCos=std::cos(trip.roll),sideSin=std::sin(trip.roll);
        const float lift=half*std::abs(sideSin)+std::max(0.f,-sideCos)*(h+.20f);
        const auto tilt=MatrixMultiply(MatrixRotateZ(-trip.roll),MatrixRotateX(-pitch));
        auto transform=[&](float x,float y,float z) {
            const float across=x*sideCos-y*sideSin;
            const float high=y*sideCos+x*sideSin;
            return v3(position+r*across+f*(z*cosine-high*sine),floor+lift+high*cosine+z*sine);
        };
        const auto& dents=cab?trip.dents:trip.tailDents;
        auto at=[&](float x,float height,float z) {
            const float side=std::abs(x)/half, end=std::abs(z)/nose;
            if(side>.78f) {
                const float damage=dents[x>0?1:0];
                x-=std::copysign(damage*(.12f+.07f*std::cos(z*2.4f+height*4.f)),x);
            }
            if(end>.87f) {
                const float damage=dents[z>0?2:3];
                z-=std::copysign(damage*(.25f+.09f*std::sin(x*4.2f+height*2.8f)),z);
            }
            return transform(x,height,z);
        };
        auto part=[&](float x,float height,float z,Vector3 size,Color color,Surface mat=Plain,float rotation=0) {
            object(cube,mat,at(x,height,z),size,color,yaw,MatrixMultiply(MatrixRotateY(rotation),tilt));
        };
        auto round=[&](float y,float z,float w,float height,float depth,Color color,Surface mat) {
            object(roundCube,mat,at(0,y,z),{w,height,depth},color,yaw,tilt);
        };
        auto wallBand=[&](float y,float width,float height,float depth,Color color,Surface mat) {
            const float opening=frontDoorWidth(length)*.5f;
            float last=-depth*.5f;
            for(int bay=0;bay<doorBayCount(length);++bay) {
                if(!doorBay(length,cab,tail,bay))continue;
                const float door=doorBayCenter(length,bay);
                const float left=door-opening,right=door+opening;
                if(left>last)part(0,y,(last+left)*.5f,{width,height,left-last},color,mat);
                part(-width*.33f,y,door,{width*.34f,height,opening*2.f},color,mat);
                last=right;
            }
            const float front=depth*.5f-(van&&y>h*.64f?.71f:0.f);
            if(front>last)part(0,y,(front+last)*.5f,{width,height,front-last},color,mat);
        };
        const Vector2 extents{half,nose},rigid{};
        const Vector4 crush{dents[1],dents[0],dents[2],dents[3]};
        SetShaderValue(shader,extentUniform,&extents,SHADER_UNIFORM_VEC2);
        SetShaderValue(shader,dentUniform,&crush,SHADER_UNIFORM_VEC4);
        object(skirt,metal,at(0,0,0),{1.f,1.f,1.f},paint,yaw,tilt);
        SetShaderValue(shader,extentUniform,&rigid,SHADER_UNIFORM_VEC2);
        wallBand(.74f,trip.bus.width-.65f,.59f,length-.14f,frame,Plain);
        wallBand(h*.548f,trip.bus.width-.095f,.27f,length-.11f,accent,PaintIvory);
        wallBand(h*.751f,trip.bus.width-.11f,h*.39f,length-.13f,frame,PaintIvory);
        round(h*.966f,van?-.36f:0.f,trip.bus.width-.071f,.235f,length-(van?.86f:.14f),roof,PaintIvory);
        round(h+.099f,-length*.10f,trip.bus.width*.61f,.21f,length*.39f,roof,PaintIvory);
        for(float z:{-1.f,1.f}){
            part(0,h+.143f,length*.33f*z,{1.04f,.092f,.74f},frame);
            part(0,h+.189f,length*.33f*z,{.96f,.077f,.68f},roof,PaintIvory);
        }
        for(int i=0;i<6;i++)part(0,h+.209f,-length*.19f+i*.145f,{1.14f,.011f,.027f},frame);
        if(van) {
            round(.83f,nose-.31f,trip.bus.width-.15f,.63f,.73f,paint,metal);
            round(.53f,nose-.012f,trip.bus.width-.11f,.18f,.18f,frame,Plain);
            part(0,.84f,nose+.087f,{1.14f,.22f,.054f},frame);
            part(0,.82f,nose+.118f,{.52f,.12f,.023f},{213,222,215,255});
            object(roundCube,Glass,at(0,h*.685f,nose-.48f),{trip.bus.width*.85f,h*.39f,.08f},
                   glass,yaw,MatrixMultiply(MatrixRotateX(-.37f),tilt));
        }
        if(cab&&!van) {
            const bool classic=trip.bus.body!=BusBody::Standard;
            const bool paz=trip.bus.body==BusBody::PazClassic;
            constexpr float bumperBase=.435f;
            const float faceTop=h*.974f;
            round((faceTop+bumperBase)*.5f,nose-.151f,trip.bus.width-.032f,
                  faceTop-bumperBase,.145f,paint,metal);
            if(classic) {
                for(float side:{-1.f,1.f}) {
                    part(side*half*.43f,h*.74f,nose-.066f,{half*.82f,h*.288f,.052f},glass,Glass);
                    part(side*half*.43f,h*.656f,nose-.028f,{half*.66f,.023f,.036f},frame);
                }
                part(0,h*.737f,nose-.035f,{paz?.107f:.061f,h*.295f,.047f},paint,metal);
                part(0,h*.522f,nose+.064f,{trip.bus.width-.15f,.155f,.045f},accent,metal);
            } else part(0,h*.75f,nose-.052f,{trip.bus.width*.852f,h*.336f,.045f},glass,Glass);
            part(0,h*.904f,nose-.018f,{1.85f,.23f,.037f},{39,46,48,255});
            round(.53f,nose-.02f,trip.bus.width-.13f,.19f,.113f,frame,PaintIvory);
            part(0,.927f,nose-.014f,{trip.bus.width-.12f,.46f,.13f},paint,metal);
            part(0,.923f,nose+.075f,{.42f,.11f,.039f},{215,217,197,255});
            if(classic) {
                part(0,paz?1.27f:1.04f,nose+.081f,{paz?1.21f:1.58f,paz?.42f:.27f,.048f},frame);
                for(int line=0;line<(paz?5:3);++line)
                    part(0,(paz?1.14f:.99f)+line*.066f,nose+.112f,
                         {paz?1.12f:1.48f,.022f,.027f},{103,110,112,255});
                part(0,.579f,nose+.112f,{trip.bus.width-.19f,paz?.183f:.13f,.099f},frame);
                if(paz) {
                    part(0,h*.907f,nose+.014f,{2.02f,.27f,.073f},accent,metal);
                    part(0,h*.911f,nose+.055f,{.76f,.22f,.025f},{39,46,48,255});
                }
            }

        }
        if(tail) {
            // The skirt has open ends. One solid rear panel closes the seams
            // between the bumper, engine cover, window frame and roof.
            constexpr float rearBottom=.435f;
            const float rearTop=h*.974f;
            round((rearTop+rearBottom)*.5f,-nose+.151f,trip.bus.width-.032f,
                  rearTop-rearBottom,.145f,paint,metal);
            part(0,h*.747f,-nose+.042f,{trip.bus.width*.819f,h*.28f,.047f},glass,Glass);
            round(.53f,-nose+.022f,trip.bus.width-.14f,.221f,.12f,frame,PaintIvory);
            part(0,1.02f,-nose+.018f,{trip.bus.width-.155f,.66f,.13f},paint,metal);
            part(0,1.261f,-nose-.056f,{.426f,.13f,.022f},{205,209,187,255});
            part(0,h*.883f,-nose-.01f,{.75f,.252f,.018f},{35,38,38,255});
            // Surface details sit against the solid painted engine cover.
            for(int i=0;i<4;i++)part(0,.81f+.046f*i,-nose-.048f,
                {1.03f,.012f,.008f},shift(paint,.62f),metal);
            part(0,1.13f,-nose-.048f,{1.55f,.014f,.008f},shift(paint,.74f),metal);
            part(0,h*.624f,-nose+.009f,{1.98f,.049f,.052f},frame);
            for(float side:{-1.f,1.f}){
                part(side*.83f,h*.77f,-nose+.01f,{.025f,.74f,.042f},frame);
                part(side*.752f,1.239f,-nose-.07f,{.11f,.039f,.025f},frame);
                part(side*.88f,.58f,-nose-.06f,{.202f,.076f,.027f},{210,40,31,255});
                part(side*1.02f,h*.945f,-nose-.034f,{.131f,.074f,.039f},{229,67,40,255});
            }
        }
        for(const float side:{-1.f,1.f}) {
            if(cab) {
                const bool lit=trip.headlights;
                const auto lens=lit?Color{255,242,201,255}:Color{175,185,185,255};
                if(trip.bus.body==BusBody::PazClassic) {
                    const auto lamp=at(side*(half-.25f),1.17f,nose+.086f);
                    object(roundCube,lit?Luminous:Plain,lamp,{.248f,.248f,.066f},lens,yaw,tilt);
                    part(side*(half-.11f),1.45f,nose+.037f,{.104f,.084f,.057f},{221,142,54,255});
                } else if(trip.bus.body==BusBody::LiazClassic) {
                    for(float pair:{.26f,.49f})part(side*(half-pair),.984f,nose+.083f,{.19f,.142f,.064f},
                                                  lens,lit?Luminous:Plain);
                } else part(side*(half-.218f),.964f,nose+.01f,{.37f,.169f,.089f},lens,lit?Luminous:Plain);
                part(side*(half+.08f),h*.839f,nose-.468f,{.23f,.067f,.105f},frame);
                part(side*(half+.218f),h*.80f,nose-.45f,{.164f,.335f,.155f},frame);
                part(side*(half+.219f),h*.799f,nose-.35f,{.137f,.281f,.039f},{167,177,183,255},Glass);
            }
            if(tail) {
                part(side*(half-.224f),.913f,-nose-.059f,{.219f,.246f,.071f},trip.speed<.5f?Color{246,51,42,255}:Color{167,58,50,255});
                part(side*(half-.223f),1.087f,-nose-.056f,{.173f,.065f,.071f},{171,114,52,255});
            }
            const int bays=doorBayCount(length);
            const float spacing=(length-.58f)/bays;
            for(int i=0;i<bays;i++) {
                const float z=-nose+.29f+(i+.5f)*spacing;
                const bool door=side>0&&doorBay(length,cab,tail,i);
                if(van&&i==bays-1)continue;
                if(!door) {
                    part(side*(half-.019f),h*.745f,z,{.043f,h*.313f,spacing-.132f},glass,Glass);
                    part(side*(half+.007f),h*.81f,z,{.014f,.039f,spacing-.228f},frame);
                } else {
                    part(half*.56f,.40f,z,{half*.89f,.13f,frontDoorWidth(length)},frame);
                    for(float edge:{-1.f,1.f})part(half-.018f,h*.547f,z+edge*frontDoorWidth(length)*.50f,
                                                   {.11f,h*.803f,.059f},frame);
                    for(float wing:{-1.f,1.f}) {
                        const float angle=wing*trip.doorAnimation*1.49f;
                        const float w=(spacing-.15f)*.49f;
                        const float leaf=z+wing*w-wing*std::cos(angle)*w*.5f,x=half+std::abs(std::sin(angle))*w*.50f;
                        part(x,h*.646f,leaf,{.063f,h*.367f,w},glass,Glass,-angle);
                        part(x,h*.305f,leaf,{.064f,h*.31f,w},paint,metal,-angle);
                        part(x+.032f,h*.40f,leaf,{.029f,.065f,w},accent,Plain,-angle);
                    }
                }
            }
            for(std::size_t i=0;i<axles.size();i++) {
                const bool steer=cab&&i+1==axles.size();
                const float turn=steer?trip.steering:0;
                const float x=side*(half-(steer?.39f:.177f));
                object(wheel,Plain,at(x,.460f,axles[i]),{1,1,1},WHITE,yaw,MatrixMultiply(MatrixMultiply(MatrixRotateX(cachedTire*side),MatrixRotateY(turn)),tilt));
            }
        }
        static constexpr const char* digits[]{
            "111101101101111","010110010010111","111001111100111","111001111001111","101101111001001",
            "111100111001111","111100111101111","111001010010010","111101111101111","111101111001111"};
        auto display=[&](float z,float height) {
            const Color amber{251,183,66,255};
            const auto count=trip.route.number.size();
            for(std::size_t i=0;i<count;i++) {
                const char symbol=trip.route.number[i];
                const int digit=symbol-'0';
                const char* pixels=symbol=='*'?"000101010101000":digit>=0&&digit<=9?digits[digit]:nullptr;
                if(!pixels)continue;
                const float start=-float(count-1)*.095f+i*.19f-.042f;
                for(int row=0;row<5;row++)for(int col=0;col<3;col++)if(pixels[row*3+col]=='1')
                    part((z>0?-1.f:1.f)*(start+col*.043f),height-row*.036f,z,{.028f,.029f,.022f},amber);
            }
        };
        if(cab)display(nose-(van?.29f:-.013f),h*(van?.75f:.934f));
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
        if(!preview&&!trip.falling)groundShadow(position+Point{.34f,.23f},drivingY(position),trip.bus.width*1.48f,length*1.13f,yaw,1.f);
        if(tail) {
            const auto outlet=transform(0.f,h*.62f,-nose*.72f);
            smoke({outlet.x,outlet.z},outlet.y,trip.damage,f*trip.signedSpeed());
        }
    }
    void bus(const Trip& trip,bool preview=false) {
        const auto id=std::size_t(&trip.bus-buses.data());
        const auto& bus=trip.bus;
        const Point forward{std::sin(trip.yaw),std::cos(trip.yaw)};
        const std::array<float,2> front{bus.rearAxle,bus.rearAxle+bus.wheelbase};
        const float center=trip.heightKnown?trip.height:drivingY(trip.position);
        auto roadAt=[&](Point point) {
            if(preview||trip.falling)return center;
            float contact=drivingY(point);
            if(trip.heightKnown&&!trip.elevated&&contact>center+1.f)contact=height(point)+.028f;
            return std::clamp(contact,center-.48f,center+.48f);
        };
        const float rearRoad=roadAt(trip.position+forward*front[0]);
        const float frontRoad=roadAt(trip.position+forward*front[1]);
        const float fallPitch=trip.falling?std::clamp(trip.verticalSpeed*.037f,-.46f,0.f)*(trip.reverse?-1.f:1.f):0.f;
        const float frontSlope=(frontRoad-rearRoad)/bus.wheelbase+fallPitch;
        const float floor=rearRoad-front[0]*frontSlope;
        busSegment(trip,trip.position,trip.yaw,floor,frontSlope,bus.cabLength(),front,skirts[id][0],true,!bus.articulated(),preview);
        if(!bus.articulated())return;

        const auto tail=trip.trailerPosition();
        const Point tailForward{std::sin(trip.trailerYaw),std::cos(trip.trailerYaw)};
        const std::array<float,1> axle{-bus.trailerLength()*.20f};
        const float hitchOffset=bus.trailerLength()*.5f+.36f;
        const float hitchHeight=floor-(bus.cabLength()*.5f+.41f)*frontSlope;
        const float trailerRoad=roadAt(tail+tailForward*axle[0]);
        // The trailer has one axle. Its other support is the front section's hitch.
        const float tailSlope=(hitchHeight-trailerRoad)/(hitchOffset-axle[0]);
        const float tailFloor=trailerRoad-axle[0]*tailSlope;
        busSegment(trip,tail,trip.trailerYaw,tailFloor,tailSlope,bus.trailerLength(),axle,skirts[id][1],false,true,preview);

        const auto connection=trip.hitch();
        const auto frontEnd=connection+forward*.42f,rearEnd=connection-tailForward*.36f;
        const float yawChange=angleDiff(trip.trailerYaw,trip.yaw);
        for(int i=0;i<9;i++){
            const float t=i/8.f;
            const auto at=rearEnd+(frontEnd-rearEnd)*t;
            const float y=std::lerp(hitchHeight-.36f*tailSlope,hitchHeight+.42f*frontSlope,t);
            const float center=bus.height*.577f;
            const float cs=std::cos(trip.roll),sn=std::sin(trip.roll);
            const float lift=bus.width*.5f*std::abs(sn)+std::max(0.f,-cs)*(bus.height+.20f);
            const float yaw=trip.trailerYaw+yawChange*t;
            const auto side=rightOf({std::sin(yaw),std::cos(yaw)});
            object(cube,Plain,v3(at-side*(center*sn),y+lift+center*cs),
                {bus.width*(i%2?.878f:.919f),bus.height*.774f,.11f},
                i%2?Color{43,49,53,255}:Color{57,63,69,255},yaw,MatrixRotateZ(-trip.roll));
        }
    }

};

World::World(const Map& map,const Assets& assets,bool compatibility,bool basic):data(std::make_unique<Data>(map,assets,compatibility,basic)) {}
World::~World()=default;
bool World::basicGraphics()const{return data->basicGraphics;}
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
    const auto minimum=d.cameraMode==1?-1.12f:-1.23f;
    const auto maximum=d.cameraMode==1?1.40f:.78f;
    d.viewPitch=std::clamp(d.viewPitch-std::clamp(movement.y,-130.f,130.f)*.0035f,minimum,maximum);
    if(!d.cameraMode)d.orbitDistance=std::clamp(d.orbitDistance-zoom*1.35f,8.f,27.f);
}
float World::viewHeading(float busYaw) const {return busYaw+data->viewYaw;}
float World::surfaceHeight(Point p,bool allowDeck) const {
    return allowDeck?data->drivingY(p):data->height(p)+.028f;
}
void World::resetSnowbanks() {
    if(!data->brokenBanks.empty())
        for(auto& [key,chunk]:data->chunks)chunk.snowDirty=true;
    data->brokenBanks.clear();
    data->snowBursts.clear();
}

void World::applySnowResistance(Trip& trip) {
    if(trip.falling||trip.elevated||trip.righting()||trip.speed<.18f)return;
    const auto front=Point{std::sin(trip.yaw),std::cos(trip.yaw)};
    const auto rear=Point{std::sin(trip.trailerYaw),std::cos(trip.trailerYaw)};
    float impact=0.f;
    const auto sample=[&](Point center,Point forward,float lengthOfBody) {
        const auto nose=center+forward*lengthOfBody*.36f;
        const auto tail=center-forward*lengthOfBody*.36f;
        for(int x=tile(center.x-15);x<=tile(center.x+15);++x)
            for(int z=tile(center.z-15);z<=tile(center.z+15);++z) {
                const auto cell=data->chunks.find(tileKey(x,z));
                if(cell==data->chunks.end())continue;
                for(const auto& bank:cell->second.drifts)for(const auto contact:{nose,center,tail}) {
                    const auto key=snowbankKey(bank.center);
                    if(data->brokenBanks.contains(key))break;
                    const auto relative=contact-bank.center;
                    const float u=dot(relative,bank.along)/(bank.halfLength+1.f);
                    const float v=dot(relative,rightOf(bank.along))/(bank.halfWidth+trip.bus.width*.45f);
                    if(u*u+v*v>=.92f)continue;
                    data->brokenBanks.insert(key);
                    cell->second.snowDirty=true;
                    data->snowBursts.push_back({bank.center,forward*(trip.reverse?-1.f:1.f),data->frameTime,bank.height});
                    const float fullness=std::sqrt(bank.halfLength*bank.halfWidth);
                    impact+=bank.height*fullness*(.53f+.47f*(1.f-std::sqrt(u*u+v*v)));
                    break;
                }
            }
    };
    sample(trip.position,front,trip.bus.cabLength());
    if(trip.bus.articulated())sample(trip.trailerPosition(),rear,trip.bus.trailerLength());
    trip.speed*=1.f-std::min(.78f,1.f-std::exp(-impact*.30f));
    trip.shake=std::max(trip.shake,std::min(.38f,impact*std::min(.16f,trip.speed*.025f)));
}

void World::followRoadHeight(Trip& trip,float dt) const {
    bool deck=false;
    const float ground=data->height(trip.position)+.028f;
    const float support=data->roadSupport(trip.position,deck);
    if(!trip.heightKnown) {
        trip.height=support;trip.heightKnown=true;trip.elevated=deck;
        return;
    }
    if(!trip.falling && trip.height>support+.63f) {
        trip.falling=true;
        trip.elevated=false;
    }
    // A fallen bus can pass below the bridge. Only an approach at deck level reattaches it.
    const bool canReachDeck=deck&&trip.height>=support-.48f;
    if(trip.falling) {
        const float landing=canReachDeck?support:ground;
        trip.verticalSpeed-=9.81f*dt;
        trip.height+=trip.verticalSpeed*dt;
        if(trip.height<=landing) {
            trip.damage=std::min(1.f,trip.damage+std::max(0.f,-trip.verticalSpeed-1.f)*.066f);
            trip.shake=std::min(1.f,-trip.verticalSpeed*.08f);
            trip.speed*=.46f;
            trip.height=landing;trip.verticalSpeed=0;
            trip.falling=false;trip.elevated=canReachDeck;
        }
    } else {
        trip.height=canReachDeck||!deck?support:ground;
        trip.elevated=canReachDeck;
    }
}

Camera3D World::prepareView(const Trip& trip,float dt) {
    auto& d=*data;
    d.frameTime+=dt;
    const auto p=trip.position;
    const Point forward{std::sin(trip.yaw),std::cos(trip.yaw)};
    const Point right=rightOf(forward);
    const float viewAngle=viewHeading(trip.yaw);
    const Point view{std::sin(viewAngle),std::cos(viewAngle)};
    const float road=trip.heightKnown?trip.height:d.drivingY(p);
    if(d.snapCamera)d.driveHeight=road;
    else d.driveHeight=std::lerp(d.driveHeight,road,1-std::exp(-dt*12.0f));
    Vector3 eye{},look{};
    if(d.cameraMode==1) {
        const auto seat=p+forward*(trip.bus.cabLength()*.5f-1.10f)-right*(trip.bus.width*.29f);
        eye=v3(seat,d.driveHeight+trip.bus.height*.724f);
        const float reach=28*std::cos(d.viewPitch);
        look=v3(seat+view*reach,eye.y+28*std::sin(d.viewPitch));
    } else {
        const float elevation=std::clamp(.244f-d.viewPitch,-.54f,1.48f);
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
    return d.camera;
}

void World::drawBusPreview(RenderTexture2D target,const Route& route,std::size_t model) {
    auto& d=*data;
    const auto& bus=buses[model];
    Trip trip(route,bus);
    trip.position={};
    trip.yaw=trip.trailerYaw=0.f;
    trip.heightKnown=true;
    const float center=bus.articulated()?-(bus.trailerLength()+.77f)*.5f:0.f;
    const Camera3D preview{{17.f,6.4f,center+10.f},{0.f,bus.height*.50f,center},
                           {0.f,1.f,0.f},std::max(5.8f,bus.length*.47f),CAMERA_ORTHOGRAPHIC};
    const Vector4 daylight{Sun.x,Sun.y,Sun.z,float(DayPhase::Day)}, lightsOff{};
    const Vector3 noGround{};
    const float off=0.f;
    const int zero=0;
    BeginTextureMode(target);
    ClearBackground({24,30,28,255});
    BeginMode3D(preview);
    SetShaderValue(d.shader,d.cameraUniform,&preview.position,SHADER_UNIFORM_VEC3);
    SetShaderValue(d.shader,d.daylightUniform,&daylight,SHADER_UNIFORM_VEC4);
    SetShaderValue(d.shader,d.headLampUniform,&lightsOff,SHADER_UNIFORM_VEC4);
    SetShaderValue(d.shader,d.shadowsUniform,&off,SHADER_UNIFORM_FLOAT);
    SetShaderValue(d.shader,d.rainUniform,&off,SHADER_UNIFORM_FLOAT);
    SetShaderValue(d.shader,d.waterUniform,&off,SHADER_UNIFORM_FLOAT);
    SetShaderValue(d.shader,d.lampCountUniform,&zero,SHADER_UNIFORM_INT);
    SetShaderValue(d.shader,d.winterUniform,&zero,SHADER_UNIFORM_INT);
    SetShaderValue(d.shader,d.groundUniform,&noGround,SHADER_UNIFORM_VEC3);
    d.groundShadow({0,center},-.05f,bus.width*1.65f,bus.length*1.18f,0.f);
    rlDisableBackfaceCulling();
    d.bus(trip,true);
    rlEnableBackfaceCulling();
    EndMode3D();
    EndTextureMode();
}

void World::draw(const Trip& trip,const Traffic& traffic,float dt,float viewDistance,Font signFont,bool highQuality,float rain,DayPhase phase,bool winter) {
    auto& d=*data;
    d.cachedTire=std::remainder(d.cachedTire+trip.signedSpeed()*dt/.461f,2*pi);
    const Point forward{std::sin(trip.yaw),std::cos(trip.yaw)};
    const Point view=unit({d.camera.target.x-d.camera.position.x,d.camera.target.z-d.camera.position.z});
    const auto p=trip.position;
    if(d.winter!=winter) {
        for(auto& [key,chunk]:d.chunks)chunk.release();
        d.chunks.clear();
        d.entryWarmup=true;
    }
    d.winter=winter;
    d.stream(p,view,viewDistance);
    const auto shadowCenter=p+view*13;
    const Vector3 sun=phase==DayPhase::Evening?Vector3{-.972f,.218f,.086f}:phase==DayPhase::Night?Vector3{.31f,.68f,-.66f}:Sun;
    const Vector4 daylight{sun.x,sun.y,sun.z,float(phase)};
    SetShaderValue(d.shader,d.daylightUniform,&daylight,SHADER_UNIFORM_VEC4);
    if(d.phase!=phase)d.previousShadow={1e6f,1e6f};
    d.phase=phase;
    const float windowTime=phase==DayPhase::Night?1.f:phase==DayPhase::Evening?.35f:0.f;
    SetShaderValue(d.shader,d.windowTimeUniform,&windowTime,SHADER_UNIFORM_FLOAT);
    const int season=winter;
    SetShaderValue(d.shader,d.winterUniform,&season,SHADER_UNIFORM_INT);
    highQuality=highQuality&&d.shadow.id!=0&&phase!=DayPhase::Night;
    if(highQuality&&length(d.previousShadow-shadowCenter)>6)
        d.drawShadow({std::round(shadowCenter.x*4)/4,std::round(shadowCenter.z*4)/4},sun);
    const float shadowFlag=highQuality?1.f:0.f;
    SetShaderValue(d.shader,d.shadowsUniform,&shadowFlag,SHADER_UNIFORM_FLOAT);
    SetShaderValueMatrix(d.shader,d.lightUniform,d.lightProjection);

    const float road=trip.heightKnown?trip.height:d.drivingY(p);
    SetShaderValue(d.shader,d.cameraUniform,&d.camera.position,SHADER_UNIFORM_VEC3);
    SetShaderValue(d.shader,d.timeUniform,&d.frameTime,SHADER_UNIFORM_FLOAT);
    const auto nose=p+forward*(trip.bus.cabLength()*.48f);
    const Vector4 lamp{nose.x,road+.95f,nose.z,trip.headlights?1.f:0.f};
    SetShaderValue(d.shader,d.headLampUniform,&lamp,SHADER_UNIFORM_VEC4);
    SetShaderValue(d.shader,d.lampDirectionUniform,&forward,SHADER_UNIFORM_VEC2);
    const float surfaceRain=winter?0.f:rain;
    SetShaderValue(d.shader,d.rainUniform,&surfaceRain,SHADER_UNIFORM_FLOAT);
    const float strength=phase==DayPhase::Night?1.18f: .43f;
    struct LocalLamp {float range;Vector4 position;};
    std::vector<LocalLamp> nearby;
    nearby.reserve(144);
    std::array<Vector4,22> lights{};
    std::vector<Vector4> movingLights;
    if(!d.basicGraphics&&phase!=DayPhase::Day)for(const auto& car:traffic.all()) {
        if(car.detached)continue;
        const Point direction{std::sin(car.yaw),std::cos(car.yaw)};
        const auto beam=car.position+direction*(vehicleSpec(car).length*.5f+6.f);
        movingLights.push_back({beam.x,d.drivingY(car.position)+1.2f,beam.z,strength*.34f});
    }
    const auto lightArea=[&](Point center,float halfSize) {
        nearby.clear();
        if(phase!=DayPhase::Day) {
            const float reach=halfSize+27.f;
            const auto consider=[&](Vector4 light,float bias) {
                const Point offset{light.x-center.x,light.z-center.z};
                const Point edge{std::max(0.f,std::abs(offset.x)-halfSize),std::max(0.f,std::abs(offset.z)-halfSize)};
                const float edgeDistance=length(edge);
                if(edgeDistance<26.f)nearby.push_back({edgeDistance*3.f+length(offset)*.12f+bias,light});
            };
            for(int x=tile(center.x-reach);x<=tile(center.x+reach);++x)
                for(int z=tile(center.z-reach);z<=tile(center.z+reach);++z) {
                    const auto cell=d.chunks.find(tileKey(x,z));
                    if(cell==d.chunks.end())continue;
                    for(const auto& light:cell->second.lamps)
                        consider({light.x,light.y,light.z,strength},0.f);
                }
            for(const auto& light:movingLights)consider(light,3.f);
        }
        const int count=int(std::min(lights.size(),nearby.size()));
        std::partial_sort(nearby.begin(),nearby.begin()+count,nearby.end(),
                          [](const LocalLamp& a,const LocalLamp& b){return a.range<b.range;});
        for(int i=0;i<count;++i)lights[i]=nearby[i].position;
        SetShaderValue(d.shader,d.lampCountUniform,&count,SHADER_UNIFORM_INT);
        if(count)SetShaderValueV(d.shader,d.lightsUniform,lights.data(),SHADER_UNIFORM_VEC4,count);
    };

    const auto tail=trip.trailerPosition();
    const Vector4 poses[]={{p.x,p.z,forward.x,forward.z},
                           {tail.x,tail.z,std::sin(trip.trailerYaw),std::cos(trip.trailerYaw)}};
    const Vector4 dimensions{trip.bus.cabLength()*.5f,trip.bus.trailerLength()*.5f,
                             trip.bus.width*.5f,trip.bus.height};
    SetShaderValueV(d.shader,d.poseUniform,poses,SHADER_UNIFORM_VEC4,2);
    SetShaderValue(d.shader,d.busSizeUniform,&dimensions,SHADER_UNIFORM_VEC4);
    const auto nearPlane=rlGetCullDistanceNear(),farPlane=rlGetCullDistanceFar();
    rlSetClipPlanes(d.cameraMode==1?.24:1.05,1900.);
    BeginMode3D(d.camera);
    rlSetClipPlanes(nearPlane,farPlane);
    rlDisableBackfaceCulling();
    auto visible=[&](const ChunkMesh& chunk){
        const Point offset{(chunk.x+.5f)*tileSize-p.x,(chunk.z+.5f)*tileSize-p.z};
        return length(offset)<=viewDistance+tileSize*.58f&&dot(offset,view)>=-tileSize*1.48f;
    };
    const Vector3 solid{};
    const float still=0.f;
    const Color basicTint=phase==DayPhase::Night?Color{134,145,176,255}:
        phase==DayPhase::Evening?Color{230,203,177,255}:WHITE;
    if(d.basicGraphics)d.ground.maps[MATERIAL_MAP_DIFFUSE].color=basicTint;
    for(auto& [key,chunk]:d.chunks) {
        if(!visible(chunk))continue;
        const Point center{(chunk.x+.5f)*tileSize,(chunk.z+.5f)*tileSize};
        if(!d.basicGraphics)lightArea(center,tileSize*.5f);
        const Vector3 groundInfo{chunk.x*tileSize,chunk.z*tileSize,1.f/tileSize};
        d.finish(Grass);
        SetShaderValue(d.shader,d.waterUniform,&still,SHADER_UNIFORM_FLOAT);
        SetShaderValue(d.shader,d.groundUniform,&groundInfo,SHADER_UNIFORM_VEC3);
        SetMaterialTexture(&d.ground,MATERIAL_MAP_DIFFUSE,chunk.ground);
        DrawMesh(chunk.meshes[Grass],d.ground,MatrixIdentity());
        SetShaderValue(d.shader,d.groundUniform,&solid,SHADER_UNIFORM_VEC3);
        if(winter&&chunk.snowDirty)d.rebuildSnow(chunk);
        if(winter&&chunk.snowbanks.vertexCount){
            d.finish(Plain);
            DrawMesh(chunk.snowbanks,d.surface[Plain],MatrixIdentity());
        }
        for(const auto& prop:chunk.props) {
            if(length(prop.source->points.front()-p)>300.f)continue;
            const auto place=prop.source->points.front();
            const auto distance=length(place-p);
            if(prop.source->kind==4&&distance<90.f&&!traffic.propMotion(prop.source)) {
                const auto group=seed(place);
                if(group%3==0)d.pedestrian(place+Point{-.33f,-.05f},pi,int(group%1000),
                                            0.f,.06f,0.f,false,StreetActivity::Sit);
                if(group%13==0) {
                    d.pedestrian(place+Point{1.23f,-1.62f},.6f,int((group+31)%1000),0.f,0.f,0.f,false,StreetActivity::Talk);
                    d.pedestrian(place+Point{1.71f,-.79f},3.8f,int((group+78)%1000),0.f,0.f,0.f,false,
                                 group%39==0?StreetActivity::Dance:StreetActivity::Talk);
                }
            }
            Matrix transform=MatrixIdentity();
            if(const auto* motion=traffic.propMotion(prop.source)) {
                const auto pivot=prop.pivot;
                const auto lean=MatrixRotate({std::cos(motion->yaw),0,-std::sin(motion->yaw)},motion->tilt);
                const auto destination=prop.source->points.front()+motion->displacement;
                transform=MatrixMultiply(MatrixMultiply(MatrixTranslate(-pivot.x,-pivot.y,-pivot.z),lean),
                    MatrixTranslate(destination.x,d.height(destination)+.12f,destination.z));
            }
            for(const auto& [kind,mesh]:prop.parts) {
                if(kind==Luminous&&(phase==DayPhase::Day||traffic.propMotion(prop.source)))continue;
                d.finish(kind);
                auto& material=d.surface[kind];
                if(d.basicGraphics&&kind!=Luminous)material.maps[MATERIAL_MAP_DIFFUSE].color=basicTint;
                DrawMesh(mesh,material,transform);
                if(d.basicGraphics)material.maps[MATERIAL_MAP_DIFFUSE].color=WHITE;
            }
        }
        for(int i=0;i<SurfaceCount;++i) {
            if(i==Grass||(i==Leaves&&d.libraryShader)||(i==Luminous&&phase==DayPhase::Day)||!chunk.meshes[i].vertexCount)continue;
            d.finish(static_cast<Surface>(i));
            const float water=i==Water?1.f:0.f;
            SetShaderValue(d.shader,d.waterUniform,&water,SHADER_UNIFORM_FLOAT);
            auto& material=d.surface[i];
            if(d.basicGraphics&&i!=Luminous)material.maps[MATERIAL_MAP_DIFFUSE].color=basicTint;
            DrawMesh(chunk.meshes[i],material,MatrixIdentity());
            if(d.basicGraphics)material.maps[MATERIAL_MAP_DIFFUSE].color=WHITE;
        }
    }
    if(!d.basicGraphics)lightArea(p,67.f);
    SetShaderValue(d.shader,d.waterUniform,&still,SHADER_UNIFORM_FLOAT);
    const auto* officer=traffic.officer();
    const Point cameraPosition{d.camera.position.x,d.camera.position.z};
    const auto side=rightOf(view);
    const float horizontalTangent=std::tan(d.camera.fovy*pi/360.f)*float(GetRenderWidth())/std::max(1,GetRenderHeight());
    const auto inView=[&](Point point,float margin) {
        const auto offset=point-cameraPosition;
        const float depth=dot(offset,view);
        return depth>=-margin&&std::abs(dot(offset,side))<=std::max(0.f,depth)*horizontalTangent*1.35f+margin;
    };
    for(const auto& car:traffic.all()) {
        const float range=length(car.position-p);
        if(range>315.f||!inView(car.position,15.f))continue;
        d.vehicle(car,officer&&car.audioId==traffic.inspectionCar()&&length(officer->position-car.position)<2.05f,
                  range<118.f||car.patrol());
    }
    for(const auto& electric:traffic.electric())
        if(electric.inService&&length(electric.body.position-p)<250.f&&inView(electric.body.position,15.f))
            d.electricVehicle(electric,length(electric.body.position-p)<100.f);
    if(officer)d.policeOfficer(*officer);
    d.landmarkNames(p,signFont);
    d.streetSigns(p,signFont);
    d.parkedTraffic(p);
    for(const auto& crossing:traffic.crossings())
        if(length(crossing.center-p)<125.f)d.signal(crossing,trip.elapsed);
    for(const auto& person:traffic.people()) {
        if(length(person.position-p)>198.f||!inView(person.position,5.f))continue;
        d.pedestrian(person.position,person.yaw,int(person.style),person.step,0.f,
                      std::min(1.55f,person.down*6.f),false,person.activity);
        if(person.dog&&person.down<=0.f) {
            const Point heading{std::sin(person.yaw),std::cos(person.yaw)};
            const auto offset=person.position-heading*.64f+rightOf(heading)*.43f;
            if(person.phase==WalkPhase::Cross||!traffic.onCarriageway(offset))
                d.dog(offset,person.yaw,person.step,person.style);
        }
    }
    d.walkingRiders(trip);
    std::vector<Point> drawnPlatforms;
    for(const auto& stop:trip.route.stops) {
        if(length(stop.road-p)>=270.f)continue;
        const auto axis=trip.route.heading(stop.at);
        const auto platform=stop.shelter({std::sin(axis),std::cos(axis)});
        if(std::any_of(drawnPlatforms.begin(),drawnPlatforms.end(),[&](Point earlier) {
            return length(platform-earlier)<1.4f;
        }))continue;
        drawnPlatforms.push_back(platform);
        d.canopy(trip,stop,traffic,signFont);
    }
    if(d.cameraMode!=1)d.bus(trip);
    if(d.libraryShader) {
        // The built-in shader blends transparent texels without discarding them.
        // Draw foliage after opaque geometry and keep its cards out of the depth buffer.
        auto& leaves=d.surface[Leaves];
        leaves.maps[MATERIAL_MAP_DIFFUSE].color=basicTint;
        rlDisableDepthMask();
        for(const auto& [key,chunk]:d.chunks)
            if(visible(chunk)&&chunk.meshes[Leaves].vertexCount)
                DrawMesh(chunk.meshes[Leaves],leaves,MatrixIdentity());
        rlEnableDepthMask();
        leaves.maps[MATERIAL_MAP_DIFFUSE].color=WHITE;
    }
    if(const auto& helicopter=traffic.helicopter()) {
        const auto at=*helicopter;
        const auto p0=v3(at,std::max(d.height(at),road)+38.f);
        const auto delta=p-at;
        const float yaw=std::atan2(delta.x,delta.z);
        const Point forward{std::sin(yaw),std::cos(yaw)},side=rightOf(forward);
        const Color paint{214,221,222,255},blue{55,83,115,255};
        const auto offset=[&](float x,float y,float z) {
            return v3(at+side*x+forward*z,p0.y+y);
        };
        d.object(d.roundCube,Plain,p0,{2.4f,2.4f,5.1f},paint,yaw);
        d.object(d.roundCube,Glass,offset(0,.27f,1.58f),{2.27f,1.3f,2.1f},blue,yaw);
        d.block(offset(0,.2f,-3.9f),{.46f,.49f,4.7f},paint,Plain,yaw);
        d.block(offset(0,.8f,-5.95f),{.27f,1.7f,.63f},blue,Plain,yaw);
        for(float x:{-.93f,.93f}) {
            d.block(offset(x,-1.34f,0),{.15f,.14f,4.4f},{42,44,47,255},Plain,yaw);
            d.block(offset(x,-1.03f,0),{.11f,.62f,.15f},{42,44,47,255},Plain,yaw);
        }
        const float rotor=yaw+d.frameTime*17.f;
        for(int blade=0;blade<2;++blade)
            d.block(offset(0,1.38f,0),{.24f,.045f,10.7f},{50,53,56,255},Plain,rotor+blade*pi*.5f);
        d.block(offset(0,-.7f,1.5f),{.35f,.2f,.35f},
                int(d.frameTime*3.f)%2?Color{56,125,255,255}:Color{45,60,90,255},Luminous,yaw);
    }
    std::erase_if(d.snowBursts,[&](const auto& burst){return d.frameTime-burst.started>1.15f;});
    for(const auto& burst:d.snowBursts) {
        const float age=std::max(0.f,d.frameTime-burst.started);
        const auto side=rightOf(burst.heading);
        const auto hash=seed(burst.center);
        for(unsigned i=0;i<13;++i) {
            const float lateral=(random(hash+3*i)-.5f)*5.5f;
            const auto point=burst.center+(side*lateral+burst.heading*(.7f+random(hash+i)*3.1f))*age;
            const float y=.15f+burst.size*.4f+(1.6f+random(hash+2*i)*2.f)*age-4.9f*age*age;
            if(y<.03f)continue;
            const float size=.08f+random(hash+5*i)*.15f;
            d.object(d.roundCube,Plain,v3(point,d.height(point)+y),{size,size,size*1.3f},
                     {218,232,248,255},float(i)+age*4.4f,MatrixRotateX(age*6.f));
        }
    }
    d.drawSmoke();
    rlEnableBackfaceCulling();
    EndMode3D();
}
