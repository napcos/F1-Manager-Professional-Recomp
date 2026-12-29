#include "editor_page.hpp"

#include "drawing.hpp"
#include "recomp/language.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace fs = std::filesystem;
using editor::Editor;
using editor::Field;
using recomp::tr;
using recomp::with_marks;
namespace {
constexpr float width = 960, height = 660;
constexpr float left = 316, right = 920;            // of the entry
constexpr float list_top = 166, row_height = 29;    // of the list with all entries
constexpr int list_rows = 15;
constexpr float option_height = 28;
constexpr std::size_t most_options = 14;
constexpr std::uint32_t box_colour = 0x2c215a, panel = 0x211748, panel_end = 0x181036, violet = 0x43289a, violet_end = 0x2f1a72;
const desktop::FileType image_type{{"Immagini", "Pictures"}, {"png", "jpg", "jpeg", "bmp"}};

bool is_start(char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; } // of a character
std::size_t characters(const std::string& text) { return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), is_start)); }
std::size_t before(const std::string& text, std::size_t at) {
    while (at > 0 && !is_start(text[--at])) {}
    return at;
}
std::size_t after(const std::string& text, std::size_t at) {
    if (at < text.size()) ++at;
    while (at < text.size() && !is_start(text[at])) ++at;
    return at;
}

bool can_type(const Field& field) { return (field.kind == Field::Kind::text && field.set_text) || field.kind == Field::Kind::number; }
std::string shown_value(const Field& field) {
    if (field.kind == Field::Kind::text) return field.text();
    const int value = field.number();
    if (field.kind == Field::Kind::choice) {
        for (const auto& [number, name] : field.options)
            if (number == value) return name;
        return "-";
    }
    if (field.unit == "$" && recomp::language == recomp::Language::english) return "$" + with_marks(value);
    return with_marks(value) + (field.unit.empty() ? "" : " " + field.unit);
}
}

EditorPage::EditorPage(const fs::path& program, bool current, Host& host) : editor_(program), current_(current), host_(host) { select(0); }

void EditorPage::attempt(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::exception& e) {
        message_ = e.what();
        failed_ = true;
    }
}

// Where we are
void EditorPage::go(Editor::Section section) {
    section_ = section;
    first_ = 0;
    group_ = 0;
    select(0);
}
void EditorPage::select(int number) {
    if (editor_.count(section_) == 0) {
        groups_.clear();
        images_.clear();
        return;
    }
    number_ = std::clamp(number, 0, editor_.count(section_) - 1);
    first_ = std::clamp(first_, std::max(0, number_ - list_rows + 1), number_);
    message_.clear();
    refresh(true);
}
void EditorPage::refresh(bool picture) {
    if (editor_.count(section_) == 0) return;
    groups_ = editor_.groups(section_, number_);
    if (group_ >= groups_.size()) group_ = 0;
    if (!picture) return;
    images_ = editor_.images(section_, number_);
    if (which_ >= images_.size()) which_ = 0;
    drawn_picture_.clear();
    picture_ = {};
    small_picture_ = {};
    if (!images_.empty()) attempt([&] { picture_ = images_[which_].show(); });
    can_keep_team_ = false;
    if (section_ == Editor::backgrounds) attempt([&] { can_keep_team_ = editor_.scenes().can_keep_team(number_); });
}

void EditorPage::language_changed() {
    end_typing(true);
    list_.reset();
    question_.reset();
    message_.clear();
    failed_ = false;
    refresh(true);
}

