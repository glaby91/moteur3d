#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cse::warp::nru {
// Derivative of the immutable NRU038 EXR bank. Coordinates are master-local.
struct Point {
    float position[3], normal[3], base[3], roughness, metallic, radius;
};
static_assert(sizeof(Point)==48, "NRU point layout");
struct Master { std::array<uint8_t,32> sha{}; uint64_t first=0, count=0; };
struct Binding { uint32_t master=0; std::array<float,16> meshFromMaster{}; };
struct Bank {
    std::vector<Master> masters;
    std::vector<Point> points;
    std::unordered_map<uint64_t,Binding> bindings;
};
// WNRU038 v1, little endian. Reject malformed or incomplete packets.
bool loadBank(const std::string& path, Bank& bank, std::string& error);
}
