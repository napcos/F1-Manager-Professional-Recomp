#include "editor.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <stdexcept>

using recomp::Text;
using recomp::tr;
namespace editor {
namespace {
// Where things are in a record of each file. All numbers have 4 bytes; people,
// teams and engines count from 1, and 0 is none.
namespace driver {
constexpr int surname = 0x28, races = 0x4c, finished = 0x50, team = 0x5c, height = 0x68, country = 0x6c, age = 0x70, weight = 0x74, points = 0x78, poles = 0x7c,
              fastest = 0x80, wins = 0x84, titles = 0x88, crashes = 0x8c, contract = 0x90, salary = 0x94, point_bonus = 0x9c, title_bonus = 0xa0, intelligence = 0xa4,
              talent = 0xa8, character = 0xac, experience = 0xb0, form = 0xb8, concentration = 0xbc, motivation = 0xc0, aggression = 0xc4;
}
namespace engineer {
constexpr int character = 0x3c, team = 0x44, country = 0x4c, age = 0x50, contract = 0x54, salary = 0x58, point_bonus = 0x60, title_bonus = 0x64, motivation = 0x68,
              stars = 0x70, years = 0x74, years_here = 0x78, job = 0x7c;
}
namespace team {
constexpr int name = 4, short_name = 0x2c, town = 0x30, engine = 0x44, first_driver = 0x48, circuit = 0xd8, colour = 0xdc, building = 0x174, building_size = 0x14,
              buildings = 15, staff = 0x348, department = 0x48, star = 0xc;
}
namespace engine {
constexpr int maker = 0x20, price = 0x34, length = 0x38, width = 0x3c, height = 0x40, weight = 0x44, power = 0x48, stars = 0x4c, cylinders = 0x50, valves = 0x54,
              revolutions = 0x58, displacement = 0x60, angle = 0x68, curves = 0x70, curve_size = 800, points = 22, rank = 0xcec;
}
constexpr int sponsor_pictures = 0xc0;
namespace circuit {
constexpr int country = 0x50, podium = 0x78, podium_size = 44, podium_team = 40, notes = 0xfc, note_size = 60;
}

const std::vector<Text> countries{{"Germania", "Germany"}, {"Austria", "Austria"}, {"Francia", "France"}, {"Inghilterra", "England"}, {"Giappone", "Japan"},
    {"Finlandia", "Finland"}, {"Brasile", "Brazil"}, {"Italia", "Italy"}, {"Olanda", "Netherlands"}, {"Belgio", "Belgium"}, {"Svizzera", "Switzerland"},
    {"Portogallo", "Portugal"}, {"Canada", "Canada"}, {"Scozia", "Scotland"}, {"Irlanda", "Ireland"}, {"Australia", "Australia"},
    {"Argentina", "Argentina"}, {"San Marino", "San Marino"}, {"Monaco", "Monaco"}, {"Spagna", "Spain"}, {"Ungheria", "Hungary"}, {"Danimarca", "Denmark"},
    {"Svezia", "Sweden"}};
const std::vector<Text> characters{{"Sfrenato", "Wild"}, {"Determinato", "Determined"}, {"Bilanciato", "Balanced"}, {"Cortese", "Polite"},
    {"Mite", "Gentle"}};
const std::vector<Text> jobs{{"Progettista capo", "Chief designer"}, {"Ingegnere dello sviluppo", "Development engineer"},
    {"Capo aerodinamico", "Head of aerodynamics"}, {"Capo meccanico", "Chief mechanic"}, {"Direttore tecnico", "Technical director"}};
const std::vector<Text> colours{{"Giallo", "Yellow"}, {"Blu scuro", "Dark blue"}, {"Blu chiaro", "Light blue"}, {"Rosso scuro", "Dark red"},
    {"Rosso chiaro", "Light red"}, {"Verde scuro", "Dark green"}, {"Verde chiaro", "Light green"}, {"Oro", "Gold"}, {"Porpora scuro", "Dark purple"},
    {"Porpora chiaro", "Light purple"}, {"Ciano", "Cyan"}, {"Marrone", "Brown"}, {"Arancio", "Orange"}, {"Nero", "Black"}, {"Bianco", "White"},
    {"Giallo e rosso", "Yellow and red"}};
const std::vector<Text> departments{{"Progettazione", "Design"}, {"Fabbrica", "Factory"}, {"Galleria del vento", "Wind tunnel"},
    {"Centro assemblaggio", "Assembly hall"}, {"Rampa e gara", "Departure and race"}};
std::vector<std::string> texts(const std::vector<Text>& all) {
    std::vector<std::string> out;
    for (const auto& text : all) out.push_back(text.get());
    return out;
}
constexpr int most_buildings = 3, most_staff = 30, most_money = 99'999'999;

// Code page 850, from 80h on, as far as it has letters.
constexpr char32_t code_page[] = U"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒáíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐└┴┬├─┼ãÃ╚╔╩╦╠═╬¤ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀ÓßÔÒõÕµþÞÚÛÙýÝ¯´";
std::string to_utf8(char32_t c) {
    std::string out;
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += static_cast<char>(0xc0 | c >> 6), out += static_cast<char>(0x80 | (c & 63));
    else out += static_cast<char>(0xe0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 63)), out += static_cast<char>(0x80 | (c & 63));
    return out;
}
std::string from_game(const std::uint8_t* text, int room) {
    std::string out;
    for (int i = 0; i < room && text[i]; ++i) {
        const auto c = text[i];
        out += c < 0x80 ? std::string(1, static_cast<char>(c)) : c - 0x80u < std::size(code_page) - 1 ? to_utf8(code_page[c - 0x80]) : "?";
    }
    return out;
}
// Characters that the game does not have are left out.
std::string to_game(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        const std::size_t length = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        const auto one = text.substr(i, length);
        i += length;
        if (length == 1) {
            if (first >= 32) out += one;
            continue;
        }
        for (std::size_t k = 0; k + 1 < std::size(code_page); ++k)
            if (to_utf8(code_page[k]) == one) out += static_cast<char>(0x80 + k);
    }
    return out;
}