// Changes
void EditorPage::replace_picture(const fs::path& file) {
    attempt([&] {
        images_[which_].replace(file);
        refresh(true);
        tell(section_ == Editor::backgrounds ? tr("Sfondo cambiato", "Background changed")
             : section_ == Editor::cars     ? tr("Livrea cambiata: premi Salva per tenerla", "Livery changed: press Save to keep it")
                                            : tr("Immagine cambiata: premi Salva per tenerla", "Picture changed: press Save to keep it"));
    });
}
void EditorPage::export_picture() {
    host_.choose(tr("Scegli la cartella per l'immagine", "Choose the folder for the picture"), nullptr, [this](const fs::path& folder) {
        attempt([&] {
            auto name = editor_.name(section_, number_);
            if (which_) name += " " + images_[which_].name;
            for (auto& c : name)
                if (std::string("/\\:*?\"<>|").find(c) != std::string::npos) c = '-';
            auto file = folder / fs::u8path(name + "." + images_[which_].export_extension);
            for (int i = 2; fs::exists(file); ++i) file = folder / fs::u8path(name + " " + std::to_string(i) + "." + images_[which_].export_extension);
            images_[which_].export_to(file);
            tell(tr("Esportata: ", "Exported: ") + file.u8string());
        });
    });
}
void EditorPage::save() {
    end_typing(true);
    attempt([&] {
        editor_.save();
        tell(tr("Salvato. Le modifiche valgono per le nuove partite", "Saved. The changes apply to new games"));
    });
}
void EditorPage::leave(bool quit) {
    end_typing(true);
    if (!editor_.changed()) return host_.leave_editor(quit);
    question_ = Question{tr("Ci sono modifiche non salvate. Vuoi salvarle?", "There are unsaved changes. Do you want to save them?"),
                         {{tr("Salva", "Save"), [this, quit] {
                               save();
                               if (!failed_) host_.leave_editor(quit);
                           }},
                          {tr("Non salvare", "Do not save"), [this, quit] {
                               attempt([&] { editor_.discard(); });
                               host_.leave_editor(quit);
                           }},
                          {tr("Annulla", "Cancel"), [] {}}}};
}
bool EditorPage::may_quit() {
    end_typing(true);
    if (!editor_.changed()) return true;
    leave(true);
    return false;
}
void EditorPage::restore_all() {
    end_typing(false);
    question_ = Question{tr("Rimettere tutto come sul disco? Perderai tutte le modifiche fatte qui o nell'editor del gioco, anche immagini e sfondi.", "Put everything back as on the disc? You will lose all changes made here or in the game's own editor, pictures and backgrounds too."),
                         {{tr("Ripristina tutto", "Restore all"), [this] {
                               attempt([&] {
                                   editor_.restore_all();
                                   refresh(true);
                                   tell(tr("Tutto è tornato come sul disco", "Everything is as on the disc again"));
                               });
                           }},
                          {tr("Annulla", "Cancel"), [] {}}}};
}

void EditorPage::begin_typing(const Field& field, std::size_t place, float text_left, float size, float x) {
    message_.clear();
    auto text = field.kind == Field::Kind::text ? field.text() : std::to_string(field.number());
    // The caret goes where the click was.
    std::size_t caret = 0;
    while (caret < text.size() && text_left + Canvas::text_width(text.substr(0, after(text, caret)), size) - 4 < x) caret = after(text, caret);
    typing_ = Typing{field, place, std::move(text), caret, false, text_left, size};
}
void EditorPage::end_typing(bool keep) {
    if (!typing_) return;
    const auto typing = std::move(*typing_);
    typing_.reset();
    const auto& field = typing.field;
    if (!keep) return;
    if (field.kind == Field::Kind::text) {
        if (typing.text != field.text()) field.set_text(typing.text);
    } else if (!typing.text.empty()) {
        const int value = std::clamp(std::stoi(typing.text), field.least, std::max(field.most, field.number()));
        if (value != field.number()) field.set_number(value);
    }
    refresh(false);
}
void EditorPage::open_list(const Field& field, const Box& box) {
    const auto rows = std::min(field.options.size(), most_options);
    const float size = static_cast<float>(rows) * option_height + 8;
    list_ = List{field, {box.x, std::min(box.y + box.h + 2, height - 20 - size), box.w, size}, rows};
    list_first_ = 0;
    const int now = field.number();
    for (std::size_t i = 0; i < field.options.size(); ++i)
        if (field.options[i].first == now && i >= rows / 2) list_first_ = std::min(i - rows / 2, field.options.size() - rows);
}

// Drawing
bool EditorPage::hovers(const Box& box) const { return !question_ && !list_ && !drag_ && box.contains(x_, y_); }
void EditorPage::area(const Box& box, std::function<void()> choose) { areas_.push_back({box, std::move(choose)}); }

void EditorPage::button(Canvas& canvas, const Box& b, const std::string& label, std::function<void()> choose, bool strong, float size) {
    std::uint32_t top = violet, bottom = violet_end, colour = lilac;
    if (!choose) top = 0x241c42, bottom = 0x1d1638, colour = grey;
    else if (b.contains(x_, y_) && (question_ || hovers(b))) top = 0x7a4be0, bottom = 0x5a2bb8, colour = white;
    else if (strong) top = 0xffb53c, bottom = 0xf08a00, colour = 0x1a1236;
    canvas.fill(b, top, bottom, b.h / 2);
    canvas.text(label, b.x + (b.w - Canvas::text_width(label, size)) / 2, b.y + b.h / 2, size, colour);
    if (choose) area(b, std::move(choose));
}

