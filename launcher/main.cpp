// The launcher: asks for the user's disc, converts and installs the game, and
// starts it. All of our code is in this one program, none of the game's is.
#include "canvas.hpp"
#include "command_line.hpp"
#include "desktop.hpp"
#include "download.hpp"
#include "upscalers.hpp"
#include "drawing.hpp"
#include "edition.hpp"
#include "editor_page.hpp"
#include "installation.hpp"
#include "payload.hpp"
#include "recomp/language.hpp"
#include "recomp/launcher_link.hpp"
#include "tools.hpp"
#include "update.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using recomp::tr;
namespace {
using Clock = std::chrono::steady_clock;
constexpr float width = 960, height = 660;
constexpr char game_name[] = "F1 Manager Professional";
const desktop::FileType disc_type{{"Immagine del CD", "CD image"}, {"iso", "cue", "bin"}}, backgrounds_type{{"Grafica HD", "HD graphics"}, {"dat"}}, films_type{{"Filmati HD", "HD films"}, {"dat"}};
constexpr float cards[] = {122, 220, 318, 416}; // on the setup page

// Started by another launcher, everything stays in the folder that it gives.
fs::path settings_folder() {
    const auto data = installation::data_folder();
    return data.empty() ? desktop::settings_folder() : data / "launcher";
}

bool is_file(const fs::path& path) {
    std::error_code error;
    return !path.empty() && fs::is_regular_file(path, error);
}
bool is_folder(const fs::path& path) {
    std::error_code error;
    return !path.empty() && fs::is_directory(path, error);
}

enum class Page { home, setup, browse, working, failed, licenses, editor, downloading, upscaling, checking, offer };
enum class Download { graphics, films, launcher };

struct Item {
    Box box;
    std::string label;
    std::function<void()> choose; // null: cannot be chosen
    float size = 20;
    bool strong = false; // the usual next step
};

// One thing that the user chooses.
struct Choice {
    fs::path path;
    std::string note; // what was found
    bool good = false;
};

class Launcher : public desktop::Listener, public EditorPage::Host {
public:
    void run(bool updated, const fs::path& game); // the game whose editor to open, if any

    void moved(int x, int y) override;
    void clicked(int x, int y) override;
    void released() override;
    void turned(int steps) override;
    void pressed(desktop::Key key) override;
    void typed(const std::string& text) override;
    void dropped(const fs::path& file) override;
    void closed() override;

private:
    Page page_ = Page::setup, asked_ = Page::setup; // the page that a file is chosen for
    std::vector<Item> items_;
    int selected_ = -1;
    bool dirty_ = true, end_ = false;
    float scale_ = 1;
    int left_ = 0, top_ = 0;

    Choice disc_, backgrounds_, films_, folder_;
    Edition edition_ = Edition::italian; // of the disc
    fs::path downloaded_;                // the graphics, when they were for that edition
    fs::path installed_; // the program, when there is one
    std::vector<fs::path> folders_; // all that a game was installed to
    std::string message_;

    // The browser, for systems without file dialogs
    fs::path place_;
    struct Entry {
        fs::path path;
        bool folder;
    };
    std::vector<Entry> entries_;
    std::size_t first_ = 0;
    const desktop::FileType* wanted_ = nullptr; // null: a folder
    std::function<void(const fs::path&)> found_;
    fs::path last_choice_; // of the editor

    std::unique_ptr<EditorPage> editor_;

    // The installation or the download, on a thread of its own
    std::thread worker_;
    std::atomic<bool> cancel_{false}, finished_{false};
    std::mutex mutex_;
    install::Progress progress_{};
    Clock::time_point step_start_;
    std::string error_;
    bool has_music_ = false;
    std::atomic<std::uint64_t> received_{0}, expected_{0};
    const upscalers::Upscaler* fetched_ = nullptr; // what is downloaded; null: what getting_ says
    Download getting_ = Download::graphics;

    // Updates. The games are made again one after the other, each of the disc
    // that is inside it.
    std::optional<release::Release> release_; // a newer launcher
    fs::path new_launcher_;
    struct NoteLine {
        std::string text;
        float x, size;
        std::uint32_t colour;
    };
    std::vector<NoteLine> notes_; // what is new, as it is on the page
    bool outdated_ = false, updating_ = false, updated_ = false;
    bool just_installed_ = false;
    Clock::time_point game_start_;
    std::vector<fs::path> waiting_; // the first is being updated
    std::string update_errors_;
    float shown_progress_ = -1;

    void show(Page page);
    void build_items();
    void draw();
    void draw_setup(Canvas& canvas);
    void draw_browser(Canvas& canvas);
    void draw_working(Canvas& canvas);
    void draw_item(Canvas& canvas, const Item& item, bool active);

