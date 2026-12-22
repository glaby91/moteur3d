#include "weighted_metrics.hpp"
#include <cassert>
#include <limits>
#include <cmath>
#include <iostream>
int main(){
    zgpu::RatioWeights w;w.add(0,1,1);w.add(100,9,19);
    assert(std::abs(w.time.mean()-90)<1e-12);
    assert(std::abs(w.cycles.mean()-95)<1e-12);
    w.add(20,0,-1);w.add(std::numeric_limits<double>::quiet_NaN(),10,10);
    assert(w.time.count==2&&w.cycles.count==2);
    w.add(50,5,0);assert(w.time.count==3&&w.cycles.count==2);
    assert(std::abs(w.time.mean()-1150.0/15.0)<1e-12);
    zgpu::WeightedMean missing;assert(!missing.valid());
    std::cout<<"PASS variable report duration/cycles and missing weights\n";
}