// The game goes by the last word, in capitals.
std::string surname_of(const std::string& name) {
    const auto end = name.find_last_not_of(' ');
    if (end == std::string::npos) return "";
    const auto space = name.find_last_of(' ', end);
    auto out = name.substr(space == std::string::npos ? 0 : space + 1, end - (space == std::string::npos ? 0 : space + 1) + 1);
    constexpr struct {
        const char *small, *large;
    } others[] = {{"à", "À"}, {"á", "Á"}, {"â", "Â"}, {"ã", "Ã"}, {"ä", "Ä"}, {"å", "Å"}, {"æ", "Æ"}, {"ç", "Ç"}, {"è", "È"}, {"é", "É"}, {"ê", "Ê"},
                  {"ë", "Ë"}, {"ì", "Ì"}, {"í", "Í"}, {"î", "Î"}, {"ï", "Ï"}, {"ñ", "Ñ"}, {"ò", "Ò"}, {"ó", "Ó"}, {"ô", "Ô"}, {"õ", "Õ"}, {"ö", "Ö"},
                  {"ø", "Ø"}, {"ù", "Ù"}, {"ú", "Ú"}, {"û", "Û"}, {"ü", "Ü"}, {"ý", "Ý"}};
    for (auto& c : out)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    for (const auto& other : others)
        for (std::size_t at = 0; (at = out.find(other.small, at)) != std::string::npos;) out.replace(at, std::string(other.small).size(), other.large);
    return out;
}

std::uint32_t word(const Bytes& bytes, std::size_t at) {
    return bytes[at] | std::uint32_t{bytes[at + 1]} << 8 | std::uint32_t{bytes[at + 2]} << 16 | std::uint32_t{bytes[at + 3]} << 24;
}
std::size_t place(int size, int number, int offset) { return static_cast<std::size_t>(size) * static_cast<std::size_t>(number) + static_cast<std::size_t>(offset); }
}

Editor::Editor(const std::filesystem::path& program)
    : files_(program), tables_{{{"DATA97_I/FAHRER.DAT", 568, Graphics::drivers, {}, {}},
                                {"DATA97_I/INGS.DAT", 148, Graphics::engineers, {}, {}},
                                {"DATA97_I/TEAMS.DAT", 1212, Graphics::teams, {}, {}},
                                {"DATA97_I/MOTOREN.DAT", 3324, Graphics::engines, {}, {}},
                                {"DATA97_I/SPONSOR.DAT", 432, Graphics::sponsors, {}, {}},
                                {"DATA97_I/STRINFO.DAT", 508, 17, {}, {}}}} {
    for (auto& table : tables_) {
        table.original = files_.original(table.file);
        if (table.original.size() != place(table.size, table.count, 0)) throw std::runtime_error(tr("I dati del gioco non sono quelli che conosco", "The game's data is not the data I know"));
    }
    load();
    backgrounds_ = std::make_unique<Backgrounds>(files_.folder() / "f1-hd.dat", files_.backgrounds());
}