    void read_settings();
    void write_settings();
    void ask(const std::string& title, const desktop::FileType* type, const Choice& now, std::function<void(const fs::path&)> found);
    void browse(const fs::path& place);
    void set_disc(const fs::path& file);
    void set_backgrounds(const fs::path& file);
    void set_films(const fs::path& file);
    void set_folder(const fs::path& folder);
    void start_installation();
    void finish_installation();
    void start_download(bool films);
    void finish_download();
    void check_for_updates();
    void finish_check();
    void lay_out_notes();
    void draw_offer(Canvas& canvas);
    void start_launcher_update();
    void finish_launcher_update();
    void update_games();
    void update_next();
    void finish_update(const std::string& error);
    void find_outdated();
    void start_worker(Page page, std::function<void()> work);
    void fail(const std::string& error);
    Page start_page() const { return installed_.empty() ? Page::setup : Page::home; }
    bool uses(install::Step step) const; // whether the installation has this step
    void draw_download(Canvas& canvas);
    void start_upscaler(const upscalers::Upscaler& upscaler);
    void draw_upscalers(Canvas& canvas);
    void play();
    void not_started();
    void follow_game();
    void remember(const fs::path& game);
    void edit();
    void change_language();
    void choose(const std::string& title, const desktop::FileType* type, std::function<void(const fs::path&)> found) override;
    void leave_editor(bool quit) override;
    float progress();
};

// Settings: one path on each line, after its name
void Launcher::read_settings() {
    recomp::language = recomp::system_language();
    std::ifstream in(settings_folder() / "launcher.txt", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        const auto at = line.find('=');
        if (at == std::string::npos) continue;
        const auto name = line.substr(0, at);
        const auto path = fs::u8path(line.substr(at + 1));
        if (name == "gioco") folder_.path = path;
        if (name == "installato") folders_.push_back(path);
        if (name == "lingua") recomp::language = recomp::language_of(line.substr(at + 1));
        if (name == "disco" && is_file(path)) set_disc(path);
        if (name == "grafica" && is_file(path)) set_backgrounds(path);
        if (name == "filmati" && is_file(path)) set_films(path);
    }
    if (const auto folder = installation::game_folder(); !folder.empty()) folder_.path = folder;
    if (folder_.path.empty()) set_folder(desktop::usual_install_folder() / game_name);
    else set_folder(folder_.path);
    if (!is_file(backgrounds_.path)) set_backgrounds(desktop::own_folder() / "f1-hd.dat");
    if (!is_file(films_.path)) set_films(desktop::own_folder() / install::films_name);
    if (is_file(folder_.path / install::program_name)) installed_ = folder_.path / install::program_name;
    find_outdated();
}

// Also notes the folder of a game that an older launcher installed.
void Launcher::find_outdated() {
    if (!installed_.empty() && std::find(folders_.begin(), folders_.end(), installed_.parent_path()) == folders_.end()) folders_.push_back(installed_.parent_path());
    outdated_ = std::any_of(folders_.begin(), folders_.end(), [](const auto& folder) { return is_file(folder / install::program_name) && !install::is_current(folder, {}, {}, {}); });
}

void Launcher::write_settings() {
    std::error_code ignored;
    fs::create_directories(settings_folder(), ignored);
    std::ofstream out(settings_folder() / "launcher.txt", std::ios::binary);
    out << "lingua=" << recomp::language_code() << "\ngioco=" << folder_.path.u8string() << "\ndisco=" << disc_.path.u8string() << "\ngrafica=" << backgrounds_.path.u8string() << "\nfilmati=" << films_.path.u8string() << "\n";
    for (const auto& folder : folders_) out << "installato=" << folder.u8string() << "\n";
}

// Choices
void Launcher::set_disc(const fs::path& file) {
    disc_ = {file, "", false};
    try {
        DiscSource disc(file);
        const auto edition = recognize(disc).edition;
        const bool italian = edition == Edition::italian;
        if (edition != edition_ && !downloaded_.empty() && backgrounds_.path == downloaded_) backgrounds_ = {};
        edition_ = edition;
        const auto tracks = disc.audio().size();
        has_music_ = tracks != 0;
        disc_.note = italian ? tr("Disco italiano, ", "Italian disc, ") : tr("Disco inglese, ", "English disc, ");
        disc_.note += tracks ? tr("con ", "with ") + std::to_string(tracks) + (tracks == 1 ? tr(" traccia", " track") : tr(" tracce", " tracks")) + tr(" di musica", " of music") : tr("senza musica", "without music");
        disc_.good = true;
    } catch (const std::exception& e) {
        disc_.note = e.what();
    }
    // Often in the same folder.
    for (const char* name : {edition_ == Edition::english ? "f1-hd-english.dat" : install::backgrounds_name, install::backgrounds_name})
        if (disc_.good && !backgrounds_.good) set_backgrounds(file.parent_path() / name);
    if (disc_.good && !films_.good) set_films(file.parent_path() / install::films_name);
}

void Launcher::set_backgrounds(const fs::path& file) {
    if (!is_file(file)) {
        backgrounds_ = {};
        return;
    }
    backgrounds_ = {file, tr("Grafica HD riconosciuta", "HD graphics recognised"), true};
    try {
        install::check_backgrounds(file);
    } catch (const std::exception& e) {
        backgrounds_.note = e.what();
        backgrounds_.good = false;
    }
}

void Launcher::set_films(const fs::path& file) {
    if (!is_file(file)) {
        films_ = {};
        return;
    }
    films_ = {file, tr("Filmati HD riconosciuti", "HD films recognised"), true};
    try {
        install::check_films(file);
    } catch (const std::exception& e) {
        films_.note = e.what();
        films_.good = false;
    }
}

void Launcher::set_folder(const fs::path& folder) {
    std::error_code error;
    auto path = folder;
    const bool has_game = is_file(path / install::program_name);
    // The game gets a folder of its own.
    if (!has_game && is_folder(path) && !fs::is_empty(path, error) && path.filename() != game_name && path != installation::game_folder() && path != folder_.path) path /= game_name;
    folder_ = {path, is_file(path / install::program_name) ? tr("Il gioco c'è già: verrà aggiornato, i salvataggi restano", "The game is already here: it will be updated, saved games stay") : tr("Verrà creata se non esiste", "Will be created if it does not exist"), true};
}

void Launcher::ask(const std::string& title, const desktop::FileType* type, const Choice& now, std::function<void(const fs::path&)> found) {
    asked_ = page_;
    auto start = now.path;
    while (!start.empty() && !is_folder(start) && start != start.parent_path()) start = start.parent_path();
    if (!is_folder(start)) start = desktop::home();
    fs::path chosen;
    const auto answer = type ? desktop::choose_file(title, *type, start, chosen) : desktop::choose_folder(title, start, chosen);
    if (answer == desktop::Answer::chosen) found(chosen);
    if (answer != desktop::Answer::unavailable) return show(asked_);
    wanted_ = type;
    found_ = std::move(found);
    message_ = title;
    browse(start);
}

void Launcher::browse(const fs::path& place) {
    std::vector<Entry> entries;
    std::error_code error;
    for (auto it = fs::directory_iterator(place, fs::directory_options::skip_permission_denied, error); !error && it != fs::directory_iterator(); it.increment(error)) {
        const auto name = it->path().filename().u8string();
        if (name[0] == '.') continue;
        std::error_code ignored;
        const bool folder = it->is_directory(ignored);
        auto extension = it->path().extension().u8string();
        for (auto& c : extension) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        const auto fits = [&] {
            return wanted_ && std::any_of(wanted_->extensions.begin(), wanted_->extensions.end(), [&](const auto& e) { return extension == "." + e; });
        };
        if (folder || fits()) entries.push_back({it->path(), folder});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.folder != b.folder ? a.folder : a.path.filename() < b.path.filename(); });
    if (place.has_parent_path() && place.parent_path() != place) entries.insert(entries.begin(), {place.parent_path(), true});
    place_ = place;
    entries_ = std::move(entries);
    first_ = 0;
    show(Page::browse);
}

// Installation
void Launcher::start_installation() {
    if (!disc_.good || !folder_.good || (!backgrounds_.path.empty() && !backgrounds_.good) || (!films_.path.empty() && !films_.good)) return;
    write_settings();
    updating_ = updated_ = just_installed_ = false;
    progress_ = {install::Step::check, -1};
    step_start_ = Clock::now();
    start_worker(Page::working, [this, disc = disc_.path, backgrounds = backgrounds_.path, films = films_.path, folder = folder_.path] {
        installation::run(disc, backgrounds, films, folder, [this](install::Progress progress) {
            const std::lock_guard lock(mutex_);
            if (progress.step != progress_.step) step_start_ = Clock::now();
            progress_ = progress;
        }, cancel_);
    });
}

void Launcher::start_worker(Page page, std::function<void()> work) {
    cancel_ = finished_ = false;
    error_.clear();
    shown_progress_ = -1;
    fetched_ = nullptr;
    show(page);
    worker_ = std::thread([this, work = std::move(work)] {
        try {
            work();
        } catch (const std::exception& e) {
            error_ = e.what();
        }
        finished_ = true;
    });
}

void Launcher::fail(const std::string& error) {
    error_ = error;
    show(Page::failed);
}

bool Launcher::uses(install::Step step) const {
    if (step == install::Step::music) return has_music_ && !updating_;
    if (step == install::Step::backgrounds) return backgrounds_.good && !updating_;
    if (step == install::Step::films) return films_.good && !updating_;
    return true;
}

void Launcher::finish_installation() {
    worker_.join();
    finished_ = false;
    if (updating_) return finish_update(error_);
    if (cancel_) {
        if (end_) return;
        set_folder(folder_.path);
        return show(Page::setup);
    }
    if (!error_.empty()) return show(Page::failed);
    installed_ = folder_.path / install::program_name;
    set_folder(folder_.path);
    find_outdated();
    write_settings();
    remember(installed_.parent_path());
    just_installed_ = true;
    show(Page::home);
}