void EditorPage::draw_tabs(Canvas& canvas) {
    constexpr float wide = 880.f / Editor::sections;
    for (int i = 0; i < Editor::sections; ++i) {
        const auto section = static_cast<Editor::Section>(i);
        const Box box{40 + static_cast<float>(i) * wide, 118, wide - 6, 36};
        const bool here = section == section_;
        canvas.fill(box, here ? 0xffb53c : hovers(box) ? 0x5a2bb8 : panel, here ? 0xf08a00 : hovers(box) ? violet : panel_end, 9);
        const auto* title = Editor::title(section);
        const float size = std::min(19.f, 19 * (box.w - 14) / Canvas::text_width(title, 19));
        canvas.text(title, box.x + (box.w - Canvas::text_width(title, size)) / 2, box.y + 18, size, here ? 0x1a1236 : lilac);
        area(box, [this, section] { go(section); });
    }
}

void EditorPage::draw_entries(Canvas& canvas) {
    const int count = editor_.count(section_);
    const Box all{40, list_top - 4, 262, list_rows * row_height + 8};
    canvas.fill(all, panel, panel_end, 10);
    for (int i = first_; i < std::min(first_ + list_rows, count); ++i) {
        const Box box{44, list_top + static_cast<float>(i - first_) * row_height, 242, row_height - 1};
        const bool here = i == number_;
        if (here || hovers(box)) canvas.fill(box, here ? 0x7a4be0 : violet, here ? 0x5a2bb8 : violet_end, 7);
        auto name = editor_.name(section_, i);
        const bool own = section_ == Editor::backgrounds && editor_.scenes().changed(i);
        if (own) canvas.fill({box.x + box.w - 16, box.y + 10, 8, 8}, orange, orange, 4);
        canvas.text(shorten(name, 17, box.w - (own ? 36 : 20)), box.x + 10, box.y + row_height / 2, 17, here ? white : lilac);
        area(box, [this, i] { select(i); });
    }
    if (count <= list_rows) return;
    const float track = list_rows * row_height, size = track * list_rows / static_cast<float>(count);
    const Box bar{290, list_top, 8, track};
    canvas.fill(bar, box_colour, box_colour, 4);
    canvas.fill({bar.x, list_top + track * static_cast<float>(first_) / static_cast<float>(count), 8, size}, lilac, lilac, 4);
    area({bar.x - 3, bar.y, 14, bar.h}, [this, count, track, size] {
        const float grip = y_ - (list_top + track * static_cast<float>(first_) / static_cast<float>(count));
        const float held = grip >= 0 && grip < size ? grip : size / 2;
        drag_ = [=](float) { first_ = std::clamp(static_cast<int>(std::lround((y_ - held - list_top) / track * static_cast<float>(count))), 0, count - list_rows); };
        drag_(x_);
    });
}

// Makes the picture that is on the screen, with the box behind it.
void EditorPage::paint(const editor::Picture& picture) {
    drawn_picture_.clear();
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const auto* p = picture.at(x, y);
            const int shade = 28 * y / picture.height;
            const int behind[] = {0x92 - shade, 0x7f - shade, 0x7b - shade};
            for (int c = 0; c < 3; ++c) drawn_picture_.push_back(static_cast<std::uint8_t>((p[2 - c] * p[3] + behind[c] * (255 - p[3])) / 255));
        }
    drawn_width_ = picture.width, drawn_height_ = picture.height;
}
void EditorPage::draw_picture(Canvas& canvas, const Box& box, float scale) {
    canvas.fill(box, 0x7b7f92, 0x5f6376, 6); // neither black nor white logos vanish on it
    if (!picture_.width) return;
    const float fit = std::min((box.w - 8) / static_cast<float>(picture_.width), (box.h - 8) / static_cast<float>(picture_.height));
    const float w = static_cast<float>(picture_.width) * fit, h = static_cast<float>(picture_.height) * fit;
    const int pixels_w = std::max(1, static_cast<int>(w * scale)), pixels_h = std::max(1, static_cast<int>(h * scale));
    if (drawn_picture_.empty() || drawn_width_ != pixels_w || drawn_height_ != pixels_h) {
        paint(editor::resized(picture_, pixels_w, pixels_h));
    }
    canvas.picture(drawn_picture_, pixels_w, pixels_h, {box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h});
}

