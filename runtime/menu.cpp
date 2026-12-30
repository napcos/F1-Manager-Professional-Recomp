#include "menu.hpp"

#include "canvas.hpp"
#include "cheats.hpp"
#include "input.hpp"
#include "recomp/language.hpp"
#include "snapshot.hpp"
#include "window.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using recomp::tr;
using recomp::with_marks;
namespace {
constexpr float panel_width = 960, panel_height = 720;
constexpr std::uint32_t orange = 0xffa81e, white = 0xffffff, grey = 0x8f88a8, lilac = 0xcfc4ff;
constexpr unsigned key_menu = 0x44; // F10
constexpr int places = 6;

struct Item {
    Box box;
    std::string label, value;
    std::function<void()> choose; // null: cannot be chosen
    std::function<void(int)> turn; // goes through the values; -1 or 1
    int place = -1;               // of a saved game, drawn with its picture
};

enum class Page { main, screen, view, cheats, money, save, load, quit, question };

bool open = false, dirty = false, menu_key_down = false, quit_after_save = false;
Page page = Page::main;
std::vector<Item> items;
int selected = 0;
std::string title, message;
bool message_is_error = false;
bool language_kept = true;
bool settings_kept = true; // those of the cheats, at the last change
window::Look look, chosen; // in use, and being chosen
int amount = 0;             // of money, being typed
bool typing = false;        // the first digit replaces the old amount
fs::path folder;
std::array<snapshot::Info, places> saves;
float scale = 1;
int left = 0, top = 0; // of the panel in the window

void show_page(Page next, int select = 0);

fs::path save_path(int place) { return folder / ("partita" + std::to_string(place + 1) + ".f1save"); }

// Screen settings
constexpr window::Size sizes[] = {{960, 720}, {1280, 720}, {1280, 800}, {1280, 960}, {1366, 768}, {1600, 900}, {1600, 1200},
                                  {1920, 1080}, {1920, 1200}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 2160}};

std::string size_name(window::Size size) {
    const float ratio = static_cast<float>(size.width) / static_cast<float>(size.height);
    const char* shape = "";
    constexpr struct {
        float ratio;
        const char* name;
    } shapes[] = {{4 / 3.f, " (4:3)"}, {1.6f, " (16:10)"}, {16 / 9.f, " (16:9)"}, {2.38f, " (21:9)"}};
    for (const auto& known : shapes)
        if (std::fabs(ratio - known.ratio) < 0.02f) shape = known.name;
    return std::to_string(size.width) + " x " + std::to_string(size.height) + shape;
}

void turn_size(int step) {
    const auto monitor = window::monitor();
    std::vector<window::Size> fitting;
    for (const auto& size : sizes)
        if (!monitor.width || (size.width <= monitor.width && size.height <= monitor.height)) fitting.push_back(size);
    if (fitting.empty()) return;
    const auto now = std::find_if(fitting.begin(), fitting.end(), [](auto s) { return s.width == chosen.size.width && s.height == chosen.size.height; });
    const int count = static_cast<int>(fitting.size());
    const int at = now == fitting.end() ? 0 : (static_cast<int>(now - fitting.begin()) + step + count) % count;
    chosen.size = fitting[static_cast<std::size_t>(at)];
}

void read_settings() {
    std::ifstream in(folder / "schermo.txt");
    std::string name;
    for (int value; in >> name >> value;) {
        if (name == "schermo_intero") look.fullscreen = value;
        else if (name == "larghezza") look.size.width = std::clamp(value, 320, 16384);
        else if (name == "altezza") look.size.height = std::clamp(value, 240, 16384);
        else if (name == "forma") look.shape = static_cast<window::Shape>(std::clamp(value, 0, 2));
        else if (name == "filtro") look.filter = static_cast<window::Filter>(std::clamp(value, 0, 2));
        else if (name == "vista_3d") look.view = static_cast<window::View>(std::clamp(value, 0, 2));
        else if (name == "ray_tracing") look.rays.on = value;
        else if (name == "ray_tracing_luce") look.rays.lights = value;
        else if (name == "ray_tracing_riflessi") look.rays.mirrors = value;
        else if (name == "ray_tracing_qualita") look.rays.quality = std::clamp(value, 0, 2);
        else if (name == "upscaling") look.enlarging.on = value;
        else if (name == "upscaling_modo") look.enlarging.mode = std::clamp(value, 0, enlarging::modes - 1);
    }
}