void Editor::load() {
    for (auto& table : tables_) {
        table.contents = files_.read(table.file);
        if (table.contents.size() != table.original.size()) throw std::runtime_error(std::string(tr("Il file ", "The file ")) + table.file + tr(" modificato è danneggiato", " that was changed is damaged"));
        table.changed = false;
    }
    graphics_.reset();
    liveries_.reset();
    changed_ = false;
}
Graphics& Editor::graphics() {
    if (!graphics_) graphics_ = std::make_unique<Graphics>(files_);
    return *graphics_;
}

Liveries& Editor::liveries() {
    if (!liveries_) liveries_ = std::make_unique<Liveries>(files_, files_.folder() / "f1-hd.dat");
    return *liveries_;
}

const char* Editor::title(Section section) {
    constexpr Text titles[] = {{"Piloti", "Drivers"},   {"Ingegneri", "Engineers"}, {"Squadre", "Teams"}, {"Motori", "Engines"},
                               {"Sponsor", "Sponsors"}, {"Circuiti", "Circuits"},   {"Auto 3D", "3D cars"}, {"Sfondi", "Backgrounds"}};
    return titles[section].get();
}
int Editor::count(Section section) const { return section == backgrounds ? backgrounds_->count() : section == cars ? Liveries::count : tables_[section].count; }
std::string Editor::name(Section section, int number) const {
    if (section == backgrounds) return backgrounds_->name(number);
    if (section == cars) return number < Liveries::teams ? name(teams, number) : tr("Altre: ", "Others: ") + std::string(colours[static_cast<std::size_t>(number - Liveries::teams)].get());
    return text(section, number, section == teams ? team::name : 0, section == engines ? 32 : 40);
}

void Editor::touch(Section section) { tables_[section].changed = changed_ = true; }
int Editor::get(Section section, int number, int offset) const {
    const auto& table = tables_[section];
    return static_cast<int>(word(table.contents, place(table.size, number, offset)));
}
void Editor::set(Section section, int number, int offset, int value) {
    auto& table = tables_[section];
    const auto at = place(table.size, number, offset);
    for (std::size_t i = 0; i < 4; ++i) table.contents[at + i] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> 8 * i);
    touch(section);
}
std::string Editor::text(Section section, int number, int offset, int room) const {
    const auto& table = tables_[section];
    return from_game(&table.contents[place(table.size, number, offset)], room);
}
void Editor::set_text(Section section, int number, int offset, int room, const std::string& value) {
    auto& table = tables_[section];
    const auto text = to_game(value).substr(0, static_cast<std::size_t>(room - 1));
    const auto start = table.contents.begin() + static_cast<std::ptrdiff_t>(place(table.size, number, offset));
    std::fill_n(start, room, std::uint8_t{0});
    std::copy(text.begin(), text.end(), start);
    touch(section);
}

// Fields
Field Editor::number_field(const char* label, Section section, int number, int offset, int least, int most, const char* unit) {
    Field field{label, Field::Kind::number};
    field.least = least, field.most = most, field.unit = unit;
    field.number = [=] { return get(section, number, offset); };
    field.set_number = [=](int value) { set(section, number, offset, std::clamp(value, least, most)); };
    return field;
}
Field Editor::bar_field(const char* label, Section section, int number, int offset) {
    auto field = number_field(label, section, number, offset, 0, 100);
    field.kind = Field::Kind::bar;
    return field;
}
Field Editor::text_field(const char* label, Section section, int number, int offset, int room, int most, bool digits) {
    Field field{label, Field::Kind::text};
    field.most = most, field.digits = digits;
    field.text = [=] { return text(section, number, offset, room); };
    field.set_text = [=](const std::string& value) { set_text(section, number, offset, room, value); };
    return field;
}
Field Editor::choice_field(const char* label, Section section, int number, int offset, const std::vector<std::string>& names) {
    auto field = number_field(label, section, number, offset, 1, static_cast<int>(names.size()));
    field.kind = Field::Kind::choice;
    for (std::size_t i = 0; i < names.size(); ++i) field.options.emplace_back(static_cast<int>(i + 1), names[i]);
    return field;
}
Field Editor::name_field(Section section, int number) {
    auto field = text_field(tr("Nome", "Name"), section, number, 0, 40, 24);
    field.set_text = [=](const std::string& value) {
        if (surname_of(value).empty()) return; // the game needs one
        set_text(section, number, 0, 40, value);
        set_text(section, number, driver::surname, 20, surname_of(value));
    };
    return field;
}