// Right into the game's folder, which saves a copy, and gives a game that is
// already there the new graphics or films at once.
void Launcher::start_download(bool films) {
    if ((!films && !disc_.good) || !folder_.good) return;
    updating_ = false;
    getting_ = films ? Download::films : Download::graphics;
    received_ = expected_ = 0;
    start_worker(Page::downloading, [this, films, edition = edition_, folder = folder_.path] {
        const auto report = [this](std::uint64_t done, std::uint64_t all) { expected_ = all, received_ = done; };
        if (films) download::films(folder, report, cancel_);
        else download::backgrounds(edition, folder, report, cancel_);
    });
}

// Into the installed game, which works the same without it.
void Launcher::start_upscaler(const upscalers::Upscaler& upscaler) {
    cancel_ = finished_ = false;
    error_.clear();
    received_ = expected_ = 0;
    fetched_ = &upscaler;
    show(Page::downloading);
    worker_ = std::thread([this, &upscaler, game = installed_.parent_path()] {
        try {
            upscalers::install(upscaler, game, [this](std::uint64_t done, std::uint64_t all) { expected_ = all, received_ = done; }, cancel_);
        } catch (const std::exception& e) {
            error_ = e.what();
        }
        finished_ = true;
    });
}

void Launcher::finish_download() {
    worker_.join();
    finished_ = false;
    if (fetched_) return show(cancel_ || error_.empty() ? Page::upscaling : Page::failed);
    if (getting_ == Download::launcher) return finish_launcher_update();
    if (updating_) return finish_update(error_);
    if (cancel_) return show(Page::setup);
    if (!error_.empty()) return show(Page::failed);
    if (getting_ == Download::films) {
        set_films(folder_.path / install::films_name);
        if (films_.good) films_.note = tr("Filmati HD scaricati", "HD films downloaded");
        write_settings();
        return show(Page::setup);
    }
    downloaded_ = folder_.path / install::backgrounds_name;
    set_backgrounds(downloaded_);
    if (backgrounds_.good) backgrounds_.note = edition_ == Edition::italian ? tr("Grafica HD italiana scaricata", "Italian HD graphics downloaded") : tr("Grafica HD inglese scaricata", "English HD graphics downloaded");
    write_settings();
    show(Page::setup);
}

// Updates
void Launcher::check_for_updates() {
    release_.reset();
    start_worker(Page::checking, [this] { release_ = update::find(cancel_); });
}

void Launcher::finish_check() {
    worker_.join();
    finished_ = false;
    if (cancel_) return show(start_page());
    first_ = 0;
    show(error_.empty() ? Page::offer : Page::failed);
}

void Launcher::lay_out_notes() {
    notes_.clear();
    if (!release_) return;
    const auto add = [&](const std::string& text, float x, float size, std::uint32_t colour) {
        for (const auto& line : wrap(text, size, 860 - x, 1000)) notes_.push_back({line, x, size, colour});
    };
    for (const auto& notes : release_->notes) {
        if (!notes_.empty()) notes_.push_back({"", 0, 0, 0});
        add(tr("Versione ", "Version ") + notes.version, 64, 21, orange);
        const auto lines = release::whats_new(notes.text, recomp::language == recomp::Language::italian);
        if (lines.empty()) add(tr("Questa versione non dice che cosa cambia.", "This version does not say what changes."), 64, 17, grey);
        for (const auto& line : lines) {
            const auto first = notes_.size();
            if (line.kind == release::Line::heading) add(line.words, 64, 19, white);
            else add(line.words, line.kind == release::Line::point ? 84.f : 64.f, 17, lilac);
            if (line.kind == release::Line::point) notes_[first].text = "\x01" + notes_[first].text; // drawn as a dot
        }
    }
}

void Launcher::start_launcher_update() {
    getting_ = Download::launcher;
    received_ = expected_ = 0;
    start_worker(Page::downloading, [this] {
        new_launcher_ = update::install(*release_, [this](std::uint64_t done, std::uint64_t all) { expected_ = all, received_ = done; }, cancel_);
    });
}

// The new launcher goes on with the games.
void Launcher::finish_launcher_update() {
    if (!error_.empty()) return cancel_ ? show(start_page()) : show(Page::failed);
    write_settings();
    if (desktop::start_program(new_launcher_, {}, {update::after_option})) {
        end_ = true;
        return;
    }
    update::undo();
    fail(tr("Il nuovo launcher non parte, quindi resta questo.", "The new launcher does not start, so this one stays."));
}

void Launcher::update_games() {
    waiting_.clear();
    update_errors_.clear();
    for (const auto& folder : folders_)
        if (is_file(folder / install::program_name) && !install::is_current(folder, {}, {}, {})) waiting_.push_back(folder);
    update_next();
}

void Launcher::update_next() {
    if (!waiting_.empty()) {
        updating_ = true;
        progress_ = {install::Step::check, -1};
        step_start_ = Clock::now();
        return start_worker(Page::working, [this, folder = waiting_.front()] {
            installation::run(folder / install::program_name, {}, {}, folder, [this](install::Progress progress) {
                const std::lock_guard lock(mutex_);
                if (progress.step != progress_.step) step_start_ = Clock::now();
                progress_ = progress;
            }, cancel_);
        });
    }
    const bool any = updating_;
    updating_ = false;
    find_outdated();
    write_settings();
    if (!update_errors_.empty()) return fail(update_errors_);
    updated_ = any;
    if (any)
        for (const auto& folder : folders_) remember(folder);
    show(start_page());
}

// After the game itself, and again after its graphics.
void Launcher::finish_update(const std::string& error) {
    const auto folder = waiting_.front();
    if (cancel_ && page_ == Page::working) {
        waiting_.clear();
        updating_ = false;
        find_outdated();
        return show(start_page());
    }
    if (page_ == Page::downloading) {
        // The game works with the graphics of before too. Without this file it
        // still counts as an old one, so that the player can try again.
        if (std::error_code ignored; !error.empty() && (!cancel_ || end_)) fs::remove(folder / install::record_name, ignored);
        if (!error.empty() && !cancel_) update_errors_ += (update_errors_.empty() ? "" : "\n") + folder.u8string() + "\n" + tr("Il gioco è aggiornato, ma la grafica HD è ancora quella di prima. ", "The game is updated, but the HD graphics are still the earlier ones. ") + error;
    } else if (!error.empty()) {
        update_errors_ += (update_errors_.empty() ? "" : "\n") + folder.u8string() + "\n" + error;
    }
    // Always those of the new release. The films do not change.
    if (error.empty() && !end_ && page_ == Page::working && is_file(folder / install::backgrounds_name)) {
        try {
            DiscSource disc(folder / install::program_name);
            edition_ = recognize(disc).edition;
        } catch (const std::exception&) {
            edition_ = Edition::italian; // cannot be: the game was just made of it
        }
        if (*download::link(edition_)) {
            getting_ = Download::graphics;
            received_ = expected_ = 0;
            return start_worker(Page::downloading, [this, folder, edition = edition_] {
                download::backgrounds(edition, folder, [this](std::uint64_t done, std::uint64_t all) { expected_ = all, received_ = done; }, cancel_, true);
            });
        }
    }
    waiting_.erase(waiting_.begin());
    if (end_) waiting_.clear();
    update_next();
}