bool write_settings() {
    std::error_code error;
    fs::create_directories(folder, error);
    std::ofstream out(folder / "schermo.txt");
    out << "schermo_intero " << look.fullscreen << "\nlarghezza " << look.size.width << "\naltezza " << look.size.height
        << "\nforma " << static_cast<int>(look.shape) << "\nfiltro " << static_cast<int>(look.filter)
        << "\nvista_3d " << static_cast<int>(look.view) << "\nray_tracing " << look.rays.on << "\nray_tracing_luce " << look.rays.lights
        << "\nray_tracing_riflessi " << look.rays.mirrors << "\nray_tracing_qualita " << look.rays.quality
        << "\nupscaling " << look.enlarging.on << "\nupscaling_modo " << look.enlarging.mode << "\n";
    out.close();
    return !out.fail();
}

// Money
void change_amount(std::int64_t wanted) {
    amount = static_cast<int>(std::clamp<std::int64_t>(wanted, 0, cheats::most_money));
    show_page(Page::money);
}

// Digits of the main keys and of the numeric pad, or -1.
int digit(unsigned scan_code, bool extended) {
    if (scan_code >= 0x02 && scan_code <= 0x0b) return static_cast<int>(scan_code - 1) % 10;
    constexpr int pad[] = {7, 8, 9, -1, 4, 5, 6, -1, 1, 2, 3, 0};
    return !extended && scan_code >= 0x47 && scan_code <= 0x52 ? pad[scan_code - 0x47] : -1;
}

// Keys that edit the amount.
bool type_amount(unsigned scan_code, bool extended) {
    if (const int typed = digit(scan_code, extended); typed >= 0) {
        // A digit too many is ignored.
        const auto longer = (typing ? std::int64_t{amount} * 10 : 0) + typed;
        typing = true;
        if (longer <= cheats::most_money) change_amount(longer);
        return true;
    }
    if (scan_code != 0x0e) return false;
    typing = true;
    change_amount(amount / 10);
    return true;
}

// Actions
void say(const std::string& text, bool error = false) {
    message = text;
    message_is_error = error;
}

void close_menu() { open = false; }

void ask(const std::string& question, const std::string& yes, std::function<void()> action, Page back, int select) {
    page = Page::question;
    title = question;
    say("");
    items = {{{160, 240, 640, 76}, yes, "", std::move(action), nullptr}, {{160, 330, 640, 76}, tr("Annulla", "Cancel"), "", [=] { show_page(back, select); }, nullptr}};
    selected = 1;
}

void save(int place) {
    const auto problem = snapshot::save(save_path(place));
    if (problem.empty() && quit_after_save) std::exit(0);
    show_page(problem.empty() ? Page::main : Page::save, problem.empty() ? 0 : place);
    if (problem.empty()) say(tr("Partita salvata nella posizione ", "Game saved in place ") + std::to_string(place + 1));
    else say(problem, true);
}

void load(int place) {
    const auto problem = snapshot::load(save_path(place));
    if (problem.empty()) return close_menu();
    show_page(Page::load, place);
    say(problem, true);
}

// The pages with settings change a copy, until "Apply".
void start_choosing() {
    chosen = look;
    chosen.view = window::view(); // it also changes without this menu
}

void apply(int row) {
    look = chosen;
    window::change(look);
    show_page(page, row);
    if (write_settings()) say(tr("Impostazioni salvate", "Settings saved"));
    else say(tr("Impossibile salvare le impostazioni", "Cannot save the settings"), true);
}

void use_amount() {
    cheats::set_money(amount);
    show_page(Page::cheats);
    say(tr("Ora hai ", "You now have ") + with_marks(cheats::money()));
}

void go_back() {
    switch (page) {
    case Page::main: return close_menu();
    case Page::question: return items.back().choose();
    case Page::screen: return show_page(Page::main, 3);
    case Page::view: return show_page(Page::main, 4);
    case Page::cheats: return show_page(Page::main, 5);
    case Page::money: return show_page(Page::cheats);
    case Page::save: return quit_after_save ? show_page(Page::quit) : show_page(Page::main, 1);
    case Page::load: return show_page(Page::main, 2);
    case Page::quit: return show_page(Page::main, 7);
    }
}

