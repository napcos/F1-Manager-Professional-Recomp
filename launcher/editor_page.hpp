#pragma once
#include "canvas.hpp"
#include "desktop.hpp"
#include "editor.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The page of the launcher that changes the data and pictures of the game.
// Places are in the units of the canvas. It draws everything anew each time,
// and remembers from that what can be clicked.
class EditorPage {
public:
    // What the page needs from the launcher.
    class Host {
    public:
        virtual ~Host() = default;
        // Without a type: a folder.
        virtual void choose(const std::string& title, const desktop::FileType* type, std::function<void(const std::filesystem::path&)> found) = 0;
        virtual void leave_editor(bool quit) = 0;
    };

    // "current" is whether the game knows the player's own backgrounds.
    EditorPage(const std::filesystem::path& program, bool current, Host& host);

    void draw(Canvas& canvas, float scale);
    bool moved(float x, float y); // whether to draw again
    void clicked(float x, float y);
    void released() { drag_ = nullptr; }
    void turned(int steps);
    void pressed(desktop::Key key);
    void typed(const std::string& text);
    void dropped(const std::filesystem::path& file);
    // When there is something to save, asks and returns false.
    bool may_quit();
    void language_changed();

private:
    struct Area {
        Box box;
        std::function<void()> choose;
    };
    struct Question {
        std::string text;
        struct Answer {
            std::string label;
            std::function<void()> choose;
        };
        std::vector<Answer> answers;
    };
    struct List { // of a choice
        editor::Field field;
        Box box;
        std::size_t rows;
    };
    struct Typing {
        editor::Field field;
        std::size_t place; // of the field in its group
        std::string text;
        std::size_t caret; // in bytes
        bool fresh; // the first character replaces everything
        float text_left, size;
    };

    editor::Editor editor_;
    bool current_;
    Host& host_;

    editor::Editor::Section section_ = editor::Editor::drivers;
    int number_ = 0, first_ = 0; // the entry, and the top one of the list
    std::size_t group_ = 0;
    std::vector<editor::Group> groups_;
    std::vector<editor::Image> images_;
    std::size_t which_ = 0;                                        // of them
    editor::Picture picture_;                                      // of the entry
    editor::Picture small_picture_;                                // of a livery
    std::vector<std::uint8_t> drawn_picture_;                      // as large as on the screen
    int drawn_width_ = 0, drawn_height_ = 0;
    bool can_keep_team_ = false; // of a background
    double turn_ = 2.4, above_ = 0.35; // from where the car is seen
    bool flat_ = false;                // whether its livery is shown instead

    std::vector<Area> areas_;
    int hovered_ = -1;
    float x_ = 0, y_ = 0;
    std::function<void(float)> drag_;
    std::optional<Typing> typing_;
    std::optional<List> list_;
    std::size_t list_first_ = 0;
    std::optional<Question> question_;
    std::string message_;
    bool failed_ = false;

    void go(editor::Editor::Section section);
    void select(int number);
    void refresh(bool picture);
    void attempt(const std::function<void()>& action); // shows what goes wrong
    void tell(const std::string& message) { message_ = message, failed_ = false; }

    void begin_typing(const editor::Field& field, std::size_t place, float left, float size, float x);
    void end_typing(bool keep);
    void open_list(const editor::Field& field, const Box& box);
    void replace_picture(const std::filesystem::path& file);
    void export_picture();
    void save();
    void leave(bool quit);
    void restore_all();

    bool hovers(const Box& box) const;
    void area(const Box& box, std::function<void()> choose);
    void button(Canvas& canvas, const Box& box, const std::string& label, std::function<void()> choose, bool strong = false, float size = 17);
    void draw_tabs(Canvas& canvas);
    void draw_entries(Canvas& canvas);
    void paint(const editor::Picture& picture);
    void draw_picture(Canvas& canvas, const Box& box, float scale);
    void draw_entry(Canvas& canvas, float scale);
    void draw_background(Canvas& canvas, float scale);
    void draw_car(Canvas& canvas, float scale);
    void draw_group(Canvas& canvas, const editor::Group& group, float y);
    void draw_field(Canvas& canvas, const editor::Field& field, std::size_t place, const Box& box);
    void draw_list(Canvas& canvas);
    void draw_question(Canvas& canvas);
};