float Launcher::progress() {
    const std::lock_guard lock(mutex_);
    // The steps in proportion to how long they usually take.
    const float shares[] = {0.02f, 0.5f, 0.3f, uses(install::Step::music) ? 0.3f : 0, uses(install::Step::backgrounds) ? 0.1f : 0, uses(install::Step::films) ? 0.2f : 0, 0.05f};
    const float seconds = std::chrono::duration<float>(Clock::now() - step_start_).count();
    const auto step = static_cast<std::size_t>(progress_.step);
    float before = 0, all = 0;
    for (std::size_t i = 0; i < std::size(shares); ++i) {
        all += shares[i];
        if (i < step) before += shares[i];
    }
    // The conversion does not say how far it is, so this slows down towards the end.
    const float part = progress_.done >= 0 ? progress_.done : 1 - std::exp(-seconds / 8);
    return (before + shares[step] * part) / all;
}

void Launcher::play() {
    const auto log = installed_.parent_path() / "f1.log";
    remember(installed_.parent_path());
    updated_ = just_installed_ = false;
    if (desktop::start_game(installed_, log)) {
        game_start_ = Clock::now();
        return show(Page::home);
    }
    not_started();
}

void Launcher::not_started() {
    std::ifstream in(installed_.parent_path() / "f1.log");
    error_ = tr("Il gioco non è partito.\n", "The game did not start.\n") + std::string(std::istreambuf_iterator<char>(in), {});
    show(Page::failed);
}

// So that the game finds this launcher, see launcher_link.hpp.
void Launcher::remember(const fs::path& game) {
    if (installation::data_folder().empty() && is_file(game / install::program_name)) recomp::launcher_link::write(game / "f1-data", update::program());
}

void Launcher::follow_game() {
    const auto code = desktop::game_ended();
    if (!code) return;
    dirty_ = true;
    if (*code == recomp::launcher_link::editor_code) {
        desktop::come_forward();
        if (page_ == Page::home) return edit(); // elsewhere the player is busy
    } else if (*code && Clock::now() - game_start_ < std::chrono::seconds(5) && page_ == Page::home) {
        return not_started();
    }
    if (page_ != Page::editor) show(page_); // what had to wait for it
}

// The editor
void Launcher::edit() {
    try {
        // Older versions of the game's program do not know the player's own backgrounds.
        const auto& runtime = embedded("runtime");
        std::vector<unsigned char> start(runtime.size);
        std::ifstream in(installed_, std::ios::binary);
        in.read(reinterpret_cast<char*>(start.data()), static_cast<std::streamsize>(start.size()));
        const bool current = in && std::memcmp(start.data(), runtime.data, runtime.size) == 0;
        editor_ = std::make_unique<EditorPage>(installed_, current, *this);
        show(Page::editor);
    } catch (const std::exception& e) {
        error_ = std::string(tr("Non posso aprire l'editor.\n", "Cannot open the editor.\n")) + e.what();
        show(Page::failed);
    }
}
void Launcher::choose(const std::string& title, const desktop::FileType* type, std::function<void(const fs::path&)> found) {
    ask(title, type, Choice{last_choice_, "", false}, [this, found](const fs::path& path) {
        last_choice_ = path;
        found(path);
    });
}
void Launcher::leave_editor(bool quit) {
    if (quit) end_ = true;
    show(Page::home); // the editor itself stays until it is opened again, because it called this
}

// The installed game follows; its own menu can change that again.
void Launcher::change_language() {
    recomp::language = recomp::language == recomp::Language::italian ? recomp::Language::english : recomp::Language::italian;
    // The notes below the user's choices.
    const auto disc = disc_.path, backgrounds = backgrounds_.path, films = films_.path;
    if (!disc.empty()) set_disc(disc);
    if (!backgrounds.empty()) set_backgrounds(backgrounds);
    if (!films.empty()) set_films(films);
    set_folder(folder_.path);
    write_settings();
    if (!installed_.empty()) recomp::write_language(installed_.parent_path() / "f1-data");
    if (page_ == Page::editor) editor_->language_changed();
    first_ = 0;
    show(page_);
}

// Pages
void Launcher::show(Page page) {
    if (page == Page::home || page == Page::setup || page == Page::upscaling) fetched_ = nullptr;
    page_ = page;
    selected_ = -1;
    build_items();
    dirty_ = true;
}

