#include "pose_cache.hpp"
#include <cassert>
#include <cstdio>
using namespace dirt_town_tobii;
int main() {
    int sim,view,other;
    CameraOffset sample{1,2,3,4,5,6,true},out;
    PoseCache cache;
    auto save=[&] { cache.save(&sim,&view,12,8.0,sample,1); };
    auto take=[&] { return cache.take(&sim,&view,12,8.01,out,1); };
    assert(!take());
    save(); assert(take() && out.roll_deg==6 && out.x_cm==1 && out.active && !take());
    save(); assert(!cache.take(&other,&view,12,8.01,out,1) && !take());
    save(); assert(!cache.take(&sim,&other,12,8.01,out,1) && !take());
    save(); assert(!cache.take(&sim,&view,13,8.01,out,1) && !take());
    save(); assert(!cache.take(&sim,&view,12,9.0,out,1) && !take());
    save(); assert(!cache.take(&sim,&view,12,7.0,out,1) && !take());
    // A new cab entry can reuse even the same camera and simulation tick.
    save(); assert(!cache.take(&sim,&view,12,8.01,out,2) && !take());
    std::puts("PASS single-use nameplate pose, world, camera, tick and stale-frame guards");
}
