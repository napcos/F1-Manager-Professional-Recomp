#pragma once
#include "scenery.hpp"
#include "sprites.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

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
    };
    // Throws std::runtime_error where Vulkan cannot be used. Otherwise the
    // scenery, which may be null, is left unscaled from now on. Vulkan on the
    // processor is slower than drawing without it, so that is refused unless
    // "slow" allows it, for tests. The large images may be null too.
    Gpu(const System& system, std::shared_ptr<Scenery> scenery, std::shared_ptr<SpriteArt> sprites, bool slow);
    ~Gpu();
    const std::string& name() const; // of the graphics card
    bool failed() const;             // whether it stopped working

    // Where things go. All in pixels of the window.
    struct Layout {
        int window_width = 0, window_height = 0;
        int left = 0, top = 0, width = 0, height = 0; // of the game's picture
        int wing = 0;                                 // see Scenery::Place
        int filter = 0;                               // as window::Filter
        bool operator==(const Layout& o) const {
            return window_width == o.window_width && window_height == o.window_height && left == o.left && top == o.top && width == o.width &&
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

private:
    struct Work;
    Work* work_; // not deleted when the driver does not let go of the thread
};