std::vector<std::pair<int, std::string>> Editor::people(Section section, int job) const {
    std::vector<std::pair<int, std::string>> all;
    for (int i = 0; i < count(section); ++i) {
        if (job && get(section, i, engineer::job) != job) continue;
        const int team = get(section, i, section == drivers ? driver::team : engineer::team);
        all.emplace_back(i + 1, name(section, i) + " (" + (team > 0 && team <= count(teams) ? text(teams, team - 1, team::short_name, 4) : tr("libero", "free")) + ")");
    }
    return all;
}

// The other team gets the driver that this one had, as in the game's own editor.
void Editor::sign_driver(int team, int seat, int driver) {
    const int offset = team::first_driver + seat * 4, old = get(teams, team, offset);
    if (driver == old || driver < 1 || driver > count(drivers)) return;
    const int from = get(drivers, driver - 1, driver::team);
    if (from > 0 && from <= count(teams)) {
        for (int other = 0; other < 2; ++other)
            if (get(teams, from - 1, team::first_driver + other * 4) == driver) set(teams, from - 1, team::first_driver + other * 4, old);
    }
    if (old > 0) set(drivers, old - 1, driver::team, from);
    set(drivers, driver - 1, driver::team, team + 1);
    set(teams, team, offset, driver);
}
int Editor::engineer_of(int team, int job) const {
    for (int i = 0; i < count(engineers); ++i)
        if (get(engineers, i, engineer::team) == team + 1 && get(engineers, i, engineer::job) == job) return i + 1;
    return 0;
}
void Editor::sign_engineer(int team, int job, int engineer) {
    const int old = engineer_of(team, job);
    if (engineer == old || engineer < 1 || engineer > count(engineers)) return;
    if (old) set(engineers, old - 1, engineer::team, get(engineers, engineer - 1, engineer::team));
    set(engineers, engineer - 1, engineer::team, team + 1);
}

// A list with the kind of each building, in order.
int Editor::buildings(int team, int kind) const {
    int count = 0;
    for (int i = 0; i < team::buildings; ++i) count += get(teams, team, team::building + i * team::building_size) == kind;
    return count;
}
void Editor::set_buildings(int team, int kind, int count) {
    int counts[6] = {};
    for (int k = 1; k <= 5; ++k) counts[k] = std::min(k == kind ? count : buildings(team, k), most_buildings);
    int at = 0;
    for (int k = 1; k <= 5; ++k)
        for (int i = 0; i < counts[k]; ++i) set(teams, team, team::building + at++ * team::building_size, k);
    while (at < team::buildings) set(teams, team, team::building + at++ * team::building_size, 0);
}

// An engine has four lists of speeds, for the setup of the car, each followed
// by how long it takes to get there. The last speed is the highest.
int Editor::top_speed(int engine) const { return get(engines, engine, engine::curves + (engine::points - 1) * 4); }
void Editor::set_top_speed(int engine, int speed) {
    // From the original, so that rounding does not add up.
    const auto& table = tables_[engines];
    const auto original = [&](int offset) { return static_cast<int>(word(table.original, place(table.size, engine, offset))); };
    const double factor = static_cast<double>(speed) / original(engine::curves + (engine::points - 1) * 4);
    const auto scaled = [&](int offset) { set(engines, engine, offset, static_cast<int>(std::lround(original(offset) * factor))); };
    for (int list = 0; list < 4; ++list)
        for (int i = 0; i < engine::points; ++i) scaled(engine::curves + list * engine::curve_size + i * 4);
    scaled(engine::rank); // the game sorts the engines by this
}

Graphics::Offsets Editor::sponsor_offsets(int sponsor) const {
    Graphics::Offsets offsets;
    for (int i = 0; i < Graphics::sponsor_offsets; ++i) offsets.push_back(static_cast<std::uint32_t>(get(sponsors, sponsor, sponsor_pictures + i * 4)));
    return offsets;
}
void Editor::set_sponsor_offsets(int sponsor, const Graphics::Offsets& offsets) {
    for (int i = 0; i < Graphics::sponsor_offsets; ++i) set(sponsors, sponsor, sponsor_pictures + i * 4, static_cast<int>(offsets[static_cast<std::size_t>(i)]));
}