void EditorPage::draw_field(Canvas& canvas, const Field& field, std::size_t place, const Box& box) {
    const float middle = box.y + box.h / 2, size = 17;
    const bool fixed = !field.set_text && !field.set_number;
    if (field.kind == Field::Kind::bar) {
        const int value = field.number();
        const Box bar{box.x, middle - 6, box.w - 46, 12};
        const float part = std::clamp(static_cast<float>(value) / static_cast<float>(field.most), 0.f, 1.f);
        canvas.fill(bar, box_colour, box_colour, 6);
        canvas.fill({bar.x, bar.y, std::max(12.f, bar.w * part), 12}, 0xffb53c, 0xf08a00, 6);
        canvas.fill({bar.x + (bar.w - 18) * part, middle - 9, 18, 18}, white, lilac, 9);
        const auto text = std::to_string(value);
        canvas.text(text, box.x + box.w - Canvas::text_width(text, size), middle, size, white);
        area({bar.x - 8, box.y, bar.w + 16, box.h}, [this, field, bar] {
            drag_ = [this, field, bar](float x) {
                const int now = static_cast<int>(std::lround(std::clamp((x - bar.x - 9) / (bar.w - 18), 0.f, 1.f) * static_cast<float>(field.most)));
                if (now != field.number()) field.set_number(now);
            };
            drag_(x_);
        });
        return;
    }
    if (fixed) {
        const float end = canvas.text(field.text(), box.x, middle, size, white);
        if (!field.note.empty()) canvas.text(field.note, box.x + end + 10, middle, 14, grey);
        return;
    }
    const bool active = typing_ && typing_->place == place;
    if (active || hovers(box)) canvas.fill({box.x - 2, box.y - 2, box.w + 4, box.h + 4}, active ? orange : violet, active ? orange : violet, 8);
    canvas.fill(box, box_colour, box_colour, 6);
    float x = box.x + 10;
    if (active) {
        // Goes on to the left when the caret would be outside.
        auto& typing = *typing_;
        const float caret = Canvas::text_width(typing.text.substr(0, typing.caret), size);
        std::size_t start = 0;
        while (caret - Canvas::text_width(typing.text.substr(0, start), size) > box.w - 24) start = after(typing.text, start);
        const float hidden = Canvas::text_width(typing.text.substr(0, start), size);
        auto rest = typing.text.substr(start);
        while (!rest.empty() && Canvas::text_width(rest, size) > box.w - 18) rest.resize(before(rest, rest.size()));
        if (typing.fresh && !rest.empty()) canvas.fill({x - 2, box.y + 4, Canvas::text_width(rest, size) + 4, box.h - 8}, 0x5a2bb8, 0x5a2bb8, 3);
        canvas.text(rest, x, middle, size, white);
        canvas.fill({x + caret - hidden, box.y + 5, 1.5f, box.h - 10}, orange, orange);
        typing.text_left = x - hidden;
    } else {
        float room = box.w - 20;
        if (field.colour) {
            const auto colour = field.colour(field.number());
            const auto rgb = static_cast<std::uint32_t>(colour[0] << 16 | colour[1] << 8 | colour[2]);
            canvas.fill({x, middle - 7, 22, 14}, rgb, rgb, 4);
            x += 30, room -= 30;
        }
        if (field.kind == Field::Kind::choice) {
            room -= 18;
            for (int i = 0; i < 5; ++i) canvas.fill({box.x + box.w - 20 + static_cast<float>(i), middle - 3 + static_cast<float>(i), 10 - 2 * static_cast<float>(i), 1.2f}, lilac, lilac);
        }
        canvas.text(shorten(shown_value(field), size, room), x, middle, size, white);
    }
    if (field.kind == Field::Kind::choice)
        area(box, [this, field, box] { open_list(field, box); });
    else
        area(box, [this, field, place, x] { begin_typing(field, place, x, 17, x_); });
}

void EditorPage::draw_group(Canvas& canvas, const editor::Group& group, float y) {
    const auto& fields = group.fields;
    if (group.shape == editor::Group::Shape::table) {
        const float wide = (right - left - 80) / static_cast<float>(group.across.size());
        for (std::size_t i = 0; i < group.across.size(); ++i) canvas.text(shorten(group.across[i], 15, wide - 8), left + 80 + static_cast<float>(i) * wide, y + 8, 15, grey);
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto line = i / group.across.size(), column = i % group.across.size();
            const float top = y + 26 + static_cast<float>(line) * 42;
            if (column == 0) canvas.text(group.down[line], left, top + 14, 16, lilac);
            draw_field(canvas, fields[i], i, {left + 80 + static_cast<float>(column) * wide, top, wide - 14, 28});
        }
        return;
    }
    if (group.shape == editor::Group::Shape::races) {
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const bool top = i < 4;
            const std::size_t place = top ? i : i - 4, columns = top ? 2 : 4;
            const float wide = top ? 292 : 140.5f, gap = top ? 20 : 14;
            const Box box{left + static_cast<float>(place % columns) * (wide + gap), y + static_cast<float>(place / columns) * 50 + (top ? 18.f : 118.f), wide, 27};
            canvas.text(shorten(fields[i].label, 15, wide), box.x, box.y - 11, 15, grey);
            draw_field(canvas, fields[i], i, box);
        }
        return;
    }
    const bool lines = group.shape == editor::Group::Shape::lines;
    const std::size_t columns = lines ? 1 : 2, rows = (fields.size() + columns - 1) / columns;
    const float wide = lines ? right - left : 292, step = rows > 4 ? 50 : 54;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const float x = left + static_cast<float>(i % columns) * (wide + 20), top = y + static_cast<float>(i / columns) * step;
        canvas.text(fields[i].label, x, top + 7, 15, grey);
        draw_field(canvas, fields[i], i, {x, top + 18, wide, 27});
    }
}