void add_places(bool saving) {
    for (int i = 0; i < places; ++i) {
        const auto& info = saves[static_cast<std::size_t>(i)] = snapshot::inspect(save_path(i));
        Item item{{40.f + static_cast<float>(i % 3) * 300, 106.f + static_cast<float>(i / 3) * 236, 280, 224}, "", "", nullptr, nullptr, i};
        const auto number = std::to_string(i + 1);
        if (saving) {
            item.choose = [=] { save(i); };
            if (info.exists)
                item.choose = [=] { ask(tr("Sovrascrivere la partita ", "Overwrite game ") + number + "?", tr("Sovrascrivi", "Overwrite"), [=] { save(i); }, Page::save, i); };
        } else if (info.usable) {
            item.choose = [=] { ask(tr("Caricare la partita ", "Load game ") + number + tr("? Il gioco in corso va perso.", "? The current game will be lost."), tr("Carica", "Load"), [=] { load(i); }, Page::load, i); };
        }
        items.push_back(item);
    }
    items.push_back({{40, 584, 280, 60}, tr("Indietro", "Back"), "", go_back, nullptr});
}

void show_page(Page next, int select) {
    page = next;
    items.clear();
    say("");
    const bool tight = next == Page::screen || next == Page::view || next == Page::main || next == Page::cheats; // six rows or more
    const float height = next == Page::main ? 58 : next == Page::view ? 50 : tight ? 64 : 76; // eight rows there
    float y = tight ? 106 : 130;
    const auto row = [&](const std::string& label, const std::string& value, std::function<void()> choose, std::function<void(int)> turn = nullptr) {
        items.push_back({{100, y, 760, height}, label, value, std::move(choose), std::move(turn)});
        y += height + (next == Page::main ? 10.f : next == Page::view ? 8.f : tight ? 12.f : 16.f);
    };
    // A row with a value: the arrow keys go both ways, a click goes on to the next.
    const auto option = [&](const std::string& label, const std::string& value, std::function<void(int)> change) {
        const int at = static_cast<int>(items.size());
        const auto turn = [=](int step) {
            change(step);
            if (page == next) show_page(next, at);
        };
        row(label, value, [=] { turn(1); }, turn);
    };
    switch (page) {
    case Page::main:
        title = "F1 Manager Professional";
        quit_after_save = false;
        row(tr("Torna al gioco", "Back to the game"), "", close_menu);
        row(tr("Salva partita", "Save game"), "", [] { show_page(Page::save); });
        row(tr("Carica partita", "Load game"), "", [] { show_page(Page::load); });
        row(tr("Schermo", "Screen"), "", [] {
            start_choosing();
            show_page(Page::screen);
        });
        row(tr("Vista 3D", "3D view"), "", [] {
            start_choosing();
            show_page(Page::view);
        });
        row(tr("Trucchi", "Cheats"), "", [] { show_page(Page::cheats); });
        // In both languages, for those who do not know the present one.
        option("Lingua / Language", tr("Italiano", "English"), [](int) {
            recomp::language = recomp::language == recomp::Language::italian ? recomp::Language::english : recomp::Language::italian;
            language_kept = recomp::write_language(folder.parent_path());
        });
        if (!language_kept) say(tr("Attivo, ma non si riesce a ricordarlo per la prossima volta", "On, but it cannot be remembered for the next time"), true);
        language_kept = true;
        row(tr("Esci dal gioco", "Quit the game"), "", [] { show_page(Page::quit); });
        break;
    case Page::screen:
        title = tr("Schermo", "Screen");
        option(tr("Modalità", "Mode"), chosen.fullscreen ? tr("Schermo intero", "Full screen") : tr("Finestra", "Window"), [](int) { chosen.fullscreen = !chosen.fullscreen; });
        if (chosen.fullscreen) row(tr("Risoluzione", "Resolution"), tr("Quella del monitor", "The monitor's"), nullptr);
        else option(tr("Risoluzione", "Resolution"), size_name(chosen.size), turn_size);
        {
            // Without the scenery there is nothing to show on the sides.
            const char* names[] = {window::has_scenery() ? "Widescreen" : tr("Originale", "Original"), tr("Originale 4:3", "Original 4:3"), tr("Riempie lo schermo", "Fills the screen")};
            option(tr("Immagine", "Picture"), names[static_cast<int>(chosen.shape)],
                   [](int step) { chosen.shape = static_cast<window::Shape>((static_cast<int>(chosen.shape) + step + 3) % 3); });
        }
        {
            const char* names[] = {"HD", tr("Morbido", "Soft"), tr("Nessuno", "None")};
            option(tr("Filtro", "Filter"), names[static_cast<int>(chosen.filter)],
                   [](int step) { chosen.filter = static_cast<window::Filter>((static_cast<int>(chosen.filter) + step + 3) % 3); });
        }
        row(tr("Applica", "Apply"), "", [] { apply(4); });
        row(tr("Indietro", "Back"), "", go_back);
        say(window::graphics_card().empty() ? tr("Disegna il processore, senza Vulkan", "Drawn by the processor, without Vulkan") : tr("Disegna Vulkan: ", "Drawn by Vulkan: ") + window::graphics_card());
        break;
    case Page::view: {
        title = tr("Vista 3D della gara", "3D view of the race");
        const bool drawn = !window::graphics_card().empty(), usable = drawn && look.filter == window::Filter::hd;
        if (usable) {
            // Beside the screen there is only room with the scenery.
            const bool room = window::has_scenery() && look.shape == window::Shape::wide;
            const char* names[] = {tr("Originale", "Original"), room ? "Widescreen" : tr("Originale", "Original"), tr("Schermo intero", "Full screen")};
            option(tr("Dimensione", "Size"), names[static_cast<int>(chosen.view)], [=](int step) {
                do chosen.view = static_cast<window::View>((static_cast<int>(chosen.view) + step + 3) % 3);
                while (!room && chosen.view == window::View::original); // the same as wide then
            });
        } else {
            row(tr("Dimensione", "Size"), drawn ? tr("Originale, senza filtro HD", "Original, without the HD filter") : tr("Originale, senza Vulkan", "Original, without Vulkan"), nullptr);
        }
        const auto on_off = [](bool on) { return on ? tr("Sì", "Yes") : "No"; };
        const char* qualities[] = {tr("Bassa", "Low"), tr("Media", "Medium"), tr("Alta", "High")};
        if (usable && window::can_trace_rays()) {
            option("Ray tracing", on_off(chosen.rays.on), [](int) { chosen.rays.on = !chosen.rays.on; });
            const auto part = [&](const std::string& label, const std::string& value, std::function<void(int)> change) {
                if (chosen.rays.on) option(label, value, std::move(change));
                else row(label, value, nullptr);
            };
            part(tr("Luci e ombre", "Light and shadows"), on_off(chosen.rays.lights), [](int) { chosen.rays.lights = !chosen.rays.lights; });
            part(tr("Riflessi", "Reflections"), on_off(chosen.rays.mirrors), [](int) { chosen.rays.mirrors = !chosen.rays.mirrors; });
            part(tr("Qualità ray tracing", "Ray tracing quality"), qualities[chosen.rays.quality], [](int step) { chosen.rays.quality = (chosen.rays.quality + step + 3) % 3; });
        } else {
            row("Ray tracing", !drawn ? tr("Non disponibile, senza Vulkan", "Not available, without Vulkan")
                               : window::can_trace_rays() ? tr("Non disponibile, senza filtro HD", "Not available, without the HD filter")
                                                          : tr("Non disponibile su questa scheda", "Not available on this graphics card"), nullptr);
        }
        {
            const auto found = window::enlarger();
            const auto kind = found.kind;
            const auto state = found.state;
            using enlarging::State;
            const bool fsr = kind == enlarging::Kind::fsr;
            const char* const label = tr("Upscaling AI", "AI upscaling");
            if (usable && state == State::ready) {
                option(label, !chosen.enlarging.on ? "No" : found.name, [](int) { chosen.enlarging.on = !chosen.enlarging.on; });
                const char* modes[enlarging::modes] = {tr("Qualità", "Quality"), tr("Bilanciato", "Balanced"), tr("Prestazioni", "Performance"),
                                                       tr("Ultra prestazioni", "Ultra performance"), tr("Nativa", "Native")};
                const std::string mode = fsr ? tr("Modalità FSR", "FSR mode") : tr("Modalità DLSS", "DLSS mode");
                if (chosen.enlarging.on) option(mode, modes[chosen.enlarging.mode], [](int step) { chosen.enlarging.mode = (chosen.enlarging.mode + step + enlarging::modes) % enlarging::modes; });
                else row(mode, modes[chosen.enlarging.mode], nullptr);
            } else {
                const char* why = tr("Non disponibile su questa scheda", "Not available on this graphics card");
                if (!drawn) why = tr("Non disponibile, senza Vulkan", "Not available, without Vulkan");
                else if (state == State::other_system) why = tr("FSR 4 c'è solo per Windows", "FSR 4 is only for Windows");
                else if (state == State::not_built) why = tr("DLSS manca in questa versione", "This version has no DLSS");
                else if (state == State::not_installed) why = fsr ? tr("FSR 4 da scaricare nel launcher", "Download FSR 4 in the launcher") : tr("DLSS da scaricare nel launcher", "Download DLSS in the launcher");
                else if (state == State::failed) why = fsr ? tr("FSR non parte con questo driver", "FSR does not start with this driver") : tr("DLSS non parte con questo driver", "DLSS does not start with this driver");
                else if (state == State::ready) why = tr("Non disponibile, senza filtro HD", "Not available, without the HD filter");
                row(label, why, nullptr);
            }
        }
        const int apply_at = static_cast<int>(items.size());
        row(tr("Applica", "Apply"), "", [=] { apply(apply_at); });
        row(tr("Indietro", "Back"), "", go_back);
        say(drawn ? tr("Disegna Vulkan: ", "Drawn by Vulkan: ") + window::graphics_card() : tr("Disegna il processore, senza Vulkan", "Drawn by the processor, without Vulkan"));
        if (const auto found = window::enlarger(); drawn && found.state == enlarging::State::failed) say(found.why, true);
        else if (drawn && found.dlss == enlarging::State::not_built) say(tr("FSR al posto di DLSS, che manca in questa versione del gioco.", "FSR instead of DLSS, which this version of the game lacks."));
        else if (drawn && found.dlss == enlarging::State::not_installed) say(tr("FSR al posto di DLSS, che è da scaricare nel launcher.", "FSR instead of DLSS, which you can download in the launcher."));
        break;
    }
    case Page::cheats: {
        title = tr("Trucchi", "Cheats");
        const auto edit = [] {
            amount = std::clamp(cheats::money(), 0, cheats::most_money);
            typing = false;
            show_page(Page::money);
        };
        if (cheats::in_game()) row(tr("Soldi", "Money"), with_marks(cheats::money()), edit);
        else row(tr("Soldi", "Money"), tr("Prima scegli una squadra", "Choose a team first"), nullptr);
        const auto cheat = [&](const std::string& label, const char* on, bool cheats::Switches::*value) {
            option(label, cheats::switches().*value ? on : "No", [=](int) {
                auto wanted = cheats::switches();
                wanted.*value = !(wanted.*value);
                settings_kept = cheats::change(wanted);
            });
        };
        cheat(tr("Sviluppo istantaneo", "Instant development"), tr("Sì", "Yes"), &cheats::Switches::instant_design);
        cheat(tr("Produzione istantanea", "Instant production"), tr("Sì", "Yes"), &cheats::Switches::instant_production);
        cheat(tr("Esperienza componenti", "Component experience"), tr("Massima e infinita", "Highest and endless"), &cheats::Switches::endless_experience);
        cheat(tr("Morale dei piloti", "Driver morale"), tr("Sempre al massimo", "Always highest"), &cheats::Switches::happy_drivers);
        cheat(tr("Morale dello staff", "Staff morale"), tr("Sempre al massimo", "Always highest"), &cheats::Switches::happy_staff);
        row(tr("Indietro", "Back"), "", go_back);
        if (!settings_kept) say(tr("Attivo, ma non si riesce a ricordarlo per la prossima volta", "On, but it cannot be remembered for the next time"), true);
        settings_kept = true;
        break;
    }
    case Page::money:
        title = tr("Quanti soldi vuoi?", "How much money do you want?");
        row(tr("Soldi", "Money"), with_marks(amount), use_amount, [](int step) {
            typing = false;
            change_amount(std::int64_t{amount} + step * 1'000'000);
        });
        row(tr("Conferma", "Confirm"), "", use_amount);
        row(tr("Annulla", "Cancel"), "", go_back);
        break;
    case Page::save:
        title = tr("Salva partita", "Save game");
        add_places(true);
        break;
    case Page::load:
        title = tr("Carica partita", "Load game");
        add_places(false);
        break;
    case Page::quit:
        title = tr("Uscire dal gioco?", "Quit the game?");
        row(tr("Salva ed esci", "Save and quit"), "", [] {
            quit_after_save = true;
            show_page(Page::save);
        });
        row(tr("Esci senza salvare", "Quit without saving"), "", [] { std::exit(0); });
        row(tr("Annulla", "Cancel"), "", [] { show_page(Page::main, 7); });
        break;
    case Page::question:
        break;
    }
    selected = std::clamp(select, 0, static_cast<int>(items.size()) - 1);
    while (!items[static_cast<std::size_t>(selected)].choose) selected = (selected + 1) % static_cast<int>(items.size());
    dirty = true;
}

