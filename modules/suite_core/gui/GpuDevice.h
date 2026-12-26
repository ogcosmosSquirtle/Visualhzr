// What a picture needs of a graphics card, and nothing else: a few pictures on the card, a few passes over the whole
// picture, and the last one back in memory.  Direct3D 11 on Windows (GpuDirect3D.h), OpenGL elsewhere (GpuOpenGL.h).
// No JUCE in these three files, so that either side can be tried on its own.
#pragma once
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace suite::gpu
{

struct Device
{
    static constexpr int numNumbers = 64;       // vec4s given to every pass (uData in the shaders)
    static constexpr int maxPictures = 12, maxPasses = 12;
    static constexpr int maxUnderWay = 2;       // pictures on their way into memory at a time
    /** What a point of a picture holds: four bytes; light (brighter than white fits in it); exact figures (32 bits each). */
    enum class Points { bytes, light, exact };

    virtual ~Device() = default;

    std::string card;                           // its own name
    bool pretend = false;                       // a processor pretending to be a card

    /** Makes pass `id` (GpuPasses.h) ready.  False, and why, if the driver does not accept it. */
    virtual bool prepare (int id, std::string& why) = 0;
    /** Picture `id`, to be drawn into.  Kept while the size stays. */
    virtual bool make (int id, int width, int height, Points) = 0;
    /** Picture `id` from memory (BGRA), with its smaller copies. */
    virtual bool load (int id, const void* pixels, int bytesPerLine, int width, int height) = 0;
    /** Picture `id` from memory: four 16-bit figures a point.  `tiles`: with its smaller copies, and it repeats (TILE in
        the shaders).  Meant to be called for every picture otherwise. */
    virtual bool feed (int id, const unsigned short* figures, int width, int height, bool tiles) = 0;
    /** Runs a pass over the whole of picture `to`, looking at the pictures `from`. */
    virtual void draw (int pass, int to, std::initializer_list<int> from, const float (&numbers)[numNumbers][4]) = 0;
    /** What is drawn from here to send() is one picture, first its world and after worldDone() the rest: the card takes the time of both. */
    virtual void begin() {}
    virtual void worldDone() {}
    /** Sends picture `id` (four bytes a point) on its way into memory, and returns at once: the card can go on with the next. */
    virtual bool send (int id) = 0;
    /** The oldest one that was sent.  1: here are its pixels (BGRA); 0: not there yet (never with `wait`); -1: the card gave up.
        `world`, `rest`: how long the card took over it (ms); below 0 where a card does not tell. */
    virtual int receive (void* pixels, int bytesPerLine, bool wait, float& world, float& rest) = 0;
    /** Once per picture: whatever the system wants of the thread that owns the card. */
    virtual void idle() {}
};

/** The names of this computer's graphics cards, the one the screen is on first (Windows; empty elsewhere: there the
    system decides). */
std::vector<std::string> cardNames();

/** Opens the card with this name (empty, or no longer there: the first one).  Null, and why, if it cannot. */
std::unique_ptr<Device> openDevice (const std::string& wantedCard, bool allowPretend, std::string& why);

} // namespace suite::gpu
