#pragma once
#include <cstdint>
#include <vector>
#include <cstddef>
namespace m3d::zmemory {
struct RayTriangle {float a[3],b[3],c[3];};
static_assert(sizeof(RayTriangle)==36);
template<class Objects,class Order> bool packOrdered(const Objects& objects,const Order& order,std::vector<RayTriangle>& dst){
    if(objects.empty()||order.empty()||objects.size()>2000000u||order.size()>2000000u)return false;
    for(auto id:order)if(std::size_t(id)>=objects.size())return false;
    std::vector<RayTriangle> next;next.reserve(order.size());
    for(auto id:order){const auto& o=objects[id];next.push_back({{o.a.x,o.a.y,o.a.z},{o.b.x,o.b.y,o.b.z},{o.c.x,o.c.y,o.c.z}});}
    dst.swap(next);return true;
}
}
