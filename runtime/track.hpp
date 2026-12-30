#pragma once
#include "gpu.hpp"

#include <optional>

// The 3D view of the track, larger than the game shows it. Only for windows
// that Gpu draws, because only that has the view in more than 480x293 pixels.
//
// In "wide", the monitor on the game's screen reaches to the buttons on both
// sides, which move to the edges of the window. In "full", the view fills the
// window, with a bar below that works the game's own buttons. The game's
// camera sees more in both, so nothing is stretched. All functions belong to
// the game's thread; places are in pixels of the window.
namespace track {
enum class Size { original, wide, full };
void choose(Size size); // takes effect while the view is there
Size chosen();
bool full(); // whether it fills the window now

// After each picture. Adds to the layout what the view needs. True when the
// mouse now has another place in the game, although nobody moved it.
bool update(Gpu& gpu, Gpu::Layout& layout);
// Without Gpu there is nothing to show.
void close();

// Where the game should think that its mouse pointer is, for a mouse there.
struct Mouse {
    int x, y;             // in the window, as if nothing were wide
    bool in_view = false; // then in pixels of the game, and this is its place
};
Mouse mouse(); // where it was last in the window
std::optional<Mouse> take_mouse(int x, int y); // nothing when the game must not know
bool take_button(bool right, bool down);       // true when it was not for the game
bool take_key(unsigned scan_code, bool extended, bool down);
bool cursor(); // whether the system has to show its own pointer
}
