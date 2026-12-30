#pragma once
#include "enlarging.hpp"
#include "scenery.hpp"
#include "sprites.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// What the player wants of ray tracing, where the graphics card has it.
struct RayTracing {
    bool on = false, lights = true, mirrors = true; // light and shadows, reflections
    int quality = 1;                                // 0 to 2
    bool operator==(const RayTracing& o) const { return on == o.on && lights == o.lights && mirrors == o.mirrors && quality == o.quality; }
};

// Draws the window with the graphics card, through Vulkan, on a thread of its
// own. The shaders do the work of Upscaler and Scenery::blend, at the full size
// of the window. Drawing takes little time there, so everything stays smooth
// that would not on the processor.
class Gpu {
public:
    // What the window system has to give.
    struct System {
        void* get_instance_proc_addr;                             // of the Vulkan library
        std::vector<std::string> extensions;                      // that its surfaces need
        std::function<std::uint64_t(void* instance)> new_surface; // a VkSurfaceKHR, or 0
        std::filesystem::path shaders;                            // keeps them as the driver compiled them; may be empty
        std::filesystem::path enlargers;                          // has DLSS or FSR, see enlarger.hpp; may be empty
    };
    // Throws std::runtime_error where Vulkan cannot be used. Otherwise the
    // scenery, which may be null, is left unscaled from now on. Vulkan on the
    // processor is slower than drawing without it, so that is refused unless
    // "slow" allows it, for tests. The large images may be null too.
    Gpu(const System& system, std::shared_ptr<Scenery> scenery, std::shared_ptr<SpriteArt> sprites, bool slow);
    ~Gpu();
    const std::string& name() const; // of the graphics card
    bool failed() const;             // whether it stopped working

    bool can_trace() const;          // whether it has ray tracing, see rays.hpp
    enlarging::Found enlarger() const; // whether it has DLSS or FSR

    // Where things go. All in pixels of the window.
    struct Layout {
        int window_width = 0, window_height = 0;
        int left = 0, top = 0, width = 0, height = 0; // of the game's picture
        int wing = 0;                                 // see Scenery::Place
        int filter = 0;                               // as window::Filter
        // The view of the track, see track.hpp: "wide" makes room for it as far
        // as the wings reach, "full" shows it alone.
        bool wide = false, full = false;
        int pointer_right = 0, pointer_down = 0; // how far from the game's mouse pointer to show it, on a wide view
        RayTracing rays;
        enlarging::Wanted enlarging;
        bool operator==(const Layout& o) const {
            return rays == o.rays && enlarging == o.enlarging && wide == o.wide && full == o.full && pointer_right == o.pointer_right && pointer_down == o.pointer_down && window_width == o.window_width && window_height == o.window_height && left == o.left && top == o.top && width == o.width &&
                   height == o.height && wing == o.wing && filter == o.filter;
        }
    };
    // None of these waits for the drawing. Pictures that come faster than they
    // can be drawn are left out.
    void arrange(const Layout& layout);
    void show(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette,
              const Scenery::Pointer& pointer, std::shared_ptr<const std::vector<DrawnSprite>> drawn); // as window::show, with sprites::drawn
    void show_panel(const std::uint32_t* pixels, int width, int height);     // as window::show_panel
    void repaint();

    // The view of the track in the last picture, in pixels of the game. Only
    // for the thread that calls show.
    struct Track {
        bool shown = false;
        int left = 0, top = 0, width = 0, height = 0;
        float same = 0; // see ShownScene
    };
    Track track() const;
    // For the rows of a wide view, how the picture is spread, see finish.frag.
    static constexpr int wide_top = 19, wide_bottom = 409; // in pixels of the game
    // Something in front of the view, or a button beside it: top-down rows of
    // 0xAARRGGBB. Its place is in the window when the view is full, otherwise in
    // the picture with its wings, as it is before a wide view moves things. Null
    // takes it away.
    void show_bar(const std::uint32_t* pixels, int left, int top, int width, int height);

private:
    struct Work;
    Work* work_; // not deleted when the driver does not let go of the thread
};