void Launcher::build_items() {
    items_.clear();
    if (page_ == Page::offer) lay_out_notes();
    const auto row = [&](float y, const std::string& label, std::function<void()> choose, bool strong = false, float height = 66) {
        items_.push_back({{240, y, 480, height}, label, std::move(choose), 25, strong});
    };
    switch (page_) {
    case Page::home: {
        // A newer launcher first brings the games up to its own version.
        const float step = outdated_ ? 63 : 74, height = outdated_ ? 53 : 60;
        float y = outdated_ ? 176 : 182;
        const auto next = [&](const std::string& label, std::function<void()> choose, bool strong = false) {
            row(y, label, std::move(choose), strong, height);
            y += step;
        };
        // Its files cannot change while it runs.
        const bool runs = desktop::game_runs();
        const auto unless_it_runs = [runs](std::function<void()> choose) { return runs ? nullptr : std::move(choose); };
        next(runs ? tr("Il gioco è aperto", "The game is open") : tr("Gioca", "Play"), unless_it_runs([this] { play(); }), true);
        if (outdated_) next(std::string(tr("Aggiorna il gioco alla ", "Update the game to ")) + F1_VERSION, unless_it_runs([this] { update_games(); }), true);
        next("Editor", [this] { edit(); });
        next(upscalers::all().size() > 1 ? tr("DLSS e FSR 4 (facoltativi)", "DLSS and FSR 4 (optional)") : tr("DLSS (facoltativo)", "DLSS (optional)"), [this] { show(Page::upscaling); });
        next(tr("Reinstalla o cambia grafica", "Reinstall or change graphics"), unless_it_runs([this] { show(Page::setup); }));
        next(tr("Apri la cartella del gioco", "Open the game's folder"), [this] { desktop::show_folder(installed_.parent_path()); });
        next(tr("Esci", "Quit"), [this] { end_ = true; });
        break;
    }
    case Page::setup: {
        items_.push_back({{740, cards[0] + 23, 160, 46}, tr("Scegli…", "Choose…"), [this] { ask(tr("Scegli il disco del gioco", "Choose the game's disc"), &disc_type, disc_, [this](const auto& path) { set_disc(path); }); }});
        // Before the disc is chosen, either edition's link is enough to show the button.
        const bool can_download = disc_.good ? *download::link(edition_) : *download::link(Edition::italian) || *download::link(Edition::english);
        // Each can be left out, chosen, or downloaded when there is a link.
        const auto optional = [&](float y, bool with_download, const Choice& now, std::function<void()> get, std::function<void()> choose, const char* without, std::function<void()> leave_out) {
            if (with_download) items_.push_back({{740, y + 10, 160, 38}, tr("Scarica", "Download"), std::move(get), 18, !now.good});
            items_.push_back({with_download ? Box{740, y + 53, 160, 30} : Box{740, y + 23, 160, 46}, tr("Scegli file…", "Choose file…"), std::move(choose), with_download ? 16.f : 20.f});
            if (!now.path.empty()) items_.push_back({{608, y + 9, 120, 26}, without, std::move(leave_out), 14});
        };
        optional(cards[1], can_download, backgrounds_, disc_.good ? std::function<void()>([this] { start_download(false); }) : nullptr,
                 [this] { ask(tr("Scegli il file f1-hd.dat", "Choose the file f1-hd.dat"), &backgrounds_type, backgrounds_, [this](const auto& path) { set_backgrounds(path); }); },
                 tr("Non usarla", "Do not use it"), [this] {
                     backgrounds_ = {};
                     show(Page::setup);
                 });
        optional(cards[2], *download::films_link(), films_, [this] { start_download(true); },
                 [this] { ask(tr("Scegli il file f1-film.dat", "Choose the file f1-film.dat"), &films_type, films_, [this](const auto& path) { set_films(path); }); },
                 tr("Non usarli", "Do not use them"), [this] {
                     films_ = {};
                     show(Page::setup);
                 });
        items_.push_back({{740, cards[3] + 23, 160, 46}, tr("Scegli…", "Choose…"), [this] { ask(tr("Scegli dove installare il gioco", "Choose where to install the game"), nullptr, folder_, [this](const auto& path) { set_folder(path); }); }});
        const bool ready = disc_.good && (backgrounds_.path.empty() || backgrounds_.good) && (films_.path.empty() || films_.good);
        items_.push_back({{540, 552, 360, 66}, tr("Installa", "Install"), ready ? std::function<void()>([this] { start_installation(); }) : nullptr, 27, true});
        items_.push_back({{60, 566, 160, 42}, tr("Licenze", "Licences"), [this] { show(Page::licenses); }, 17});
        if (!installed_.empty()) items_.push_back({{236, 566, 160, 42}, tr("Indietro", "Back"), [this] { show(Page::home); }, 17});
        break;
    }
    case Page::browse: {
        for (std::size_t i = 0; i < 9 && first_ + i < entries_.size(); ++i) {
            const auto& entry = entries_[first_ + i];
            const bool up = entry.path == place_.parent_path();
            items_.push_back({{60, 158 + static_cast<float>(i) * 42, 840, 38}, up ? tr("‹ Cartella superiore", "‹ Parent folder") : entry.path.filename().u8string() + (entry.folder ? " ›" : ""),
                              [this, entry] {
                                  if (entry.folder) return browse(entry.path);
                                  found_(entry.path);
                                  show(asked_);
                              }, 18});
        }
        items_.push_back({{60, 566, 160, 42}, tr("Annulla", "Cancel"), [this] { show(asked_); }, 17});
        if (!wanted_)
            items_.push_back({{540, 552, 360, 66}, tr("Usa questa cartella", "Use this folder"), [this] {
                found_(place_);
                show(asked_);
            }, 25, true});
        break;
    }
    case Page::working:
    case Page::downloading:
    case Page::checking:
        items_.push_back({{370, 560, 220, 50}, tr("Annulla", "Cancel"), [this] { cancel_ = true; }, 20});
        break;
    case Page::failed:
        row(500, tr("Indietro", "Back"), [this] { show(fetched_ ? Page::upscaling : start_page()); }, true);
        break;
    case Page::offer:
        if (release_) {
            items_.push_back({{540, 566, 360, 66}, tr("Installa", "Install"), [this] { start_launcher_update(); }, 27, true});
            items_.push_back({{60, 578, 160, 42}, tr("Indietro", "Back"), [this] { show(start_page()); }, 17});
        } else {
            row(416, tr("Indietro", "Back"), [this] { show(start_page()); }, true);
        }
        break;
    case Page::licenses:
        row(540, tr("Indietro", "Back"), [this] { show(Page::setup); }, true);
        break;
    case Page::upscaling: {
        float y = 150;
        for (const auto& each : upscalers::all()) {
            const bool there = upscalers::installed(each, installed_.parent_path());
            items_.push_back({{740, y + 34, 160, 46}, there ? tr("Rimuovi", "Remove") : tr("Scarica", "Download"), [this, &each, there] {
                if (!there) return start_upscaler(each);
                upscalers::remove(each, installed_.parent_path());
                show(Page::upscaling);
            }, 19, !there});
            y += 130;
        }
        items_.push_back({{60, 566, 160, 42}, tr("Indietro", "Back"), [this] { show(Page::home); }, 17});
        break;
    }
    case Page::editor: break; // draws its own
    }
    if ((page_ == Page::home || page_ == Page::setup) && update::is_possible() && !desktop::game_runs()) items_.push_back({{596, 64, 212, 30}, tr("Cerca aggiornamenti", "Check for updates"), [this] { check_for_updates(); }, 16});
    // To the other language, in that language.
    if (page_ != Page::working && page_ != Page::downloading && page_ != Page::checking && page_ != Page::browse && page_ != Page::failed) items_.push_back({{820, 64, 100, 30}, tr("English", "Italiano"), [this] { change_language(); }, 16});
}

void Launcher::draw_item(Canvas& canvas, const Item& item, bool active) {
    const auto& b = item.box;
    const bool list = page_ == Page::browse && b.w > 800;
    const float round = list ? 8 : b.h / 2;
    if (active) canvas.fill({b.x - 3, b.y - 3, b.w + 6, b.h + 6}, orange, orange, round + 3);
    std::uint32_t top = 0x43289a, bottom = 0x2f1a72, colour = lilac;
    if (!item.choose) top = 0x241c42, bottom = 0x1d1638, colour = grey;
    else if (active) top = 0x7a4be0, bottom = 0x5a2bb8, colour = white;
    else if (item.strong) top = 0xffb53c, bottom = 0xf08a00, colour = 0x1a1236;
    else if (list) top = bottom = 0x21184a;
    canvas.fill(b, top, bottom, round);
    const float room = b.w - std::min(40.f, b.h);
    const auto label = shorten(item.label, item.size, room);
    canvas.text(label, list ? b.x + 20 : b.x + (b.w - Canvas::text_width(label, item.size)) / 2, b.y + b.h / 2, item.size, colour);
}

