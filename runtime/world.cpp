#include "world.hpp"

#include "guest.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>

namespace {
using Vector = std::array<float, 3>;
using Address = std::uint32_t;

// The structures of the 3D library in the game's memory.
#pragma pack(push, 1)
struct Actor { // a thing in the tree
    Address next, previous, children, parent;
    std::uint16_t depth;
    std::uint8_t type, unused1;
    Address name, model, material;
    std::uint8_t style, unused2[7];
    std::uint16_t placing, unused3;
    float matrix[12]; // four rows of three, the last one is the place
    Address data;
};
static_assert(sizeof(Actor) == 0x60);
struct GuestModel {
    std::uint32_t unused;
    Address name, corners, faces;
    std::uint16_t corner_count, face_count;
};
struct GuestCorner {
    float x, y, z, u, v;
    std::uint8_t unused[20];
};
struct Face {
    std::uint16_t corners[3], unused;
    Address material;
    std::uint8_t unused2[28];
};
static_assert(sizeof(GuestCorner) == 40 && sizeof(Face) == 40);
struct GuestMaterial {
    std::uint32_t unused;
    Address name;
    std::uint8_t unused2[0x1c];
    float at[6];
    std::uint8_t first_colour, colours, unused3[2];
    Address texture;
};
static_assert(sizeof(GuestMaterial) == 0x44);
struct GuestTexture {
    std::uint32_t unused;
    Address name, pixels;
    std::uint8_t unused2[0x1c];
    std::uint32_t row;
    std::uint8_t unused3[8];
    std::uint16_t width, height;
};
static_assert(sizeof(GuestTexture) == 0x38);
struct Lens {
    std::uint32_t name;
    std::uint8_t type, unused;
    std::uint16_t angle; // from top to bottom; 65536 is a full turn
};
#pragma pack(pop)
enum Type : std::uint8_t { a_model = 1, a_light = 2 };
enum Placing : std::uint16_t { by_matrix = 0, by_rigid_matrix = 1, by_place = 5, not_moved = 6 };
constexpr std::uint8_t hidden = 1;

template <class T>
T at(Address address) {
    T value;
    std::memcpy(&value, guest_pointer(address), sizeof value);
    return value;
}

using Matrix = std::array<float, 12>; // as the game's
constexpr Matrix unmoved{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};

Matrix times(const Matrix& a, const Matrix& b) { // first a, then b
    Matrix result;
    for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t column = 0; column < 3; ++column) {
            float sum = row == 3 ? b[9 + column] : 0;
            for (std::size_t i = 0; i < 3; ++i) sum += a[row * 3 + i] * b[i * 3 + column];
            result[row * 3 + column] = sum;
        }
    return result;
}

bool own_matrix(const Actor& actor, Matrix& matrix) {
    matrix = unmoved;
    switch (actor.placing) {
    case by_matrix: case by_rigid_matrix: std::memcpy(matrix.data(), actor.matrix, sizeof matrix); return true;
    case by_place: std::memcpy(&matrix[9], actor.matrix, 3 * sizeof(float)); return true;
    case not_moved: return true;
    default: return false; // the game uses no other one
    }
}

void turn_round(const Matrix& from, float* to) { // the rows become columns
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t column = 0; column < 4; ++column) to[row * 4 + column] = from[column * 3 + row];
}