// Drawing
void draw_place(Canvas& canvas, const Item& item, bool active) {
    const auto& info = saves[static_cast<std::size_t>(item.place)];
    const auto& b = item.box;
    canvas.fill({b.x - 3, b.y - 3, b.w + 6, b.h + 6}, active ? orange : 0x3a2f63, active ? orange : 0x3a2f63, 9);
    canvas.fill(b, 0x2a1f55, 0x1b1440, 7);
    const Box picture{b.x + 24, b.y + 8, 232, 174};
    if (info.thumbnail.empty()) canvas.fill(picture, 0x120d2c, 0x120d2c);
    else canvas.picture(info.thumbnail, snapshot::thumbnail_width, snapshot::thumbnail_height, picture);
    std::string text = tr("Vuota", "Empty");
    if (info.exists) {
        char date[48];
        std::snprintf(date, sizeof date, "%s", tr("Danneggiata", "Damaged"));
        if (!info.thumbnail.empty()) std::strftime(date, sizeof date, info.usable ? "%d/%m/%Y  %H:%M" : tr("%d/%m  altra versione", "%d/%m  other version"), std::localtime(&info.time));
        text = date;
    }
    const bool dim = !item.choose;
    const float y = b.y + b.h - 21;
    canvas.text(std::to_string(item.place + 1), b.x + 24, y, 17, dim ? grey : orange);
    canvas.text(text, b.x + 46, y, 15, dim ? grey : active ? white : lilac);
}

