#pragma once
// The level editor's screen (issue #229, docs/LEVEL_EDITOR.md): the level
// drawn from its own chunks with a camera free to go anywhere in it, a box
// for every object, and the editor's own small menu. What is edited and how
// it is saved is runtime/level_editor.h; this draws it and turns keys, the
// mouse (a touch screen's taps too) and a controller into edits. The app
// holds the game while it is open and carries out what it asks for
// (take_request): saving, a TEST, leaving.
#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

#include "platform/ui.h"
#include "runtime/level_editor.h"

namespace chaotix {

class LevelEditorView {
public:
    enum class Mode { Objects, PlaneA, PlaneB };
    enum class Request { None, Save, Test, Exit, SaveExit, Discard };

    ~LevelEditorView() { end(); }

    bool open() const { return doc_ != nullptr; }
    // Opens on `doc` (which the app keeps, and must outlive the view's use of
    // it), its camera centred on (x, y) of plane A.
    void begin(level_editor::Doc* doc, SDL_Renderer* renderer, int x, int y);
    void end();
    level_editor::Doc* doc() const { return doc_; }

    // Input. Each returns true when it was the editor's.
    bool on_key(SDL_Keycode key, SDL_Keymod mod);
    bool on_pad(Uint8 button);
    void on_pad_up(Uint8 button);
    void on_mouse_down(float x, float y, int button);
    void on_mouse_up(float x, float y, int button);
    void on_mouse_move(float x, float y);
    void on_wheel(float dy, float x, float y);
    // Every pass: what is held (the arrows, the sticks), to scroll and
    // carry, `dt` seconds since the last.
    struct Held {
        float move_x = 0, move_y = 0;  // -1..1: the arrows / WASD / left stick / d-pad
        float zoom = 0;                // -1..1: the right stick, up zooms in
        bool fast = false;             // Shift
    };
    void update(double dt, const Held& held);
    void draw(ui::Ui& g, SDL_Renderer* renderer);

    Request take_request() {
        const Request r = request_;
        request_ = Request::None;
        return r;
    }
    // A line shown over the map for a few seconds ("SAVED", why not).
    void say(const std::string& text);

    // For tests and screenshots.
    Mode mode() const { return mode_; }
    void set_mode(Mode m);
    int selected() const { return selected_; }
    int chunk() const { return chunk_[plane()]; }
    bool menu_open() const { return menu_ != Menu::None; }
    std::string describe() const;

private:
    enum class Menu { None, Main, Bounds, Confirm };
    struct Row {
        std::string label;
        std::string value;            // empty: an action
        int id = 0;
    };

    int plane() const { return mode_ == Mode::PlaneB ? 1 : 0; }
    float base_zoom() const;          // screen pixels per level pixel at "1X"
    float zoom() const;
    void clamp_camera();
    // Screen to level pixels and back, for the plane shown.
    void to_level(float sx, float sy, float& lx, float& ly) const;
    void to_screen(float lx, float ly, float& sx, float& sy) const;
    // Where edits go: the mouse while it is used, else the middle of the map.
    void pointer_level(int& lx, int& ly) const;
    void zoom_by(int steps, float sx, float sy);
    void build_atlas(SDL_Renderer* renderer, int plane);
    void act();                       // A / Enter / a click: the mode's action at the pointer
    void paint_at(int lx, int ly);
    void pick_chunk_at(int lx, int ly);
    void add_object_at(int lx, int ly);
    void delete_selected();
    void step_kind(int delta);
    void step_chunk(int delta);
    void step_param(int delta);
    void open_menu(Menu m);
    void build_menu();
    void menu_key(int dx, int dy, bool enter, bool back);
    void menu_do(const Row& r, int step);
    void draw_map(ui::Ui& g, SDL_Renderer* renderer);
    void draw_objects(ui::Ui& g);
    void draw_bars(ui::Ui& g);
    void draw_menu(ui::Ui& g);

    level_editor::Doc* doc_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::array<SDL_Texture*, 2> atlas_{};
    std::array<int, 2> atlas_chunks_{};
    Mode mode_ = Mode::Objects;
    float cam_x_ = 0, cam_y_ = 0;     // level pixels at the map's top left
    int zoom_step_ = 3;               // into kZooms
    float width_ = 1280, height_ = 720;
    // The pointer: the mouse's place, and whether it is the one in use (a
    // key or a controller since puts edits at the middle of the map).
    float mouse_x_ = 0, mouse_y_ = 0;
    bool use_mouse_ = false;
    bool pad_last_ = false;
    // A drag: moving an object, painting, or the map itself.
    enum class Drag { None, Object, Paint, Pan } drag_ = Drag::None;
    float drag_x_ = 0, drag_y_ = 0, drag_cam_x_ = 0, drag_cam_y_ = 0;
    int grab_dx_ = 0, grab_dy_ = 0;
    bool stroke_changed_ = false;
    bool carrying_ = false;           // a controller carrying the selection
    bool pad_a_held_ = false;         // a controller's A held over chunks: painting
    int selected_ = -1;
    int kind_ = 0;                    // into object_kinds: what ADD adds
    std::array<int, 2> chunk_{{1, 1}};
    double zoom_repeat_ = 0;
    Menu menu_ = Menu::None;
    std::vector<Row> rows_;
    int row_ = 0;
    std::string message_;
    uint64_t message_until_ = 0;
    Request request_ = Request::None;
    std::vector<SDL_FRect> row_rects_;
    std::vector<std::pair<int, SDL_FRect>> strip_rects_;  // chunk thumbnails under the map
};

} // namespace chaotix