void EditorPage::draw_entry(Canvas& canvas, float scale) {
    float y = list_top - 4, x = left;
    if (!images_.empty()) {
        const Box box{left, y, section_ == Editor::engines ? 200.f : section_ == Editor::sponsors ? 240.f : 132.f, 132};
        draw_picture(canvas, box, scale);
        x = box.x + box.w + 18;
    }
    canvas.text(shorten(editor_.name(section_, number_), 26, right - x), x, y + 18, 26, white);
    if (section_ == Editor::seasons && !current_) {
        float line = y + 9;
        for (const auto& text : wrap(tr("Il gioco installato è di una versione precedente e parte dal 1997: usa «Reinstalla o aggiorna».", "The installed game is an older version and starts in 1997: use \"Reinstall or update\"."), 15, 400, 2))
            canvas.text(text, right - 400, line, 15, red), line += 18;
    }
    if (!images_.empty()) {
        const bool several = images_.size() > 1;
        if (several) {
            float at = x;
            for (std::size_t i = 0; i < images_.size(); ++i) {
                const float wide_name = Canvas::text_width(images_[i].name, 16) + 24;
                const Box tab{at, y + 36, wide_name, 25};
                const bool here = i == which_;
                if (!here && hovers(tab)) canvas.fill(tab, violet, violet_end, 8);
                canvas.text(images_[i].name, at + 12, y + 47, 16, here ? orange : lilac);
                if (here) canvas.fill({at + 8, y + 58, wide_name - 16, 2.5f}, orange, orange);
                area(tab, [this, i] { which_ = i, refresh(true); });
                at += wide_name + 6;
            }
        } else {
            canvas.text(shorten(images_[which_].hint, 15, right - x), x, y + 48, 15, grey);
        }
        const float wide = section_ == Editor::engines ? 180.f : 150.f;
        button(canvas, {x, y + 66, wide, 32}, images_[which_].change, [this] {
            end_typing(true);
            host_.choose(tr("Scegli la nuova immagine", "Choose the new picture"), &image_type, [this](const fs::path& file) { replace_picture(file); });
        });
        button(canvas, {x + wide + 10, y + 66, 110, 32}, tr("Esporta…", "Export…"), [this] {
            end_typing(true);
            export_picture();
        });
        canvas.text(several ? shorten(images_[which_].hint, 15, right - x) : tr("Oppure trascina qui un file.", "Or drop a file here."), x, y + 118, 15, grey);
        y += 146;
    } else {
        y += 46;
    }
    if (groups_.size() > 1) {
        float at = left;
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            const float wide = Canvas::text_width(groups_[i].name, 17) + 28;
            const Box box{at, y, wide, 28};
            const bool here = i == group_;
            if (!here && hovers(box)) canvas.fill(box, violet, violet_end, 8);
            canvas.text(groups_[i].name, at + 14, y + 13, 17, here ? orange : lilac);
            if (here) canvas.fill({at + 10, y + 26, wide - 20, 2.5f}, orange, orange);
            area(box, [this, i] { group_ = i; });
            at += wide + 6;
        }
        y += 38;
    }
    if (group_ < groups_.size()) draw_group(canvas, groups_[group_], y);
}

