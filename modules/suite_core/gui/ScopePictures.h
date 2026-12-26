// Where the pictures of the oscilloscope's knobs, switches and sockets lie in resources/art/scope.webp
// (tools/art/bake.cpp writes that file; the processor's scene shows them).
#pragma once

namespace suite::scope
{

struct Shot { int x, y, w, h; float unit, cx, cy; };            // in the file; points for the part's own radius; where its middle on the panel is

constexpr Shot dial   { 0, 0, 264, 264, 88.0f, 128.0f, 142.0f };       // the large knob, five beside each other in two rows: ten steps through a tenth of a turn
constexpr Shot knob   { 0, 528, 160, 160, 52.0f, 76.0f, 88.0f };       // the small one: six steps through a sixteenth
constexpr Shot lever  { 960, 528, 130, 170, 44.0f, 62.0f, 92.0f };     // a switch, up and down
constexpr Shot socket { 1220, 528, 100, 170, 44.0f, 48.0f, 62.0f };    // a plug in its socket, its cable leaving downwards
constexpr Shot socket2 { 820, 698, 100, 170, 44.0f, 48.0f, 62.0f };    // ...the same with a blue ring (the other one's is yellow)
constexpr Shot lamp   { 0, 698, 100, 100, 44.0f, 48.0f, 52.0f };       // green, amber, red: each off and on
constexpr Shot screw  { 600, 698, 70, 70, 26.0f, 33.0f, 36.0f };       // three, turned differently
constexpr int width = 1320, height = 870, dialSteps = 10, knobSteps = 6;
constexpr float tilt = 0.30f;                                   // seen a little from above: what stands out of the panel by a unit is seen this much lower
constexpr float dialFace = 0.62f, knobFace = 0.95f;             // how far their fronts stand out

} // namespace suite::scope