World::Kind kind_of(Address name, bool pierced) {
    std::string text;
    if (name)
        for (const auto* c = guest_pointer(name); *c && text.size() < 16; ++c) text += static_cast<char>(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    const auto begins = [&](const char* with) { return text.compare(0, std::strlen(with), with) == 0; };
    if (begins("CAR_")) return World::Kind::car;
    if (begins("WASSER")) return World::Kind::water;
    if (begins("STRASSE") || begins("ASPHALT")) return World::Kind::road;
    if (begins("BOXGLAS")) return World::Kind::glass;
    for (const char* plant : {"TANNE", "PALME", "PAPPEL", "BUSCH", "REDWOOD", "WALD"})
        if (begins(plant)) return World::Kind::plant;
    return pierced ? World::Kind::plant : World::Kind::plain;
}

// What is known of a model from the last picture.
struct Known {
    GuestModel is;
    std::uint64_t checksum;
    std::uint32_t index;             // in the shapes
    std::vector<Address> materials;  // of its faces; 0 is that of the thing
};
std::unordered_map<Address, Known> models;
std::shared_ptr<const World::Shapes> shapes;
unsigned turn = 0;

bool same(const GuestModel& a, const GuestModel& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

std::uint64_t checksum(const GuestModel& model) {
    std::uint64_t sum = 0xcbf29ce484222325;
    const auto add = [&](Address from, std::size_t size) {
        for (std::size_t i = 0; i + 8 <= size; i += 8) {
            std::uint64_t value;
            std::memcpy(&value, guest_pointer(from) + i, sizeof value);
            sum = (sum ^ value) * 0x100000001b3;
        }
    };
    add(model.corners, model.corner_count * sizeof(GuestCorner));
    add(model.faces, model.face_count * sizeof(Face));
    return sum;
}

struct Found { // in the tree
    Address actor, model, material;
    Matrix matrix;
    bool shown;
};

struct Tree {
    std::vector<Found> found;
    Matrix sun{};
    bool has_sun = false;
    void walk(Address address, const Matrix& parent, std::uint8_t style, Address model, Address material, int depth) {
        for (int count = 0; address && count < 20000; ++count) {
            const auto actor = at<Actor>(address);
            const auto here = address;
            address = actor.next;
            Matrix own;
            if (!own_matrix(actor, own)) continue;
            const auto matrix = actor.placing == not_moved ? parent : times(own, parent);
            const auto own_style = actor.style ? actor.style : style;
            const auto own_model = actor.model ? actor.model : model, own_material = actor.material ? actor.material : material;
            if (actor.type == a_model && own_model) found.push_back({here, own_model, own_material, matrix, own_style != hidden});
            if (actor.type == a_light && !has_sun) sun = matrix, has_sun = true;
            if (actor.children && depth < 32) walk(actor.children, matrix, own_style, own_model, own_material, depth + 1);
        }
    }
};

Vector minus(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector cross(const Vector& a, const Vector& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float length(const Vector& a) { return std::sqrt(dot(a, a)); }

class Reader {
public:
    explicit Reader(const world::FindTexture& texture) : texture_(texture) {}

    World::Material material(Address address) {
        World::Material material;
        if (!address) return material;
        const auto from = at<GuestMaterial>(address);
        std::copy(std::begin(from.at), std::end(from.at), material.at);
        material.number = static_cast<std::uint8_t>(from.first_colour + from.colours);
        if (!from.texture) return material;
        const auto map = at<GuestTexture>(from.texture);
        material.texture = texture_(map.pixels, map.row, map.width, map.height);
        material.kind = kind_of(map.name, false);
        return material;
    }

    void add(World::Shapes& shapes, const GuestModel& model, Address usual_material, std::vector<Address>& used) {
        struct Whole {
            World::Triangle triangle;
            std::array<Vector, 3> places;
            Vector normal; // as long as the triangle is large
        };
        std::vector<Whole> closed, pierced;
        const auto corners = [&](std::uint32_t i) { return at<GuestCorner>(model.corners + i * static_cast<std::uint32_t>(sizeof(GuestCorner))); };
        std::vector<World::Material> looks;
        for (std::uint32_t i = 0; i < model.face_count; ++i) {
            const auto face = at<Face>(model.faces + i * static_cast<std::uint32_t>(sizeof(Face)));
            if (std::any_of(std::begin(face.corners), std::end(face.corners), [&](auto c) { return c >= model.corner_count; })) continue;
            auto place = std::find(used.begin(), used.end(), face.material);
            if (place == used.end()) {
                used.push_back(face.material), place = used.end() - 1;
                looks.push_back(material(face.material ? face.material : usual_material));
            }
            const auto& look = looks[static_cast<std::size_t>(place - used.begin())];
            Whole whole{};
            for (std::size_t c = 0; c < 3; ++c) {
                const auto corner = corners(face.corners[c]);
                whole.places[c] = {corner.x, corner.y, corner.z};
                whole.triangle.at[c][0] = corner.u, whole.triangle.at[c][1] = corner.v;
            }
            whole.normal = cross(minus(whole.places[1], whole.places[0]), minus(whole.places[2], whole.places[0]));
            const float size = length(whole.normal);
            if (!(size > 1e-9f)) continue;
            whole.triangle.material = static_cast<std::uint32_t>(place - used.begin());
            const auto& t = whole.triangle.at;
            whole.triangle.detail = std::sqrt(std::fabs((t[1][0] - t[0][0]) * (t[2][1] - t[0][1]) - (t[2][0] - t[0][0]) * (t[1][1] - t[0][1])) / size);
            (has_holes(look, whole.triangle) ? pierced : closed).push_back(whole);
        }
        World::Model to;
        to.first = static_cast<std::uint32_t>(shapes.triangles.size());
        to.closed = static_cast<std::uint32_t>(closed.size()), to.pierced = static_cast<std::uint32_t>(pierced.size());
        closed.insert(closed.end(), pierced.begin(), pierced.end());
        std::map<Vector, std::vector<std::size_t>> around; // triangles at each place, for cars
        for (std::size_t i = 0; i < closed.size(); ++i)
            if (looks[closed[i].triangle.material].kind == World::Kind::car)
                for (const auto& place : closed[i].places) around[place].push_back(i);
        for (auto& whole : closed) {
            const float size = length(whole.normal);
            for (std::size_t c = 0; c < 3; ++c) {
                Vector sum = whole.normal;
                const auto others = around.find(whole.places[c]);
                if (others != around.end()) {
                    sum = {};
                    constexpr float round = 0.6f; // cosine of the angle up to which it is no edge
                    for (const auto other : others->second)
                        if (const auto& n = closed[other].normal; dot(n, whole.normal) >= round * length(n) * size)
                            for (std::size_t k = 0; k < 3; ++k) sum[k] += n[k];
                }
                const float all = length(sum);
                for (std::size_t k = 0; k < 3; ++k) whole.triangle.normals[c][k] = all > 0 ? sum[k] / all : whole.normal[k] / size;
                shapes.places.push_back(whole.places[c]);
            }
            shapes.triangles.push_back(whole.triangle);
        }
        shapes.models.push_back(to);
    }

private:
    const world::FindTexture& texture_;

    static bool has_holes(const World::Material& look, const World::Triangle& triangle) {
        if (!look.texture) return false;
        const auto& texture = *look.texture;
        float low[2] = {1e9f, 1e9f}, high[2] = {-1e9f, -1e9f};
        for (const auto& corner : triangle.at)
            for (std::size_t i = 0; i < 2; ++i) {
                const float here = corner[0] * look.at[i] + corner[1] * look.at[2 + i] + look.at[4 + i];
                low[i] = std::min(low[i], here), high[i] = std::max(high[i], here);
            }
        const auto range = [](float from, float to, int size, int& first, int& last) {
            first = 0, last = size - 1;
            if (!(from >= 0 && to <= 1)) return; // it repeats itself
            first = std::clamp(static_cast<int>(from * static_cast<float>(size)), 0, size - 1);
            last = std::clamp(static_cast<int>(to * static_cast<float>(size)), 0, size - 1);
        };
        int left, right, top, bottom;
        range(low[0], high[0], texture.width, left, right);
        range(low[1], high[1], texture.height, top, bottom);
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x)
                if (!texture.numbers[static_cast<std::size_t>(y * texture.width + x)]) return true;
        return false;
    }
};
}

std::shared_ptr<const World> world::read(std::uint32_t camera, int weather, const FindTexture& texture) {
    if (!camera) return nullptr;
    auto result = std::make_shared<World>();
    result->weather = weather;
    const auto eye = at<Actor>(camera);
    if (!eye.data) return nullptr;
    constexpr float turn_angle = 6.2831853f / 65536;
    result->half_height = std::tan(static_cast<float>(at<Lens>(eye.data).angle) * turn_angle / 2);
    if (!(result->half_height > 0.001f && result->half_height < 100)) return nullptr;
    Matrix place;
    if (!own_matrix(eye, place)) return nullptr;
    Address root = eye.parent;
    for (int depth = 0; root && depth < 32; ++depth) {
        const auto actor = at<Actor>(root);
        Matrix own;
        if (!own_matrix(actor, own)) return nullptr;
        place = times(place, own);
        if (!actor.parent) break;
        root = actor.parent;
    }
    if (!root) return nullptr;
    turn_round(place, result->camera);

    Tree tree;
    const auto top = at<Actor>(root);
    Matrix whole;
    if (!own_matrix(top, whole)) return nullptr;
    tree.walk(top.children, whole, top.style, top.model, top.material, 0);
    if (tree.found.empty()) return nullptr;
    // Lights shine along -z.
    const float bright = tree.has_sun ? std::sqrt(tree.sun[6] * tree.sun[6] + tree.sun[7] * tree.sun[7] + tree.sun[8] * tree.sun[8]) : 0;
    if (bright > 0) for (std::size_t i = 0; i < 3; ++i) result->sun[i] = tree.sun[6 + i] / bright;
    else result->sun[0] = 0.4f, result->sun[1] = 0.8f, result->sun[2] = 0.45f;

    // Another circuit has other models, maybe at the same place in memory. A
    // part of them is looked at each time.
    constexpr unsigned parts = 16;
    ++turn;
    bool changed = !shapes;
    unsigned number = 0;
    for (const auto& found : tree.found) {
        if (changed) break;
        const auto known = models.find(found.model);
        const auto now = at<GuestModel>(found.model);
        changed = known == models.end() || !same(known->second.is, now) || (++number % parts == turn % parts && checksum(now) != known->second.checksum);
    }
    Reader reader(texture);
    if (changed) {
        models.clear();
        auto made = std::make_shared<World::Shapes>();
        for (const auto& found : tree.found) {
            if (models.count(found.model)) continue;
            auto& known = models[found.model];
            known.is = at<GuestModel>(found.model), known.checksum = checksum(known.is);
            known.index = static_cast<std::uint32_t>(made->models.size());
            reader.add(*made, known.is, found.material, known.materials);
        }
        shapes = std::move(made);
    }
    result->shapes = shapes;

    std::unordered_map<Address, World::Material> looks;
    for (const auto& found : tree.found) {
        const auto& known = models[found.model];
        const auto& model = shapes->models[known.index];
        if (!found.shown || model.closed + model.pierced == 0) continue;
        World::Thing thing{known.index, static_cast<std::uint32_t>(result->materials.size()), {}, found.actor};
        turn_round(found.matrix, thing.place);
        for (const auto material : known.materials) {
            const auto address = material ? material : found.material;
            const auto there = looks.find(address);
            result->materials.push_back(there != looks.end() ? there->second : looks.emplace(address, reader.material(address)).first->second);
        }
        result->things.push_back(thing);
    }
    return result->things.empty() ? nullptr : result;
}