void EditorPage::draw_background(Canvas& canvas, float scale) {
    auto& scenes = editor_.scenes();
    if (scenes.count() == 0) {
        float y = 200;
        for (const auto& line : wrap(tr("Gli sfondi si possono cambiare solo con la grafica in alta definizione. Installa di nuovo il gioco scegliendo anche il file f1-hd.dat: le altre modifiche e i salvataggi restano.", "Backgrounds can only be changed with the high-definition graphics. Install the game again and choose the file f1-hd.dat too: other changes and saved games stay."),
                                     20, 840, 6))
            canvas.text(line, 60, y, 20, y > 200 ? lilac : white), y += 32;
        return;
    }
    const Box box{left, list_top - 4, right - left, 340};
    draw_picture(canvas, box, scale);
    float y = box.y + box.h + 24;
    canvas.text(shorten(editor_.name(section_, number_), 22, 300), left, y, 22, white);
    canvas.text(images_[which_].hint, left, y + 26, 15, grey);
    button(canvas, {right - 285, y - 14, 165, 32}, images_[which_].change, [this] { host_.choose(tr("Scegli il nuovo sfondo", "Choose the new background"), &image_type, [this](const fs::path& file) { replace_picture(file); }); });
    button(canvas, {right - 110, y - 14, 110, 32}, tr("Esporta…", "Export…"), [this] { export_picture(); });
    y += 54;
    if (!current_) {
        canvas.text(tr("Il gioco installato è di una versione precedente: per vederli usa «Reinstalla o aggiorna».", "The installed game is an older version: to see them, use \"Reinstall or update\"."), left, y, 16, red);
        return;
    }
    const auto note = [&](const char* text) {
        for (const auto& line : wrap(text, 15, right - left, 2)) canvas.text(line, left, y, 15, grey), y += 17;
    };
    if (can_keep_team_) {
        const bool on = scenes.keeps_team(number_);
        const Box all{left, y - 12, 330, 24}, tick{left, y - 9, 18, 18};
        canvas.fill(tick, on ? orange : lilac, on ? 0xf08a00 : lilac, 4);
        if (!on) canvas.fill({tick.x + 2, tick.y + 2, 14, 14}, box_colour, box_colour, 3);
        canvas.text(tr("Colora con la squadra le stesse zone dell'originale", "Team colour in the same areas as the original"), left + 28, y, 16, hovers(all) ? white : lilac);
        area(all, [this, on] {
            attempt([&] {
                editor_.scenes().keep_team(number_, !on);
                refresh(true);
            });
        });
    } else if (scenes.has_film(number_)) {
        note(tr("Qui il gioco mostra anche un'animazione, che resta quella originale.", "The game also shows an animation here, which stays the original one."));
    } else if (scenes.has_team(number_)) {
        note(tr("Ha zone con il colore della squadra: per tenerle, esportalo e modificalo senza cambiare le misure.", "It has areas in the team's colour: to keep them, export it and edit it without changing its size."));
    }
}

void EditorPage::draw_car(Canvas& canvas, float scale) {
    const Box box{left, list_top - 4, right - left, 340};
    if (flat_) {
        draw_picture(canvas, box, scale);
    } else {
        canvas.fill(box, 0x7b7f92, 0x5f6376, 6);
        const int pixels_w = static_cast<int>(box.w * scale), pixels_h = static_cast<int>(box.h * scale);
        if (picture_.width && (drawn_picture_.empty() || drawn_width_ != pixels_w || drawn_height_ != pixels_h)) {
            if (!small_picture_.width) // turning it stays smooth
                for (small_picture_ = picture_; small_picture_.width > 1024;) small_picture_ = editor::halved(small_picture_);
            attempt([&] { paint(editor_.liveries().car(small_picture_, turn_, above_, pixels_w, pixels_h)); });
        }
        if (!drawn_picture_.empty()) canvas.picture(drawn_picture_, drawn_width_, drawn_height_, box);
        area(box, [this] {
            drag_ = [this, x = x_, y = y_, turn = turn_, above = above_](float) {
                turn_ = turn + (x_ - x) * 0.01;
                above_ = std::clamp(above + (y_ - y) * 0.01, -0.2, 1.5);
                drawn_picture_.clear();
            };
        });
    }
    float x = box.x + 10;
    for (const bool flat : {false, true}) {
        const std::string name = flat ? tr("Disegno", "Artwork") : tr("Auto in 3D", "Car in 3D");
        const Box tab{x, box.y + 10, Canvas::text_width(name, 16) + 24, 26};
        const bool here = flat == flat_;
        canvas.fill(tab, here ? 0xffb53c : hovers(tab) ? 0x5a2bb8 : panel, here ? 0xf08a00 : hovers(tab) ? violet : panel_end, 8);
        canvas.text(name, tab.x + 12, tab.y + 13, 16, here ? 0x1a1236 : lilac);
        area(tab, [this, flat] { flat_ = flat, drawn_picture_.clear(); });
        x += tab.w + 6;
    }
    float y = box.y + box.h + 24;
    canvas.text(shorten(editor_.name(section_, number_), 22, 300), left, y, 22, white);
    button(canvas, {right - 285, y - 14, 165, 32}, images_[which_].change, [this] { host_.choose(tr("Scegli la nuova livrea", "Choose the new livery"), &image_type, [this](const fs::path& file) { replace_picture(file); }); });
    button(canvas, {right - 110, y - 14, 110, 32}, tr("Esporta…", "Export…"), [this] { export_picture(); });
    y += 30;
    const auto note = [&](const std::string& text) {
        for (const auto& line : wrap(text, 15, right - left, 3)) canvas.text(line, left, y, 15, grey), y += 19;
    };
    note(images_[which_].hint + std::string(". ") + (flat_ ? tr("Va bene anche a 2048 x 2048.", "2048 x 2048 is fine too.") : tr("Trascina l'auto per girarla.", "Drag the car to turn it.")));
    if (number_ >= editor::Liveries::teams) note(tr("La usano le squadre senza una livrea propria che hanno questo colore.", "Teams of this colour without a livery of their own have it."));
}