std::vector<Group> Editor::groups(Section section, int n) {
    const auto stat = [&](const char* label, int offset) { return number_field(label, section, n, offset, 0, 9999); };
    switch (section) {
    case drivers: {
        Field employer{tr("Squadra", "Team"), Field::Kind::text};
        employer.text = [=] {
            const int team = get(drivers, n, driver::team);
            return team > 0 && team <= count(teams) ? name(teams, team - 1) : std::string(tr("Libero", "None"));
        };
        employer.note = tr("si sceglie in Squadre", "chosen in Teams");
        return {{tr("Dati e contratto", "Data and contract"),
                 {name_field(section, n), choice_field(tr("Nazionalità", "Nationality"), section, n, driver::country, texts(countries)), number_field(tr("Età", "Age"), section, n, driver::age, 16, 70, tr("anni", "years")),
                  number_field(tr("Altezza", "Height"), section, n, driver::height, 140, 210, "cm"), number_field(tr("Peso", "Weight"), section, n, driver::weight, 40, 120, "kg"), employer,
                  number_field(tr("Stipendio di base", "Basic salary"), section, n, driver::salary, 0, most_money, "$"), number_field(tr("Sotto contratto", "Under contract"), section, n, driver::contract, 0, 60, tr("mesi", "months")),
                  number_field(tr("Bonus per punto", "Bonus per point"), section, n, driver::point_bonus, 0, most_money, "$"),
                  number_field(tr("Bonus per titolo mondiale", "Bonus per world title"), section, n, driver::title_bonus, 0, most_money, "$")}},
                {tr("Abilità", "Abilities"),
                 {choice_field(tr("Carattere", "Character"), section, n, driver::character, texts(characters)), bar_field(tr("Motivazione", "Motivation"), section, n, driver::motivation),
                  bar_field(tr("Esperienza", "Experience"), section, n, driver::experience), bar_field(tr("Talento", "Talent"), section, n, driver::talent), bar_field(tr("Forma", "Form"), section, n, driver::form),
                  bar_field(tr("Intelligenza", "Intelligence"), section, n, driver::intelligence), bar_field(tr("Concentrazione", "Concentration"), section, n, driver::concentration),
                  bar_field(tr("Aggressività", "Aggression"), section, n, driver::aggression)}},
                {tr("Carriera", "Career"),
                 {stat(tr("Titoli mondiali", "World titles"), driver::titles), stat(tr("Punti", "Points"), driver::points), stat(tr("Gare corse", "Races started"), driver::races), stat(tr("Vittorie", "Wins"), driver::wins),
                  stat(tr("Pole", "Pole positions"), driver::poles), stat(tr("Giri veloci", "Fastest laps"), driver::fastest), stat(tr("Gare finite", "Races finished"), driver::finished), stat(tr("Incidenti", "Crashes"), driver::crashes)}}};
    }
    case engineers: {
        Field employer{tr("Squadra", "Team"), Field::Kind::text};
        employer.text = [=] {
            const int team = get(engineers, n, engineer::team);
            return team > 0 && team <= count(teams) ? name(teams, team - 1) : std::string(tr("Libero", "None"));
        };
        employer.note = tr("si sceglie in Squadre", "chosen in Teams");
        Field job{tr("Lavoro", "Job"), Field::Kind::text};
        job.text = [=] {
            const int number = get(engineers, n, engineer::job);
            return number > 0 && number <= static_cast<int>(jobs.size()) ? jobs[static_cast<std::size_t>(number - 1)].get() : "-";
        };
        return {{tr("Dati e contratto", "Data and contract"),
                 {name_field(section, n), choice_field(tr("Nazionalità", "Nationality"), section, n, engineer::country, texts(countries)), number_field(tr("Età", "Age"), section, n, engineer::age, 18, 80, tr("anni", "years")),
                  job, employer, number_field(tr("Qualificazione", "Qualification"), section, n, engineer::stars, 1, 5, tr("stelle", "stars")),
                  number_field(tr("Stipendio di base", "Basic salary"), section, n, engineer::salary, 0, most_money, "$"),
                  number_field(tr("Sotto contratto", "Under contract"), section, n, engineer::contract, 0, 60, tr("mesi", "months")),
                  number_field(tr("Bonus per punto", "Bonus per point"), section, n, engineer::point_bonus, 0, most_money, "$"),
                  number_field(tr("Bonus per titolo mondiale", "Bonus per world title"), section, n, engineer::title_bonus, 0, most_money, "$")}},
                {tr("Abilità", "Abilities"),
                 {choice_field(tr("Carattere", "Character"), section, n, engineer::character, texts(characters)), bar_field(tr("Motivazione", "Motivation"), section, n, engineer::motivation),
                  number_field(tr("Esperienza professionale", "Professional experience"), section, n, engineer::years, 0, 60, tr("anni", "years")),
                  number_field(tr("Esperienza in F1", "Experience in F1"), section, n, engineer::years_here, 0, 60, tr("anni", "years"))}}};
    }
    case teams: {
        std::vector<std::string> circuit_names, engine_names;
        for (int i = 0; i < count(circuits); ++i) circuit_names.push_back(name(circuits, i));
        for (int i = 0; i < count(engines); ++i) engine_names.push_back(name(engines, i));
        auto colour = choice_field(tr("Colore", "Colour"), section, n, team::colour, texts(colours));
        colour.number = [=] {
            const auto offset = static_cast<std::uint32_t>(get(teams, n, team::colour));
            for (int i = 1; i <= Graphics::team_colours; ++i)
                if (Graphics::team_colour_offset(files_, i) == offset) return i;
            return 0;
        };
        colour.set_number = [=](int value) {
            const auto offset = static_cast<int>(Graphics::team_colour_offset(files_, value));
            set(teams, n, team::colour, offset);
            set(teams, n, team::colour + 4, offset + 772); // the same for another palette
        };
        colour.colour = [=](int value) { return graphics().team_colour(value); };
        std::vector<Field> staff;
        for (int seat = 0; seat < 2; ++seat) {
            auto field = choice_field(seat ? tr("Secondo pilota", "Second driver") : tr("Primo pilota", "First driver"), section, n, team::first_driver + seat * 4, {});
            field.options = people(drivers, 0);
            field.set_number = [=](int value) { sign_driver(n, seat, value); };
            staff.push_back(std::move(field));
        }
        for (int job = 1; job <= static_cast<int>(jobs.size()); ++job) {
            auto field = choice_field(jobs[static_cast<std::size_t>(job - 1)].get(), section, n, 0, {});
            field.options = people(engineers, job);
            field.number = [=] { return engineer_of(n, job); };
            field.set_number = [=](int value) { sign_engineer(n, job, value); };
            staff.push_back(std::move(field));
        }
        std::vector<Field> houses;
        for (int kind = 1; kind <= 5; ++kind) {
            auto field = number_field(departments[static_cast<std::size_t>(kind - 1)].get(), section, n, 0, 0, most_buildings, (tr("su ", "of ") + std::to_string(most_buildings)).c_str());
            field.number = [=] { return buildings(n, kind); };
            field.set_number = [=](int value) { set_buildings(n, kind, std::clamp(value, 0, most_buildings)); };
            houses.push_back(std::move(field));
        }
        std::vector<Field> mechanics;
        for (int stars = 5; stars >= 1; --stars)
            for (int kind = 0; kind < 5; ++kind) mechanics.push_back(number_field("", section, n, team::staff + kind * team::department + (stars - 1) * team::star, 0, most_staff));
        return {{tr("Squadra", "Team"),
                 {text_field(tr("Nome", "Name"), section, n, team::name, 40, 10), text_field(tr("Abbreviazione", "Abbreviation"), section, n, team::short_name, 4, 3),
                  text_field(tr("Città", "Town"), section, n, team::town, 20, 15), choice_field(tr("Circuito di base", "Home circuit"), section, n, team::circuit, circuit_names), colour,
                  choice_field(tr("Motore", "Engine"), section, n, team::engine, engine_names)}},
                {tr("Persone", "People"), std::move(staff)},
                {tr("Edifici", "Buildings"), std::move(houses)},
                {tr("Meccanici", "Mechanics"), std::move(mechanics), Group::Shape::table, {tr("Progetti", "Design"), tr("Fabbrica", "Factory"), tr("Galleria", "Tunnel"), tr("Assembl.", "Assembly"), tr("Rampa", "Race")}, {tr("5 stelle", "5 stars"), tr("4 stelle", "4 stars"), tr("3 stelle", "3 stars"), tr("2 stelle", "2 stars"), tr("1 stella", "1 star")}}};
    }
    case engines: {
        auto speed = number_field(tr("Velocità massima", "Top speed"), section, n, 0, 200, 400, "km/h");
        speed.number = [=] { return top_speed(n); };
        speed.set_number = [=](int value) { set_top_speed(n, std::clamp(value, 200, 400)); };
        return {{tr("Motore", "Engine"),
                 {text_field(tr("Nome", "Name"), section, n, 0, 32, 20), text_field(tr("Costruttore", "Maker"), section, n, engine::maker, 20, 12), speed,
                  number_field(tr("Potenza", "Power"), section, n, engine::power, 100, 1500, tr("CV", "hp")), number_field(tr("Affidabilità", "Reliability"), section, n, engine::stars, 1, 5, tr("stelle", "stars")),
                  number_field(tr("Prezzo", "Price"), section, n, engine::price, 0, most_money, "$")}},
                {tr("Dati tecnici", "Technical data"),
                 {text_field(tr("Cilindri", "Cylinders"), section, n, engine::cylinders, 4, 3), text_field(tr("Valvole", "Valves"), section, n, engine::valves, 4, 2, true),
                  text_field(tr("Giri al minuto", "Revs per minute"), section, n, engine::revolutions, 8, 5, true), text_field(tr("Cilindrata (cc)", "Displacement (cc)"), section, n, engine::displacement, 8, 4, true),
                  text_field(tr("Angolo dei cilindri (gradi)", "Cylinder angle (degrees)"), section, n, engine::angle, 8, 3, true), number_field(tr("Peso", "Weight"), section, n, engine::weight, 50'000, 300'000, "g"),
                  number_field(tr("Lunghezza", "Length"), section, n, engine::length, 100, 2000, "mm"), number_field(tr("Larghezza", "Width"), section, n, engine::width, 100, 2000, "mm"),
                  number_field(tr("Altezza", "Height"), section, n, engine::height, 100, 2000, "mm")}}};
    }
    case sponsors: return {{tr("Sponsor", "Sponsors"), {text_field(tr("Nome", "Name"), section, n, 0, 40, 18)}}};
    case circuits: {
        constexpr Text places[] = {{"1° classificato", "First place"}, {"2° classificato", "Second place"}, {"3° classificato", "Third place"}};
        std::vector<Field> podium, notes;
        for (int i = 0; i < 3; ++i) {
            const int at = circuit::podium + i * circuit::podium_size;
            podium.push_back(text_field(places[i].get(), section, n, at, circuit::podium_team, 14));
            podium.push_back(text_field(tr("Squadra", "Team"), section, n, at + circuit::podium_team, 4, 3));
        }
        for (int i = 0; i < 4; ++i) notes.push_back(text_field((tr("Riga ", "Line ") + std::to_string(i + 1)).c_str(), section, n, circuit::notes + i * circuit::note_size, circuit::note_size, 59));
        // The game finds its races by the names, so these must stay.
        Field fixed{tr("Nome", "Name"), Field::Kind::text};
        fixed.text = [=] { return name(section, n); };
        fixed.note = tr("non si cambia", "cannot change");
        return {{tr("Circuito", "Circuit"), {fixed, text_field(tr("Paese", "Country"), section, n, circuit::country, 40, 14)}},
                {tr("Ultimo podio", "Last podium"), std::move(podium)},
                {tr("Descrizione", "Description"), std::move(notes), Group::Shape::lines}};
    }
    case cars:
    case backgrounds: break;
    }
    return {};
}