void Launcher::draw_setup(Canvas& canvas) {
    const auto card = [&](float y, const char* number, const std::string& label, const std::string& hint, const Choice& choice) {
        canvas.fill({40, y, 880, 92}, 0x211748, 0x181036, 14);
        canvas.fill({60, y + 19, 54, 54}, choice.good ? 0x3fae62 : 0x43289a, choice.good ? 0x2a7d45 : 0x2f1a72, 27);
        canvas.text(number, 87 - Canvas::text_width(number, 24) / 2, y + 46, 24, white);
        canvas.text(label, 136, y + 22, 21, white);
        const bool empty = choice.path.empty();
        canvas.text(empty ? hint : shorten(choice.path.u8string(), 16, 580), 136, y + 48, 16, empty ? grey : lilac);
        if (!empty) canvas.text(shorten(choice.note, 15, 580), 136, y + 73, 15, choice.good ? green : red);
    };
    card(cards[0], "1", tr("Il disco del gioco", "The game's disc"), tr("Un file ISO, oppure BIN con il suo CUE, che ha anche la musica", "An ISO file, or a BIN with its CUE, which also has the music"), disc_);
    const char* graphics_hint = tr("Il file f1-hd.dat. Senza, il gioco usa la grafica originale", "The file f1-hd.dat. Without it, the game uses its original graphics");
    if (disc_.good && *download::link(edition_)) graphics_hint = tr("Scaricala (circa 240 MB) o scegli il file f1-hd.dat", "Download them (about 240 MB) or choose the file f1-hd.dat");
    else if (!disc_.good && (*download::link(Edition::italian) || *download::link(Edition::english))) graphics_hint = tr("Scegli prima il disco: poi puoi scaricarla nella sua lingua", "Choose the disc first: then you can download them in its language");
    card(cards[1], "2", tr("Grafica in alta definizione (facoltativa)", "High-definition graphics (optional)"), graphics_hint, backgrounds_);
    card(cards[2], "3", tr("Filmati in alta definizione (facoltativi)", "High-definition films (optional)"),
         *download::films_link() ? tr("Scaricali (circa 540 MB) o scegli il file f1-film.dat", "Download them (about 540 MB) or choose the file f1-film.dat") : tr("Il file f1-film.dat. Senza, il gioco usa i filmati originali", "The file f1-film.dat. Without it, the game uses its original films"), films_);
    card(cards[3], "4", tr("Dove installare", "Where to install"), "", folder_);
    canvas.text(tr("Puoi anche trascinare qui i file.", "You can also drop the files here."), 60, 530, 15, grey);
}

void Launcher::draw_browser(Canvas& canvas) {
    canvas.text(shorten(place_.u8string(), 17, 840), 60, 132, 17, lilac);
    if (entries_.size() <= 9) return;
    const float all = static_cast<float>(entries_.size()), size = 374 * 9 / all;
    canvas.fill({914, 158, 8, 374}, 0x21184a, 0x21184a, 4);
    canvas.fill({914, 158 + 374 * static_cast<float>(first_) / all, 8, size}, lilac, lilac, 4);
}

void Launcher::draw_working(Canvas& canvas) {
    std::size_t now;
    {
        const std::lock_guard lock(mutex_);
        now = static_cast<std::size_t>(progress_.step);
    }
    const struct {
        const char* label;
        bool used;
    } steps[] = {{tr("Controllo del disco", "Checking the disc"), true},
                 {tr("Conversione del gioco per il tuo computer", "Converting the game for your computer"), true},
                 {tr("Scrittura del gioco", "Writing the game"), true},
                 {tr("Copia della musica", "Copying the music"), uses(install::Step::music)},
                 {tr("Copia della grafica HD", "Copying the HD graphics"), uses(install::Step::backgrounds)},
                 {tr("Copia dei filmati HD", "Copying the HD films"), uses(install::Step::films)},
                 {tr("Preparazione degli shader per la scheda grafica", "Preparing the shaders for the graphics card"), true}};
    float y = 150;
    for (std::size_t i = 0; i < std::size(steps); ++i) {
        if (!steps[i].used) continue;
        const auto dot = i < now ? green : i == now ? orange : 0x43289aU;
        canvas.fill({240, y - 9, 18, 18}, dot, dot, 9);
        canvas.text(steps[i].label, 280, y, 21, i == now ? white : i < now ? lilac : grey);
        y += 42;
    }
    const float done = progress();
    canvas.fill({120, 446, 720, 26}, 0x241c42, 0x1d1638, 13);
    canvas.fill({120, 446, std::max(26.f, 720 * done), 26}, 0xffb53c, 0xf08a00, 13);
    const auto percent = std::to_string(static_cast<int>(done * 100)) + "%";
    canvas.text(percent, 480 - Canvas::text_width(percent, 20) / 2, 502, 20, lilac);
}

void Launcher::draw_upscalers(Canvas& canvas) {
    float y = 150;
    for (const auto& each : upscalers::all()) {
        const bool there = upscalers::installed(each, installed_.parent_path());
        canvas.fill({40, y, 880, 114}, 0x211748, 0x181036, 14);
        canvas.text(each.name, 60, y + 29, 24, white);
        canvas.text(tr(each.cards_italian, each.cards_english), 60, y + 60, 16, lilac);
        canvas.text(there ? std::string(tr("Installato", "Installed")) : tr("Non installato, circa ", "Not installed, about ") + std::to_string(each.size() / 1000000) + " MB", 60, y + 88, 15, there ? green : grey);
        y += 130;
    }
    y += 16;
    const char* lines[] = {tr("Si attivano nel gioco: F10, Vista 3D, Upscaling AI.", "Switch them on in the game: F10, 3D view, AI upscaling."),
#ifndef F1_DLSS
                           upscalers::all().size() > 1 ? tr("Questo launcher è compilato senza DLSS: anche sulle schede NVIDIA il gioco usa FSR.", "This launcher was built without DLSS: the game uses FSR on NVIDIA cards too.")
                                                        : tr("Questo launcher è compilato senza DLSS, quindi il gioco non lo usa.", "This launcher was built without DLSS, so the game does not use it."),
#endif
                           upscalers::all().size() > 1 ? tr("I file arrivano direttamente da NVIDIA e AMD, su GitHub.", "The files come directly from NVIDIA and AMD, on GitHub.") : tr("I file arrivano direttamente da NVIDIA, su GitHub.", "The files come directly from NVIDIA, on GitHub."),
                           tr("Scaricandoli accetti la licenza del produttore, che trovi accanto ai file, nella cartella upscaling.", "By downloading them you accept their maker's license, which is next to the files, in the folder upscaling.")};
    for (const auto* line : lines) {
        canvas.text(line, 60, y, 16, line == lines[0] ? orange : grey);
        y += 28;
    }
}

void Launcher::draw_download(Canvas& canvas) {
    const auto centred = [&](const std::string& text, float y, float size, std::uint32_t colour) { canvas.text(text, 480 - Canvas::text_width(text, size) / 2, y, size, colour); };
    const std::uint64_t all = expected_, done = received_;
    if (fetched_) {
        centred(std::string(fetched_->maker) + " " + fetched_->name, 230, 24, white);
        centred(shorten(fetched_->files[0].url, 16, 860), 270, 16, grey);
    } else {
        centred(getting_ == Download::launcher ? tr("Nuova versione del launcher", "New version of the launcher") : getting_ == Download::films ? tr("Filmati in alta definizione", "High-definition films") : edition_ == Edition::italian ? tr("Grafica in alta definizione per il gioco italiano", "High-definition graphics for the Italian game") : tr("Grafica in alta definizione per il gioco inglese", "High-definition graphics for the English game"), 230, 24, white);
        centred(shorten(getting_ == Download::launcher ? release_->url : getting_ == Download::films ? download::films_link() : download::link(edition_), 16, 860), 270, 16, grey);
    }
    const float part = all ? static_cast<float>(static_cast<double>(done) / static_cast<double>(all)) : 0;
    canvas.fill({120, 346, 720, 26}, 0x241c42, 0x1d1638, 13);
    if (all) canvas.fill({120, 346, std::max(26.f, 720 * part), 26}, 0xffb53c, 0xf08a00, 13);
    const auto megabytes = [](std::uint64_t bytes) { return std::to_string(bytes / 1000000); };
    centred(!all ? std::string(tr("Mi collego…", "Connecting…")) : megabytes(done) + tr(" di ", " of ") + megabytes(all) + " MB", 402, 20, lilac);
}