void EditorPage::draw_list(Canvas& canvas) {
    const auto& options = list_->field.options;
    const int now = list_->field.number();
    const auto box = list_->box;
    canvas.fill({box.x - 2, box.y - 2, box.w + 4, box.h + 4}, orange, orange, 9);
    canvas.fill(box, 0x2a1d5c, 0x21184a, 8);
    for (std::size_t i = 0; i < list_->rows; ++i) {
        const auto& [value, name] = options[list_first_ + i];
        const Box row{box.x + 4, box.y + 4 + static_cast<float>(i) * option_height, box.w - 8, option_height};
        const bool over = row.contains(x_, y_);
        if (over) canvas.fill(row, 0x7a4be0, 0x5a2bb8, 6);
        float x = row.x + 8;
        if (list_->field.colour) {
            const auto colour = list_->field.colour(value);
            const auto rgb = static_cast<std::uint32_t>(colour[0] << 16 | colour[1] << 8 | colour[2]);
            canvas.fill({x, row.y + 7, 22, 14}, rgb, rgb, 4);
            x += 30;
        }
        canvas.text(shorten(name, 17, row.x + row.w - x - 10), x, row.y + option_height / 2, 17, value == now ? orange : over ? white : lilac);
        area(row, [this, chosen = value] {
            const auto field = list_->field;
            list_.reset();
            if (chosen != field.number()) field.set_number(chosen);
            refresh(false);
        });
    }
    if (options.size() > list_->rows) {
        const float all = static_cast<float>(options.size()), track = box.h - 8;
        canvas.fill({box.x + box.w - 8, box.y + 4 + track * static_cast<float>(list_first_) / all, 5, track * static_cast<float>(list_->rows) / all}, lilac, lilac, 2.5f);
    }
}

void EditorPage::draw_question(Canvas& canvas) {
    const Box box{200, 220, 560, 210};
    canvas.fill({box.x - 3, box.y - 3, box.w + 6, box.h + 6}, orange, orange, 17);
    canvas.fill(box, 0x2a1d5c, 0x1b1340, 14);
    float y = box.y + 40;
    for (const auto& line : wrap(question_->text, 20, box.w - 60, 4)) canvas.text(line, box.x + 30, y, 20, white), y += 29;
    const auto count = static_cast<float>(question_->answers.size());
    const float wide = (box.w - 60 - 14 * (count - 1)) / count;
    float x = box.x + 30;
    bool strong = true;
    for (const auto& answer : question_->answers) {
        button(canvas, {x, box.y + box.h - 60, wide, 40}, answer.label, [this, choose = answer.choose] {
            question_.reset();
            choose();
        }, strong, 18);
        strong = false;
        x += wide + 14;
    }
}

void EditorPage::draw(Canvas& canvas, float scale) {
    areas_.clear();
    std::string status = message_;
    auto colour = failed_ ? red : green;
    if (status.empty()) {
        colour = editor_.changed() ? orange : lilac;
        status = editor_.changed()                        ? tr("Editor: modifiche non salvate", "Editor: unsaved changes")
                 : section_ == Editor::backgrounds ? tr("Editor: gli sfondi cambiano subito, anche nelle partite salvate", "Editor: backgrounds change at once, also in saved games")
                 : section_ == Editor::cars        ? tr("Editor: le livree cambiano dalla prossima partenza per una gara", "Editor: liveries change the next time you leave for a race")
                                                   : tr("Editor: le modifiche valgono per le nuove partite", "Editor: changes apply to new games");
    }
    canvas.text(shorten(status, 18, 760), 40, 84, 18, colour);
    draw_tabs(canvas);
    if (editor_.count(section_)) draw_entries(canvas);
    if (section_ == Editor::backgrounds) draw_background(canvas, scale);
    else if (section_ == Editor::cars) draw_car(canvas, scale);
    else draw_entry(canvas, scale);

    button(canvas, {40, 614, 100, 34}, tr("Indietro", "Back"), [this] { leave(false); });
    button(canvas, {148, 614, 154, 34}, tr("Ripristina tutto…", "Restore all…"), [this] { restore_all(); }, false, 16);
    const bool background = section_ == Editor::backgrounds;
    if (!background || (editor_.scenes().count() && editor_.scenes().changed(number_)))
        button(canvas, {left, 614, 170, 34}, tr("Rimetti l'originale", "Restore original"), [this] {
            end_typing(false);
            attempt([&] {
                editor_.restore(section_, number_);
                refresh(true);
                tell(section_ == Editor::backgrounds ? tr("È tornato l'originale", "The original is back") : tr("È tornato l'originale: premi Salva per tenerlo", "The original is back: press Save to keep it"));
            });
        });
    const bool changed = editor_.changed() || typing_;
    button(canvas, {right - 330, 614, 170, 34}, tr("Annulla modifiche", "Undo changes"), changed ? std::function<void()>([this] {
        end_typing(false);
        attempt([&] {
            editor_.discard();
            refresh(true);
            tell(tr("Tutto come all'ultimo salvataggio", "Everything as last saved"));
        });
    }) : nullptr);
    button(canvas, {right - 150, 610, 150, 42}, tr("Salva", "Save"), changed ? std::function<void()>([this] { save(); }) : nullptr, true, 22);

    // What is in front takes all clicks.
    if (list_ || question_) areas_.clear();
    if (list_) {
        area({0, 0, width, height}, [this] { list_.reset(); });
        draw_list(canvas);
    }
    if (question_) {
        area({0, 0, width, height}, [] {});
        draw_question(canvas);
    }
}