void draw_row(Canvas& canvas, const Item& item, bool active) {
    const auto& b = item.box;
    const bool dim = !item.choose;
    if (active) canvas.fill({b.x - 3, b.y - 3, b.w + 6, b.h + 6}, orange, orange, b.h / 2 + 3);
    canvas.fill(b, active ? 0x7a4be0 : dim ? 0x241c42 : 0x43289a, active ? 0x5a2bb8 : dim ? 0x1d1638 : 0x2f1a72, b.h / 2);
    const float y = b.y + b.h / 2, size = 25;
    canvas.text(item.label, b.x + 38, y, size, dim ? grey : active ? white : lilac);
    if (item.value.empty()) return;
    const float width = Canvas::text_width(item.value, 21);
    canvas.text(item.value, b.x + b.w - 62 - width, y, 21, dim ? grey : orange);
    if (!item.turn) return;
    canvas.text("‹", b.x + b.w - 86 - width, y, 21, active ? white : lilac);
    canvas.text("›", b.x + b.w - 46, y, 21, active ? white : lilac);
}

void draw() {
    const auto size = window::size();
    scale = 0.94f * std::min(static_cast<float>(size.width) / panel_width, static_cast<float>(size.height) / panel_height);
    const int width = std::max(static_cast<int>(panel_width * scale), 1), height = std::max(static_cast<int>(panel_height * scale), 1);
    left = (size.width - width) / 2;
    top = (size.height - height) / 2;
    Canvas canvas(width, height, scale);
    canvas.fill({0, 0, panel_width, panel_height}, orange, 0x7a3fe0);
    canvas.fill({3, 3, panel_width - 6, panel_height - 6}, 0x1a1236, 0x0b0819);
    const float title_width = Canvas::text_width(title, 32);
    canvas.text(title, 40, 54, title_width > panel_width - 80 ? 32 * (panel_width - 80) / title_width : 32, orange);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const bool active = static_cast<int>(i) == selected;
        if (items[i].place >= 0) draw_place(canvas, items[i], active);
        else draw_row(canvas, items[i], active);
    }
    const std::string help = page == Page::money ? tr("Scrivi la cifra e premi Invio. Con le frecce cambia di un milione. Esc: annulla.", "Type the amount and press Enter. The arrows change it by a million. Esc: cancel.")
                                                 : tr("Frecce e Invio, oppure il mouse. Esc: indietro. F10: torna al gioco.", "Arrows and Enter, or the mouse. Esc: back. F10: back to the game.");
    canvas.text(message.empty() ? help : message, 40, 682, 17,
                message.empty() ? grey : message_is_error ? 0xff6a5e : 0x8df29a);
    window::show_panel(canvas.pixels(), width, height);
}