std::vector<Image> Editor::images(Section section, int n) {
    const auto of = [&](const char* change, const char* hint, std::function<Picture()> show, std::function<void(const Picture&)> replace, std::string name = {}) {
        return Image{std::move(name), change, hint, show,
                     [this, replace](const std::filesystem::path& file) {
                         replace(decode_picture(read_file(file)));
                         changed_ = true;
                     },
                     [show](const std::filesystem::path& file) { write_file(file, encode_png(show())); }, "png"};
    };
    switch (section) {
    case drivers:
        return {of(tr("Cambia foto…", "Change photo…"), tr("Quadrata, meglio almeno 300 x 300", "Square, best at least 300 x 300"), [=] { return graphics().driver(n); }, [=](const Picture& p) { graphics().set_driver(n, p); })};
    case engineers:
        return {of(tr("Cambia foto…", "Change photo…"), tr("Quadrata, meglio almeno 300 x 300", "Square, best at least 300 x 300"), [=] { return graphics().engineer(n); }, [=](const Picture& p) { graphics().set_engineer(n, p); })};
    case teams:
        return {of(tr("Cambia logo…", "Change logo…"), tr("Meglio almeno 350 x 250, anche trasparente", "Best at least 350 x 250, may be transparent"), [=] { return graphics().logo(n); }, [=](const Picture& p) { graphics().set_logo(n, p); })};
    case engines: {
        const int logo = Graphics::logo_of_engine(n);
        std::string hint = tr("Meglio almeno 280 x 270, anche trasparente", "Best at least 280 x 270, may be transparent");
        for (int i = 0; i < count(engines); ++i)
            if (i != n && Graphics::logo_of_engine(i) == logo) hint = tr("Lo usa anche ", "Also used by ") + name(engines, i);
        return {of(tr("Cambia foto…", "Change photo…"), tr("Orizzontale, meglio almeno 1200 x 780", "Landscape, best at least 1200 x 780"), [=] { return graphics().engine(n); }, [=](const Picture& p) { graphics().set_engine(n, p); }, tr("Foto", "Photo")),
                of(tr("Cambia logo…", "Change logo…"), hint.c_str(), [=] { return graphics().engine_logo(logo); }, [=](const Picture& p) { graphics().set_engine_logo(logo, p); }, "Logo")};
    }
    case sponsors:
        return {of(tr("Cambia logo…", "Change logo…"), tr("Per menu e auto, meglio PNG trasparente", "For menus and car, best a transparent PNG"), [=] { return graphics().sponsor(n, sponsor_offsets(n)); },
                   [=](const Picture& p) {
                       auto offsets = sponsor_offsets(n);
                       graphics().set_sponsor(n, offsets, p);
                       set_sponsor_offsets(n, offsets);
                   }, "Logo"),
                of(tr("Cambia logo…", "Change logo…"), tr("Solo per auto e pilota, meglio largo", "Only for car and driver, best a wide one"), [=] { return graphics().sponsor_on_car(n, sponsor_offsets(n)); },
                   [=](const Picture& p) {
                       auto offsets = sponsor_offsets(n);
                       graphics().set_sponsor_on_car(n, offsets, p);
                       set_sponsor_offsets(n, offsets);
                   }, tr("Sull'auto", "On the car"))};
    case circuits: return {};
    case cars:
        return {of(tr("Cambia livrea…", "Change livery…"), tr("Esporta questa, modificala senza spostare le parti e rimettila", "Export this one, edit it without moving the parts and put it back"), [=] { return liveries().picture(n); }, [=](const Picture& p) { liveries().set(n, p); })};
    case backgrounds:
        return {Image{{}, tr("Cambia sfondo…", "Change picture…"), tr("Meglio 2568 x 1440. I pulsanti devono restare al loro posto", "Best 2568 x 1440. Buttons must stay in place"), [=] { return backgrounds_->picture(n); }, [=](const std::filesystem::path& file) { backgrounds_->replace(n, file); },
                     [=](const std::filesystem::path& file) { backgrounds_->export_to(n, file); }, backgrounds_->extension(n)}};
    }
    return {};
}

