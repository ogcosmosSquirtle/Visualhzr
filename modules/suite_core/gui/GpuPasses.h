// The passes one picture of the road takes, and the text of each.
#pragma once
#include "GpuRoadShaders.h"
#include "GpuCabin.h"
#include <vector>

namespace suite::gpu
{

enum Pass { world, shrink, blur, film, numPasses };

inline std::vector<const char*> passText (int pass)
{
    using namespace shaders;
    switch (pass)
    {
        case Pass::world:  return { shared, roadHead, cabinShape, cabinLight, cabinFrame, roadBody, roadSurface, roadLights };
        case Pass::shrink: return { shared, shaders::shrink };
        case Pass::blur:   return { shared, shaders::blur };
        case Pass::film:   return { shared, shaders::film };
        default:     return {};
    }
}

} // namespace suite::gpu