// The nearest item in the direction of an arrow key.
void move_selection(int dx, int dy) {
    const auto centre = [](const Box& b) { return std::pair{b.x + b.w / 2, b.y + b.h / 2}; };
    const auto [x, y] = centre(items[static_cast<std::size_t>(selected)].box);
    float best = 1e9f;
    int found = selected;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!items[i].choose || static_cast<int>(i) == selected) continue;
        const auto [ix, iy] = centre(items[i].box);
        const float along = (ix - x) * static_cast<float>(dx) + (iy - y) * static_cast<float>(dy);
        const float across = std::fabs((ix - x) * static_cast<float>(dy)) + std::fabs((iy - y) * static_cast<float>(dx));
        if (along < 10 || along + across * 2 >= best) continue;
        // A row further down counts even when it is off to the side, but one beside it only on the same line.
        if (dx && across > 60) continue;
        best = along + across * 2;
        found = static_cast<int>(i);
    }
    selected = found;
}

void press(unsigned scan_code) {
    const auto item = items[static_cast<std::size_t>(selected)]; // a copy: actions replace the list
    dirty = true;
    switch (scan_code) {
    case 0x01: return go_back();
    case 0x1c: case 0x39: return item.choose();
    case 0x48: return move_selection(0, -1);
    case 0x50: return move_selection(0, 1);
    case 0x4b: return item.turn ? item.turn(-1) : move_selection(-1, 0);
    case 0x4d: return item.turn ? item.turn(1) : move_selection(1, 0);
    }
}