void Editor::save() {
    // Pictures first: the table of the sponsors points to them.
    if (graphics_) graphics_->save();
    if (liveries_) liveries_->save();
    for (auto& table : tables_) {
        if (table.changed) files_.write(table.file, table.contents);
        table.changed = false;
    }
    changed_ = false;
}
void Editor::discard() { load(); }

void Editor::restore(Section section, int n) {
    if (section == backgrounds) return backgrounds_->restore(n);
    if (section == cars) {
        liveries().restore(n);
        changed_ = true;
        return;
    }
    auto& table = tables_[section];
    // Who works where is a matter of several teams, so that stays.
    std::vector<std::pair<int, int>> kept;
    const auto keep = [&](int offset) { kept.emplace_back(offset, get(section, n, offset)); };
    if (section == drivers) keep(driver::team);
    if (section == engineers) keep(engineer::team);
    if (section == teams) keep(team::first_driver), keep(team::first_driver + 4);
    const auto start = static_cast<std::ptrdiff_t>(place(table.size, n, 0));
    std::copy_n(table.original.begin() + start, table.size, table.contents.begin() + start);
    touch(section);
    for (const auto& [offset, value] : kept) set(section, n, offset, value);
    if (!graphics_ && !files_.changed("USER_I.RSC") && !files_.changed("F1_I.RSC")) return;
    if (section == drivers) graphics().restore_driver(n);
    if (section == engineers) graphics().restore_engineer(n);
    if (section == teams) graphics().restore_logo(n);
    if (section == engines) graphics().restore_engine(n), graphics().restore_engine_logo(Graphics::logo_of_engine(n));
    if (section == sponsors) graphics().restore_sponsor(n);
}

void Editor::restore_all() {
    for (const auto& table : tables_) files_.restore(table.file);
    for (const char* name : {"USER_I.RSC", "F1_I.RSC", "3D.RSC"}) files_.restore(name);
    LargePictures(files_.large_pictures()).remove_all();
    for (int i = 0; i < backgrounds_->count(); ++i) backgrounds_->restore(i);
    load();
}
}
