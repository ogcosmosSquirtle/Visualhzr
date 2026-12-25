// The passes a picture takes, and the text of each: the world it shows, then the three that turn light into a picture.
#pragma once
#include "GpuRoadShaders.h"
#include "GpuCabin.h"
#include "GpuTowers.h"
#include "GpuHyperdrive.h"
#include "GpuFighter.h"
#include <vector>

namespace suite::gpu
{

enum Pass { shrink, blur, film, firstWorld, numPasses = firstWorld + 4 };      // (the worlds in the order of GpuScene.h's World)

inline std::vector<const char*> passText (int pass)
{
    using namespace shaders;
    switch (pass)
    {
        case Pass::shrink:         return { shared, shaders::shrink };
        case Pass::blur:           return { shared, shaders::blur };
        case Pass::film:           return { shared, shaders::film };
        case Pass::firstWorld:     return { shared, roadHead, cabinShape, cabinLight, cabinFrame, roadBody, roadSurface, roadLights };
        case Pass::firstWorld + 1: return { shared, worldHead, towersWorld };
        case Pass::firstWorld + 2: return { shared, worldHead, hyperdriveWorld };
        case Pass::firstWorld + 3: return { shared, worldHead, fighterWorld, fighterCockpit };
        default:                   return {};
    }
}

} // namespace suite::gpu