namespace {
constexpr std::size_t notes_shown = 13;
}
void Launcher::draw_offer(Canvas& canvas) {
    const auto title = tr("È disponibile la versione ", "There is a new version: ") + release_->version;
    canvas.text(title, 40, 136, 24, white);
    canvas.fill({40, 160, 880, 356}, 0x211748, 0x181036, 14);
    float y = 181;
    for (std::size_t i = first_; i < notes_.size() && i < first_ + notes_shown; ++i, y += 26) {
        const auto& line = notes_[i];
        const bool dot = !line.text.empty() && line.text[0] == '\x01';
        if (dot) canvas.fill({line.x - 15, y - 3, 6, 6}, orange, orange, 3);
        canvas.text(dot ? line.text.substr(1) : line.text, line.x, y, line.size, line.colour);
    }
    if (notes_.size() > notes_shown) {
        const float all = static_cast<float>(notes_.size());
        canvas.fill({900, 176, 8, 324}, 0x0f0a24, 0x0f0a24, 4);
        canvas.fill({900, 176 + 324 * static_cast<float>(first_) / all, 8, 324 * notes_shown / all}, lilac, lilac, 4);
    }
    // A version without a number, such as a beta, can have more than the next one.
    if (!release::is_newer(F1_VERSION, "0")) canvas.text(tr("Usi una versione di prova (" F1_VERSION "): quella nuova potrebbe non avere tutto quello che ha questa.", "You have a test version (" F1_VERSION "): the new one may lack some of what it has."), 60, 540, 16, orange);
    else canvas.text(tr("Il launcher si riapre e aggiorna il gioco nella sua cartella. I salvataggi restano. Prima chiudi il gioco.", "The launcher opens again and updates the game in its folder. Your saved games stay. Close the game first."), 60, 540, 16, grey);
}

void Launcher::draw() {
    const auto size = desktop::size();
    if (size.width < 1 || size.height < 1) return;
    scale_ = std::min(static_cast<float>(size.width) / width, static_cast<float>(size.height) / height);
    left_ = static_cast<int>((static_cast<float>(size.width) - width * scale_) / 2);
    top_ = static_cast<int>((static_cast<float>(size.height) - height * scale_) / 2);
    // The background goes on to the edges; the rest is on a canvas of its own.
    Canvas canvas(static_cast<int>(std::ceil(width * scale_)), static_cast<int>(std::ceil(height * scale_)), scale_);
    canvas.fill({-20, -20, width + 40, height + 40}, 0x1f1546, 0x0b0819);

    // A strip of a chequered flag, fading out to the left.
    for (int column = 0; column < 22; ++column)
        for (int line = 0; line < 3; ++line) {
            const auto shade = static_cast<std::uint32_t>(40 + column * 9);
            if ((column + line) % 2) canvas.fill({width - 22 * 16 + static_cast<float>(column) * 16, static_cast<float>(line) * 16, 16, 16}, shade << 16 | shade << 8 | shade, shade << 16 | shade << 8 | shade);
        }
    canvas.fill({0, 106, width, 3}, orange, orange);
    canvas.text(game_name, 40, 40, 32, orange);
    canvas.text(F1_VERSION, 52 + Canvas::text_width(game_name, 32), 45, 16, grey);
    const char* titles[] = {updated_ ? tr("Gioco aggiornato, i salvataggi sono rimasti", "Game updated, your saved games are still there") : just_installed_ ? tr("Gioco installato, il disco non serve più", "Game installed, the disc is no longer needed") : tr("Pronto a correre", "Ready to race"), tr("Installazione", "Installation"), message_.c_str(), updating_ ? tr("Aggiornamento del gioco", "Updating the game") : tr("Installazione in corso", "Installing"), tr("Qualcosa è andato storto", "Something went wrong"), tr("Licenze", "Licences"), "", fetched_ ? tr("Download in corso", "Downloading") : getting_ == Download::launcher ? tr("Aggiornamento", "Update") : getting_ == Download::films ? tr("Download dei filmati HD", "Downloading the HD films") : tr("Download della grafica HD", "Downloading the HD graphics"), tr("Ingrandimento con l'AI", "Enlarging with AI"), tr("Aggiornamento", "Update"), tr("Aggiornamento", "Update")};
    canvas.text(titles[static_cast<int>(page_)], 40, 84, 18, lilac);

    switch (page_) {
    case Page::editor: editor_->draw(canvas, scale_); break;
    case Page::home: {
        const auto text = just_installed_ ? std::string(tr("Il programma contiene il gioco: non condividerlo.", "The program contains the game: do not share it.")) : shorten(installed_.parent_path().u8string(), 17, 700);
        canvas.text(text, 480 - Canvas::text_width(text, 17) / 2, 150, 17, grey);
        break;
    }
    case Page::setup: draw_setup(canvas); break;
    case Page::browse: draw_browser(canvas); break;
    case Page::working: draw_working(canvas); break;
    case Page::downloading: draw_download(canvas); break;
    case Page::upscaling: draw_upscalers(canvas); break;
    case Page::checking:
    case Page::offer: {
        if (page_ == Page::offer && release_) {
            draw_offer(canvas);
            break;
        }
        const std::string text = page_ == Page::checking ? tr("Cerco una nuova versione…", "Looking for a new version…") : tr("Hai già la versione più recente.", "You already have the newest version.");
        canvas.text(text, 480 - Canvas::text_width(text, 26) / 2, 180, 26, white);
        break;
    }
    case Page::failed: {
        float y = 170;
        for (const auto& line : wrap(error_, 19, 840, 10)) canvas.text(line, 60, y, 19, y > 170 ? lilac : white), y += 31;
        break;
    }
    case Page::licenses: {
        const char* lines[] = {tr("Software libero con licenza GNU GPL versione 3, senza alcuna garanzia.", "Free software under the GNU GPL version 3, without any warranty."),
                               tr("Codice: github.com/napcos/F1-Manager-Professional-Recomp. Contiene anche:", "Code: github.com/napcos/F1-Manager-Professional-Recomp. It also contains:"),
                               tr("SR, di Roman Pauer (licenza MIT), che converte il gioco, con udis86 (BSD)", "SR, by Roman Pauer (MIT licence), which converts the game, with udis86 (BSD)"),
                               tr("NASM, The NASM Authors (BSD a 2 clausole)", "NASM, The NASM Authors (2-clause BSD)"),
                               tr("stb_truetype e stb_image, di Sean Barrett (MIT o pubblico dominio)", "stb_truetype and stb_image, by Sean Barrett (MIT or public domain)"),
                               "Vulkan Headers, The Khronos Group (Apache 2.0)",
                               tr("Il carattere Barlow, di Jeremy Tribby (SIL Open Font License)", "The Barlow font, by Jeremy Tribby (SIL Open Font License)"),
                               tr("Non contiene alcuna parte del gioco, che viene dal tuo disco.", "It contains no part of the game, which comes from your disc."),
                               tr("I testi completi vengono scritti in LICENZE.txt, nella cartella del gioco.", "The complete texts are written to LICENZE.txt, in the game's folder.")};
        float y = 160;
        for (const auto* line : lines) canvas.text(line, 60, y, 19, y > 160 ? lilac : white), y += 40;
        break;
    }
    }
    for (std::size_t i = 0; i < items_.size(); ++i) draw_item(canvas, items_[i], static_cast<int>(i) == selected_ && items_[i].choose);

    std::vector<std::uint32_t> picture(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height));
    for (int y = 0; y < size.height; ++y) {
        const auto* from = canvas.pixels() + static_cast<std::ptrdiff_t>(std::clamp(y - top_, 0, canvas.height() - 1)) * canvas.width();
        auto* to = picture.data() + static_cast<std::ptrdiff_t>(y) * size.width;
        for (int x = 0; x < size.width; ++x) to[x] = from[std::clamp(x - left_, 0, canvas.width() - 1)];
    }
    desktop::show(picture.data(), size.width, size.height);
}

