#include "terrain_surface.hpp"
#include <algorithm>
#include <array>
#include <cmath>

GroundMask::GroundMask(Bounds bounds):extent(bounds),pixels(resolution*resolution,std::uint8_t(Ground::Grass)) {}
void GroundMask::polygon(std::span<const Point> vertices,Ground material){fill(vertices,material,false);}
void GroundMask::road(Point a,Point b,float width,Ground material){strip(a,b,width,material,false);}
// Encode signed distance in centimetres around each lane line. Interpolation
// in the shader keeps narrow diagonal lines smooth at street level.
void GroundMask::laneLine(Point a,Point b) {
    const auto distance=length(b-a);
    if(distance<.01f)return;
    const auto tangent=(b-a)*(1/distance);
    const auto normal=rightOf(tangent);
    const float step=(extent.right-extent.left)/resolution;
    const Point origin{extent.left,extent.top};
    for(float t=0;t<distance+.45f;t+=.45f){
        auto local=(a+tangent*t-origin)*(1/step);
        int x0=int(local.x),z0=int(local.z);
        for(int z=std::max(0,z0-2);z<=std::min(resolution-1,z0+2);++z) {
            for(int x=std::max(0,x0-2);x<=std::min(resolution-1,x0+2);++x) {
                auto& pixel=pixels[z*resolution+x];
                if(pixel!=std::uint8_t(Ground::Asphalt)&&pixel<8)continue;
                auto delta=origin+Point{x+.5f,z+.5f}*step-a;
                float along=dot(delta,tangent),side=dot(delta,normal);
                if(along<-.14f||along>distance+.14f||std::abs(side)>.58f)continue;
                if(pixel>=8&&std::abs(int(pixel)-128)<std::abs(side)*100)continue;
                pixel=static_cast<std::uint8_t>(128+std::round(side*100));
            }
        }
    }
}
void GroundMask::stripe(Point a,Point b,float width){strip(a,b,width,Ground::Stripe,true);}
void GroundMask::strip(Point a,Point b,float width,Ground material,bool onlyOnRoad) {
    if(length(b-a)<.012f)return;
    const auto tangent=unit(b-a), offset=rightOf(tangent)*width;
    const auto overlap=tangent*(onlyOnRoad?.015f:std::min(.6f,width*.63f));
    a=a-overlap;b=b+overlap;
    const std::array<Point,4> box{a-offset,b-offset,b+offset,a+offset};
    fill(box,material,onlyOnRoad);
}
void GroundMask::fill(std::span<const Point> vertices,Ground material,bool onlyOnRoad) {
    if(vertices.size()<3)return;
    const auto sx=resolution/(extent.right-extent.left), sy=resolution/(extent.bottom-extent.top);
    float low=extent.bottom,high=extent.top,left=extent.right,right=extent.left;
    for(const auto point:vertices) {
        low=std::min(low,point.z);high=std::max(high,point.z);
        left=std::min(left,point.x);right=std::max(right,point.x);
    }
    if(right<extent.left||left>extent.right||high<extent.top||low>extent.bottom)return;
    const int first=std::max(0,int(std::ceil((low-extent.top)*sy-.5f)));
    const int last=std::min(resolution,int(std::ceil((high-extent.top)*sy-.5f)));
    std::vector<float> hits;
    hits.reserve(std::min(std::size_t(32),vertices.size()));
    for(int y=first;y<last;y++) {
        const float row=extent.top+(y+.5f)/sy;
        hits.clear();
        for(std::size_t i=0,j=vertices.size()-1;i<vertices.size();j=i++){
            const auto a=vertices[i],b=vertices[j];
            if((a.z>row)==(b.z>row))continue;
            hits.push_back(std::lerp(a.x,b.x,(row-a.z)/(b.z-a.z)));
        }
        std::sort(hits.begin(),hits.end());
        for(std::size_t i=1;i<hits.size();i+=2) {
            const int from=std::clamp(int(std::ceil((hits[i-1]-extent.left)*sx-.5f)),0,resolution);
            const int to=std::clamp(int(std::ceil((hits[i]-extent.left)*sx-.5f)),0,resolution);
            if(from>=to)continue;
            auto edge=pixels.begin()+y*resolution+from;
            if(onlyOnRoad) {
                for(int x=from;x<to;x++,++edge)if(*edge==std::uint8_t(Ground::Asphalt)||*edge>=8)*edge=std::uint8_t(material);
            } else {
                std::fill_n(edge,to-from,std::uint8_t(material));
            }
        }
    }
}