int item_at(int x, int y) {
    const float px = static_cast<float>(x - left) / scale, py = static_cast<float>(y - top) / scale;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].choose && items[i].box.contains(px, py)) return static_cast<int>(i);
    return -1;
}
}

void menu::start(const fs::path& where, const Wanted& wanted) {
    folder = where;
    cheats::start(folder / "trucchi.txt");
    read_settings();
    look.fullscreen = wanted.fullscreen.value_or(look.fullscreen);
    look.shape = wanted.shape.value_or(look.shape);
    look.filter = wanted.filter.value_or(look.filter);
    recomp::read_language(folder.parent_path());
    window::change(look);
}

void menu::run_if_open() {
    if (!open) return;
    input::release_all();
    show_page(Page::main);
    auto drawn = window::size();
    while (open) {
        const auto now = window::size();
        if (now.width != drawn.width || now.height != drawn.height) dirty = true;
        if (dirty) {
            dirty = false;
            drawn = now;
            draw();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        window::handle_events();
    }
    items.clear();
    window::show_panel(nullptr, 0, 0);
}

bool menu::take_key(unsigned scan_code, bool extended, bool down) {
    if (scan_code == key_menu && !extended) {
        if (down && !menu_key_down) open = !open;
        menu_key_down = down;
        return true;
    }
    if (!open || !down) return false; // the game may still wait for a key to be let go
    if (page == Page::money && type_amount(scan_code, extended)) return true;
    if (!items.empty()) press(scan_code);
    return true;
}

bool menu::take_mouse(int x, int y) {
    if (!open) return false;
    const int at = item_at(x, y);
    if (at >= 0 && at != selected) {
        selected = at;
        dirty = true;
    }
    return true;
}

bool menu::take_button(bool right, bool down, int x, int y) {
    if (!open || !down) return false;
    if (right) {
        if (!items.empty()) press(0x01);
        return true;
    }
    if (const int at = item_at(x, y); at >= 0) {
        const auto item = items[static_cast<std::size_t>(at)];
        selected = at;
        dirty = true;
        const float px = static_cast<float>(x - left) / scale;
        // The arrow on the left of a value goes back.
        if (item.turn) item.turn(px > item.box.x + item.box.w - 100 - Canvas::text_width(item.value, 21) &&
                                 px < item.box.x + item.box.w - 62 - Canvas::text_width(item.value, 21) ? -1 : 1);
        else item.choose();
    }
    return true;
}