// Input
void Launcher::moved(int x, int y) {
    const float px = static_cast<float>(x - left_) / scale_, py = static_cast<float>(y - top_) / scale_;
    if (page_ == Page::editor) dirty_ |= editor_->moved(px, py);
    int over = -1;
    for (std::size_t i = 0; i < items_.size(); ++i)
        if (items_[i].choose && items_[i].box.contains(px, py)) over = static_cast<int>(i);
    if (over == selected_) return;
    selected_ = over;
    dirty_ = true;
}

void Launcher::clicked(int x, int y) {
    moved(x, y);
    if (page_ == Page::editor && selected_ < 0) {
        dirty_ = true;
        return editor_->clicked(static_cast<float>(x - left_) / scale_, static_cast<float>(y - top_) / scale_);
    }
    if (selected_ < 0) return;
    const auto choose = items_[static_cast<std::size_t>(selected_)].choose; // a copy: actions replace the list
    choose();
}

void Launcher::released() {
    if (page_ == Page::editor) editor_->released();
}

void Launcher::typed(const std::string& text) {
    if (page_ == Page::editor) {
        editor_->typed(text);
        dirty_ = true;
    } else if (text == " ") {
        pressed(desktop::Key::enter);
    }
}

void Launcher::turned(int steps) {
    if (page_ == Page::editor) {
        editor_->turned(steps);
        dirty_ = true;
        return;
    }
    const auto count = page_ == Page::browse ? entries_.size() : page_ == Page::offer ? notes_.size() : 0, shown = page_ == Page::browse ? std::size_t{9} : notes_shown;
    if (count <= shown) return;
    first_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(first_) + steps * 3, 0, static_cast<std::ptrdiff_t>(count - shown)));
    if (page_ == Page::browse) show(Page::browse);
    dirty_ = true;
}

void Launcher::pressed(desktop::Key key) {
    const int count = static_cast<int>(items_.size());
    dirty_ = true;
    if (page_ == Page::editor) return editor_->pressed(key);
    if (key == desktop::Key::enter) {
        if (selected_ < 0) return;
        const auto choose = items_[static_cast<std::size_t>(selected_)].choose;
        return choose();
    }
    if (key == desktop::Key::escape) {
        if (page_ == Page::working || page_ == Page::downloading || page_ == Page::checking) cancel_ = true;
        else if (page_ == Page::browse) show(asked_);
        else if (page_ == Page::setup ? !installed_.empty() : page_ == Page::upscaling) show(Page::home);
        else if (page_ == Page::failed || page_ == Page::offer) show(fetched_ && page_ == Page::failed ? Page::upscaling : start_page());
        else if (page_ != Page::setup && page_ != Page::home) show(Page::setup);
        return;
    }
    if (key != desktop::Key::down && key != desktop::Key::tab && key != desktop::Key::up) return;
    const int step = key == desktop::Key::up ? -1 : 1;
    if (page_ == Page::offer && notes_.size() > notes_shown && key != desktop::Key::tab) return turned(step); // the text; Tab goes to the buttons
    // The list goes on beyond what is visible.
    if (page_ == Page::browse && entries_.size() > 9 && ((step > 0 && selected_ == 8 && first_ + 9 < entries_.size()) || (step < 0 && selected_ == 0 && first_))) {
        const int at = selected_;
        first_ = step > 0 ? first_ + 1 : first_ - 1;
        show(Page::browse);
        selected_ = at;
        return;
    }
    int at = selected_ < 0 && step < 0 ? 0 : selected_;
    for (int tries = 0; tries < count; ++tries) {
        at = (at + step + count) % count;
        if (!items_[static_cast<std::size_t>(at)].choose) continue;
        selected_ = at;
        return;
    }
}

void Launcher::dropped(const fs::path& file) {
    if (page_ == Page::editor) {
        editor_->dropped(file);
        dirty_ = true;
    }
    if (page_ != Page::setup) return;
    if (is_folder(file)) set_folder(file);
    else if (auto extension = file.extension().u8string(); extension == ".dat" || extension == ".DAT") install::are_films(file) ? set_films(file) : set_backgrounds(file);
    else set_disc(file);
    show(Page::setup);
}

void Launcher::closed() {
    const bool editing = page_ == Page::editor || (page_ == Page::browse && asked_ == Page::editor);
    if (editing && !editor_->may_quit()) return show(Page::editor);
    cancel_ = true;
    end_ = true;
}

void Launcher::run(bool updated, const fs::path& game) {
    desktop::open("F1 Manager Professional - Launcher", {static_cast<int>(width), static_cast<int>(height)}, *this);
    read_settings();
    show(start_page());
    if (!game.empty() && is_file(game / install::program_name)) { // the game asks for the editor
        set_folder(game);
        installed_ = game / install::program_name;
        find_outdated();
        edit();
    }
    // The launcher of before may still be about to end.
    if (updated) update_games();
    else update::clean();
    desktop::Size drawn{};
    while (!end_ || worker_.joinable()) {
        follow_game();
        if (finished_) {
            if (page_ == Page::checking) finish_check();
            else if (page_ == Page::downloading) finish_download();
            else finish_installation();
        }
        const auto size = desktop::size();
        if (size.width != drawn.width || size.height != drawn.height) dirty_ = true;
        if (page_ == Page::working) {
            const float now = std::floor(progress() * 720);
            if (now != shown_progress_) dirty_ = true;
            shown_progress_ = now;
        }
        if (page_ == Page::downloading) {
            const float now = static_cast<float>((expected_ ? 1 : 0) + received_ / 1000000);
            if (now != shown_progress_) dirty_ = true;
            shown_progress_ = now;
        }
        if (dirty_) {
            dirty_ = false;
            drawn = size;
            draw();
        }
        desktop::handle_events(page_ == Page::working || page_ == Page::downloading || page_ == Page::checking ? 50 : 250);
    }
    if (updated) update::clean();
}
}

int main(int argc, char** argv) {
    int code;
    if (tools::run_as_tool(argc, argv, code) || command_line::run(argc, argv, code)) return code;
    try {
        Launcher launcher;
        const auto words = command_line::arguments(argc, argv);
        const bool edits = words.size() == 2 && words[0] == recomp::launcher_link::editor_option;
        launcher.run(!words.empty() && words[0] == update::after_option, edits ? fs::u8path(words[1]) : fs::path());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
