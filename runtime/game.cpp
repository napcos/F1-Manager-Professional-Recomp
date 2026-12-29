#include "game.hpp"
#include "game_memory.hpp"
#include "guest.hpp"
#include "recomp/attachment.hpp"

#include <stdexcept>
#include <vector>

std::uint8_t *game::code, *game::code_end, *game::data, *game::stack, *game::c_runtime, *game::sliders, *game::turn;
std::uint8_t *game::draw_normal, *game::draw_coloured, *game::draw_clipped, *game::draw_solid;
std::uint8_t *game::draw_ahead, *game::draw_ahead_too, *game::draw_ready, *game::draw_part;
const std::uint8_t* game::drivers;
std::uint32_t game::entry;

void game::load(std::istream& program) {
    using recomp::Attachment;
    const auto disc = Attachment::find(program, Attachment::disc);
    const auto found = disc.length ? Attachment::find(program, Attachment::game, disc.offset) : Attachment{};
    if (!found.length) throw std::runtime_error("This program has no game inside. Use the launcher to install the game.");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(found.length));
    program.seekg(static_cast<std::streamoff>(found.offset));
    if (!program.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read the converted game");
    const auto image = recomp::GameImage::read(bytes);
    place(image);
    code = guest_pointer(image.symbol("guest_code"));
    code_end = guest_pointer(image.symbol("guest_code_end"));
    data = guest_pointer(image.symbol("guest_data"));
    stack = guest_pointer(image.symbol("stack_start"));
    c_runtime = guest_pointer(image.symbol("guest_c_runtime"));
    sliders = guest_pointer(image.symbol("guest_sliders"));
    turn = guest_pointer(image.symbol("guest_turn"));
    draw_normal = guest_pointer(image.symbol("guest_draw_normal"));
    draw_coloured = guest_pointer(image.symbol("guest_draw_coloured"));
    draw_clipped = guest_pointer(image.symbol("guest_draw_clipped"));
    draw_solid = guest_pointer(image.symbol("guest_draw_solid"));
    draw_ahead = guest_pointer(image.symbol("guest_draw_ahead"));
    draw_ahead_too = guest_pointer(image.symbol("guest_draw_ahead_too"));
    draw_ready = guest_pointer(image.symbol("guest_draw_ready"));
    draw_part = guest_pointer(image.symbol("guest_draw_part"));
    drivers = guest_pointer(image.symbol("driver_table"));
    entry = image.symbol("guest_crt_start");
}