// Input
bool EditorPage::moved(float x, float y) {
    x_ = x, y_ = y;
    if (drag_) {
        drag_(x);
        return true;
    }
    int over = -1;
    for (std::size_t i = 0; i < areas_.size(); ++i)
        if (areas_[i].box.contains(x, y)) over = static_cast<int>(i);
    const bool other = over != hovered_;
    hovered_ = over;
    return other;
}
void EditorPage::clicked(float x, float y) {
    x_ = x, y_ = y;
    std::function<void()> choose;
    for (const auto& each : areas_)
        if (each.box.contains(x, y)) choose = each.choose;
    end_typing(true);
    failed_ = false;
    if (choose) choose(); // of before the text was done; fields read their values anew
}
void EditorPage::turned(int steps) {
    if (question_ || drag_) return;
    if (list_) {
        const auto last = static_cast<std::ptrdiff_t>(list_->field.options.size() - list_->rows);
        list_first_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(list_first_) + steps * 3, 0, last));
    } else {
        first_ = std::clamp(first_ + steps * 3, 0, std::max(0, editor_.count(section_) - list_rows));
    }
}
void EditorPage::pressed(desktop::Key key) {
    using desktop::Key;
    if (key == Key::escape) {
        if (question_) question_.reset();
        else if (list_) list_.reset();
        else if (typing_) end_typing(false);
        else leave(false);
        return;
    }
    if (question_ || list_) return;
    if (key == Key::tab) { // to the next field with a text or number
        if (group_ >= groups_.size()) return;
        const auto count = groups_[group_].fields.size();
        const auto from = typing_ ? typing_->place + 1 : 0;
        end_typing(true);
        for (std::size_t i = 0; i < count; ++i) {
            const auto at = (from + i) % count;
            const auto field = groups_[group_].fields[at];
            if (!can_type(field)) continue;
            begin_typing(field, at, 0, 17, 1e6f);
            typing_->fresh = true;
            return;
        }
        return;
    }
    if (!typing_) {
        if (key == Key::up) select(number_ - 1);
        if (key == Key::down) select(number_ + 1);
        return;
    }
    auto& text = typing_->text;
    auto& caret = typing_->caret;
    const bool all = typing_->fresh;
    typing_->fresh = false;
    switch (key) {
    case Key::left: caret = before(text, caret); break;
    case Key::right: caret = after(text, caret); break;
    case Key::home: caret = 0; break;
    case Key::end: caret = text.size(); break;
    case Key::backspace:
        if (all) text.clear(), caret = 0;
        if (caret) {
            const auto start = before(text, caret);
            text.erase(start, caret - start);
            caret = start;
        }
        break;
    case Key::erase:
        if (all) text.clear(), caret = 0;
        text.erase(caret, after(text, caret) - caret);
        break;
    case Key::enter: end_typing(true); break;
    default: break;
    }
}
void EditorPage::typed(const std::string& text) {
    if (!typing_) return;
    auto& typing = *typing_;
    const auto& field = typing.field;
    const bool number = field.kind == Field::Kind::number;
    if ((number || field.digits) && text.find_first_not_of("0123456789") != std::string::npos) return;
    if (typing.fresh) typing.text.clear(), typing.caret = 0, typing.fresh = false;
    const auto most = number ? std::to_string(field.most).size() : static_cast<std::size_t>(field.most);
    if (characters(typing.text) + characters(text) > most) return;
    typing.text.insert(typing.caret, text);
    typing.caret += text.size();
}
void EditorPage::dropped(const fs::path& file) {
    if (question_ || list_ || images_.empty()) return;
    end_typing(true);
    replace_picture(file);
}
