// The passes a picture takes, and the text of each: the world it shows, then the three that turn light into a picture.
#pragma once
#include "GpuRoadShaders.h"
#include "GpuCabin.h"
#include "GpuTowers.h"
#include "GpuHyperdrive.h"
#include "GpuFighter.h"
#include "GpuTurbine.h"
#include "GpuBlocks.h"
#include "GpuTunnel.h"
#include "GpuMars.h"
#include "GpuGate.h"
#include <vector>

namespace suite::gpu
{

enum Pass { shrink, blur, film, firstWorld, standing = firstWorld + 8, numPasses };      // (the worlds in the order of GpuScene.h's World)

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
        case Pass::firstWorld + 4: return { shared, worldHead, turbineWorld };
        case Pass::firstWorld + 5: return { shared, worldHead, blocksWorld };
        case Pass::firstWorld + 6: return { shared, worldHead, tunnelWorld };
        case Pass::firstWorld + 7: return { shared, worldHead, "#define uPart 0.0\n", marsThings, marsAir, marsGate, marsWorld };
        case Pass::standing:       return { shared, roadHead, cabinShape, cabinStanding };       // (Night Drive's dashboard, once for a size)
        default:                   return {};
    }
}

} // namespace suite::gpu
