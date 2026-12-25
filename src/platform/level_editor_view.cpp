#include "platform/level_editor_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "platform/award_art.h"

namespace chaotix {

namespace {

namespace col = award_art::color;
using ui::Font;

// Screen pixels per level pixel, as a part of the game's own size (the
// game's 224 lines filling the window's height is 1).
constexpr float kZooms[] = {1.0f / 16, 1.0f / 8, 1.0f / 4, 1.0f / 2, 1.0f, 2.0f, 3.0f};
constexpr int kZoomCount = int(sizeof kZooms / sizeof kZooms[0]);
constexpr int kAtlasColumns = 16;  // chunks to a row of the atlas: 2048 pixels
constexpr int kChunk = 128;
// The screen the camera's bounds keep in view past right and bottom.
constexpr int kScreenW = 320, kScreenH = 224;

std::string hex(unsigned v, int digits) {
    char b[16];
    std::snprintf(b, sizeof b, "%0*X", digits, v);
    return b;
}

// A colour per kind of object, so the same kind looks the same everywhere.
ui::Color kind_colour(uint16_t type) {
    static const ui::Color k[] = {{255, 210, 40}, {232, 52, 146}, {96, 200, 255}, {110, 216, 152},
                                  {255, 140, 60}, {180, 120, 255}, {240, 240, 240}, {255, 96, 96}};
    return k[(type >> 2) % 8];
}

const char* mode_name(LevelEditorView::Mode m) {
    return m == LevelEditorView::Mode::Objects ? "OBJECTS" : m == LevelEditorView::Mode::PlaneA ? "PLANE A" : "PLANE B";
}

uint64_t now_ms() { return SDL_GetTicks(); }

} // namespace

void LevelEditorView::begin(level_editor::Doc* doc, SDL_Renderer* renderer, int x, int y) {
    end();
    doc_ = doc;
    renderer_ = renderer;
    mode_ = Mode::Objects;
    selected_ = -1;
    kind_ = 0;
    menu_ = Menu::None;
    drag_ = Drag::None;
    carrying_ = pad_a_held_ = false;
    zoom_step_ = 3;
    request_ = Request::None;
    for (int p = 0; p < 2; ++p) {
        build_atlas(renderer, p);
        chunk_[size_t(p)] = std::min(1, std::max(0, level_editor::chunk_count(doc_->level, p) - 1));
    }
    if (renderer) {
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer, &w, &h);
        if (w > 0 && h > 0) { width_ = float(w); height_ = float(h); }
    }
    const float z = zoom();
    cam_x_ = float(x) - width_ / z * 0.5f;
    cam_y_ = float(y) - height_ / z * 0.5f;
    // At first the level fills the screen where it is big enough (near its
    // edges the view is moved in); scrolling may go half a screen past them.
    const float lw = float(level_editor::columns(doc_->level, plane()) * kChunk);
    const float lh = float(level_editor::rows(doc_->level, plane()) * kChunk);
    if (lw > width_ / z) cam_x_ = std::clamp(cam_x_, 0.0f, lw - width_ / z);
    if (lh > height_ / z) cam_y_ = std::clamp(cam_y_, 0.0f, lh - height_ / z);
    clamp_camera();
}

void LevelEditorView::end() {
    for (auto& t : atlas_)
        if (t) { SDL_DestroyTexture(t); t = nullptr; }
    doc_ = nullptr;
    menu_ = Menu::None;
}

void LevelEditorView::build_atlas(SDL_Renderer* renderer, int plane) {
    const int n = level_editor::chunk_count(doc_->level, plane);
    atlas_chunks_[size_t(plane)] = n;
    if (!renderer || n <= 0) return;
    const int rows = (n + kAtlasColumns - 1) / kAtlasColumns;
    const int w = kAtlasColumns * kChunk, h = rows * kChunk;
    std::vector<uint32_t> pixels(size_t(w) * size_t(h), 0);
    for (int c = 0; c < n; ++c)
        level_editor::render_chunk(*doc_, plane, c, pixels.data() + size_t(c / kAtlasColumns) * kChunk * size_t(w) +
                                                       size_t(c % kAtlasColumns) * kChunk, w);
    SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return;
    SDL_UpdateTexture(t, nullptr, pixels.data(), w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    atlas_[size_t(plane)] = t;
}

float LevelEditorView::base_zoom() const { return std::max(1.0f, height_) / float(kScreenH); }
float LevelEditorView::zoom() const { return base_zoom() * kZooms[std::clamp(zoom_step_, 0, kZoomCount - 1)]; }

void LevelEditorView::set_mode(Mode m) {
    mode_ = m;
    drag_ = Drag::None;
    carrying_ = pad_a_held_ = false;
    clamp_camera();
}

void LevelEditorView::clamp_camera() {
    if (!doc_) return;
    const float z = zoom();
    const float vw = width_ / z, vh = height_ / z;
    const float lw = float(level_editor::columns(doc_->level, plane()) * kChunk);
    const float lh = float(level_editor::rows(doc_->level, plane()) * kChunk);
    cam_x_ = std::clamp(cam_x_, -vw * 0.5f, std::max(-vw * 0.5f, lw - vw * 0.5f));
    cam_y_ = std::clamp(cam_y_, -vh * 0.5f, std::max(-vh * 0.5f, lh - vh * 0.5f));
}

void LevelEditorView::to_level(float sx, float sy, float& lx, float& ly) const {
    const float z = zoom();
    lx = cam_x_ + sx / z;
    ly = cam_y_ + sy / z;
}

void LevelEditorView::to_screen(float lx, float ly, float& sx, float& sy) const {
    const float z = zoom();
    sx = (lx - cam_x_) * z;
    sy = (ly - cam_y_) * z;
}

void LevelEditorView::pointer_level(int& lx, int& ly) const {
    float x, y;
    if (use_mouse_) to_level(mouse_x_, mouse_y_, x, y);
    else to_level(width_ * 0.5f, height_ * 0.5f, x, y);
    lx = int(std::floor(x));
    ly = int(std::floor(y));
}

void LevelEditorView::zoom_by(int steps, float sx, float sy) {
    const int to = std::clamp(zoom_step_ + steps, 0, kZoomCount - 1);
    if (to == zoom_step_) return;
    float lx, ly;
    to_level(sx, sy, lx, ly);
    zoom_step_ = to;
    // The place under the pointer stays under it.
    const float z = zoom();
    cam_x_ = lx - sx / z;
    cam_y_ = ly - sy / z;
    clamp_camera();
}

void LevelEditorView::say(const std::string& text) {
    message_ = text;
    message_until_ = now_ms() + 3500;
}

// -- Edits -------------------------------------------------------------------

void LevelEditorView::paint_at(int lx, int ly) {
    if (lx < 0 || ly < 0) return;
    const int c = lx / kChunk, r = ly / kChunk;
    const int before = level_editor::cell(doc_->level, plane(), c, r);
    if (before < 0 || before == chunk_[plane()]) return;
    if (!stroke_changed_) {
        doc_->checkpoint();
        stroke_changed_ = true;
    }
    level_editor::set_cell(doc_->level, plane(), c, r, chunk_[plane()]);
}

void LevelEditorView::pick_chunk_at(int lx, int ly) {
    if (lx < 0 || ly < 0) return;
    const int v = level_editor::cell(doc_->level, plane(), lx / kChunk, ly / kChunk);
    if (v < 0) return;
    chunk_[plane()] = v;
    say("CHUNK " + hex(unsigned(v), 2));
}

void LevelEditorView::add_object_at(int lx, int ly) {
    const auto kinds = level_editor::object_kinds(doc_->level);
    if (kinds.empty()) { say("THIS LEVEL HAS NO OBJECTS TO COPY"); return; }
    const level_mods::Object k = kinds[size_t(std::clamp(kind_, 0, int(kinds.size()) - 1))];
    doc_->checkpoint();
    const int i = level_editor::add_object(doc_->level,
                                           {uint16_t(std::clamp(lx, 0, 0xFFFE)), uint16_t(std::clamp(ly, 0, 0xFFFF)), k.type, k.param});
    if (i < 0) {
        doc_->undo_last();
        say("NO MORE OBJECTS FIT (" + std::to_string(level_mods::kMaxObjects) + ")");
        return;
    }
    selected_ = i;
    say("ADDED " + hex(k.type, 4) + " / " + hex(k.param, 4));
}

void LevelEditorView::delete_selected() {
    if (selected_ < 0 || selected_ >= int(doc_->level.objects.size())) return;
    doc_->checkpoint();
    level_editor::delete_object(doc_->level, selected_);
    selected_ = -1;
    carrying_ = false;
    say("OBJECT DELETED");
}

void LevelEditorView::step_kind(int delta) {
    const auto kinds = level_editor::object_kinds(doc_->level);
    if (kinds.empty()) return;
    const int n = int(kinds.size());
    kind_ = ((kind_ + delta) % n + n) % n;
}

void LevelEditorView::step_chunk(int delta) {
    const int n = level_editor::chunk_count(doc_->level, plane());
    if (n <= 0) return;
    chunk_[plane()] = ((chunk_[plane()] + delta) % n + n) % n;
}

void LevelEditorView::step_param(int delta) {
    if (selected_ < 0 || selected_ >= int(doc_->level.objects.size())) return;
    doc_->checkpoint();
    level_mods::Object& o = doc_->level.objects[size_t(selected_)];
    o.param = uint16_t(o.param + delta);
}

void LevelEditorView::act() {
    int lx, ly;
    pointer_level(lx, ly);
    if (mode_ == Mode::Objects) {
        if (carrying_) {
            carrying_ = false;
            say("PUT DOWN");
            return;
        }
        const int hit = level_editor::object_at(doc_->level, lx, ly, int(std::max(8.0f, 12.0f / zoom())));
        selected_ = hit;
        if (hit >= 0) {
            const auto kinds = level_editor::object_kinds(doc_->level);
            for (size_t k = 0; k < kinds.size(); ++k)
                if (kinds[k].type == doc_->level.objects[size_t(hit)].type) kind_ = int(k);
            // A controller carries it from here until A again.
            if (!use_mouse_) {
                doc_->checkpoint();
                carrying_ = true;
            }
        }
        return;
    }
    stroke_changed_ = false;
    paint_at(lx, ly);
}

// -- Input -------------------------------------------------------------------

bool LevelEditorView::on_key(SDL_Keycode key, SDL_Keymod mod) {
    if (!doc_) return false;
    pad_last_ = false;
    const bool shift = (mod & SDL_KMOD_SHIFT) != 0, ctrl = (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    if (menu_ != Menu::None) {
        switch (key) {
        case SDLK_UP: menu_key(0, -1, false, false); break;
        case SDLK_DOWN: menu_key(0, 1, false, false); break;
        case SDLK_LEFT: menu_key(-1, 0, false, false); break;
        case SDLK_RIGHT: menu_key(1, 0, false, false); break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: menu_key(0, 0, true, false); break;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: menu_key(0, 0, false, true); break;
        default: break;
        }
        return true;
    }
    if (ctrl && key == SDLK_Z) { if (!doc_->undo_last()) say("NOTHING TO UNDO"); else say("UNDONE"); return true; }
    if (ctrl && key == SDLK_S) { request_ = Request::Save; return true; }
    switch (key) {
    case SDLK_ESCAPE: open_menu(Menu::Main); break;
    case SDLK_TAB: set_mode(Mode((int(mode_) + (shift ? 2 : 1)) % 3)); break;
    case SDLK_1: set_mode(Mode::Objects); break;
    case SDLK_2: set_mode(Mode::PlaneA); break;
    case SDLK_3: set_mode(Mode::PlaneB); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: act(); break;
    case SDLK_DELETE: case SDLK_BACKSPACE: case SDLK_X: delete_selected(); break;
    case SDLK_INSERT: case SDLK_N: {
        if (mode_ != Mode::Objects) break;
        int lx, ly;
        pointer_level(lx, ly);
        add_object_at(lx, ly);
        break;
    }
    case SDLK_Q: case SDLK_E: {
        const int d = (key == SDLK_Q ? -1 : 1) * (shift ? 16 : 1);
        if (mode_ == Mode::Objects) step_kind(d); else step_chunk(d);
        break;
    }
    case SDLK_COMMA: step_param(shift ? -16 : -1); break;
    case SDLK_PERIOD: step_param(shift ? 16 : 1); break;
    case SDLK_P: {
        if (mode_ == Mode::Objects) break;
        int lx, ly;
        pointer_level(lx, ly);
        pick_chunk_at(lx, ly);
        break;
    }
    case SDLK_U: if (!doc_->undo_last()) say("NOTHING TO UNDO"); else say("UNDONE"); break;
    case SDLK_EQUALS: case SDLK_PLUS: case SDLK_KP_PLUS:
        zoom_by(1, use_mouse_ ? mouse_x_ : width_ * 0.5f, use_mouse_ ? mouse_y_ : height_ * 0.5f);
        break;
    case SDLK_MINUS: case SDLK_KP_MINUS:
        zoom_by(-1, use_mouse_ ? mouse_x_ : width_ * 0.5f, use_mouse_ ? mouse_y_ : height_ * 0.5f);
        break;
    case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_W: case SDLK_A: case SDLK_S: case SDLK_D: {
        // A press moves an eighth of the screen (a quarter with Shift); held,
        // update() goes on smoothly.
        use_mouse_ = false;  // scrolled with keys: edits go to the middle again
        const float step = (shift ? 0.25f : 0.125f) / zoom();
        const float dx = key == SDLK_LEFT || key == SDLK_A ? -1.0f : key == SDLK_RIGHT || key == SDLK_D ? 1.0f : 0.0f;
        const float dy = key == SDLK_UP || key == SDLK_W ? -1.0f : key == SDLK_DOWN || key == SDLK_S ? 1.0f : 0.0f;
        cam_x_ += dx * step * width_;
        cam_y_ += dy * step * height_;
        clamp_camera();
        if (carrying_ && selected_ >= 0) {
            int lx, ly;
            pointer_level(lx, ly);
            selected_ = level_editor::move_object(doc_->level, selected_, lx, ly);
        }
        break;
    }
    default: break;
    }
    return true;
}

bool LevelEditorView::on_pad(Uint8 button) {
    if (!doc_) return false;
    pad_last_ = true;
    use_mouse_ = false;
    const SDL_GamepadButton b = SDL_GamepadButton(button);
    if (menu_ != Menu::None) {
        switch (b) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: menu_key(0, -1, false, false); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu_key(0, 1, false, false); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: menu_key(-1, 0, false, false); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: menu_key(1, 0, false, false); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: menu_key(0, 0, true, false); break;
        case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_START: menu_key(0, 0, false, true); break;
        default: break;
        }
        return true;
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_START: open_menu(Menu::Main); break;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        if (mode_ == Mode::Objects) act();
        else {
            stroke_changed_ = false;
            pad_a_held_ = true;
            act();
        }
        break;
    case SDL_GAMEPAD_BUTTON_EAST:
        if (carrying_) carrying_ = false;
        else selected_ = -1;
        break;
    case SDL_GAMEPAD_BUTTON_WEST: delete_selected(); break;
    case SDL_GAMEPAD_BUTTON_NORTH: {
        int lx, ly;
        pointer_level(lx, ly);
        if (mode_ == Mode::Objects) add_object_at(lx, ly); else pick_chunk_at(lx, ly);
        break;
    }
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: {
        const int d = b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? -1 : 1;
        if (mode_ == Mode::Objects) step_kind(d); else step_chunk(d);
        break;
    }
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: set_mode(Mode((int(mode_) + 1) % 3)); break;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: if (!doc_->undo_last()) say("NOTHING TO UNDO"); else say("UNDONE"); break;
    default: break;
    }
    return true;
}

void LevelEditorView::on_pad_up(Uint8 button) {
    if (SDL_GamepadButton(button) == SDL_GAMEPAD_BUTTON_SOUTH) pad_a_held_ = false;
}

void LevelEditorView::on_mouse_down(float x, float y, int button) {
    if (!doc_) return;
    mouse_x_ = x;
    mouse_y_ = y;
    use_mouse_ = true;
    pad_last_ = false;
    if (menu_ != Menu::None) {
        if (button != SDL_BUTTON_LEFT) { menu_key(0, 0, false, true); return; }
        for (size_t i = 0; i < row_rects_.size() && i < rows_.size(); ++i) {
            const SDL_FRect& r = row_rects_[i];
            if (x < r.x || x > r.x + r.w || y < r.y || y > r.y + r.h) continue;
            row_ = int(i);
            // A value: the left third steps it back, the rest on.
            if (!rows_[i].value.empty()) menu_do(rows_[i], x < r.x + r.w / 3 ? -1 : 1);
            else menu_do(rows_[i], 0);
            return;
        }
        return;
    }
    for (const auto& [c, r] : strip_rects_)
        if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) {
            chunk_[plane()] = c;
            return;
        }
    // The bars: the top one's mode tabs and menu button, the rest is not the map.
    const float bar = std::max(28.0f, height_ * 0.06f);
    if (y < bar) {
        if (x > width_ - bar * 2.2f) { open_menu(Menu::Main); return; }
        const float tab_w = bar * 3.4f;
        const float tabs_x = width_ - bar * 2.4f - tab_w * 3;
        if (x >= tabs_x && x < tabs_x + tab_w * 3) set_mode(Mode(int((x - tabs_x) / tab_w)));
        return;
    }
    if (y > height_ - bar * 1.7f) return;
    int lx, ly;
    pointer_level(lx, ly);
    drag_x_ = x;
    drag_y_ = y;
    drag_cam_x_ = cam_x_;
    drag_cam_y_ = cam_y_;
    if (button == SDL_BUTTON_MIDDLE || (button == SDL_BUTTON_RIGHT && mode_ == Mode::Objects)) {
        drag_ = Drag::Pan;
        return;
    }
    if (mode_ == Mode::Objects) {
        const int hit = level_editor::object_at(doc_->level, lx, ly, int(std::max(8.0f, 12.0f / zoom())));
        selected_ = hit;
        if (hit >= 0) {
            const level_mods::Object& o = doc_->level.objects[size_t(hit)];
            grab_dx_ = lx - int(o.x);
            grab_dy_ = ly - int(o.y);
            stroke_changed_ = false;
            drag_ = Drag::Object;
            const auto kinds = level_editor::object_kinds(doc_->level);
            for (size_t k = 0; k < kinds.size(); ++k)
                if (kinds[k].type == o.type) kind_ = int(k);
        } else {
            drag_ = Drag::Pan;  // the map itself (a finger on a touch screen too)
        }
        return;
    }
    if (button == SDL_BUTTON_RIGHT) { pick_chunk_at(lx, ly); return; }
    stroke_changed_ = false;
    drag_ = Drag::Paint;
    paint_at(lx, ly);
}

void LevelEditorView::on_mouse_move(float x, float y) {
    if (!doc_) return;
    if (std::fabs(x - mouse_x_) + std::fabs(y - mouse_y_) > 0.5f) use_mouse_ = true;
    mouse_x_ = x;
    mouse_y_ = y;
    if (drag_ == Drag::Pan) {
        const float z = zoom();
        cam_x_ = drag_cam_x_ - (x - drag_x_) / z;
        cam_y_ = drag_cam_y_ - (y - drag_y_) / z;
        clamp_camera();
    } else if (drag_ == Drag::Object && selected_ >= 0) {
        int lx, ly;
        pointer_level(lx, ly);
        const level_mods::Object& o = doc_->level.objects[size_t(selected_)];
        const int nx = lx - grab_dx_, ny = ly - grab_dy_;
        if (nx == int(o.x) && ny == int(o.y)) return;
        if (!stroke_changed_) {
            doc_->checkpoint();
            stroke_changed_ = true;
        }
        selected_ = level_editor::move_object(doc_->level, selected_, nx, ny);
    } else if (drag_ == Drag::Paint) {
        int lx, ly;
        pointer_level(lx, ly);
        paint_at(lx, ly);
    }
}

void LevelEditorView::on_mouse_up(float x, float y, int) {
    on_mouse_move(x, y);
    drag_ = Drag::None;
}

void LevelEditorView::on_wheel(float dy, float x, float y) {
    if (!doc_ || menu_ != Menu::None) return;
    mouse_x_ = x;
    mouse_y_ = y;
    use_mouse_ = true;
    if (dy > 0) zoom_by(1, x, y);
    else if (dy < 0) zoom_by(-1, x, y);
}

void LevelEditorView::update(double dt, const Held& held) {
    if (!doc_ || menu_ != Menu::None) return;
    if (renderer_) {
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer_, &w, &h);
        if (w > 0 && h > 0) { width_ = float(w); height_ = float(h); }
    }
    if (held.move_x != 0 || held.move_y != 0) {
        // About half a screen a second, whatever the zoom; Shift twice that.
        const float speed = width_ * (held.fast ? 1.2f : 0.6f) / zoom();
        cam_x_ += held.move_x * speed * float(dt);
        cam_y_ += held.move_y * speed * float(dt);
        clamp_camera();
        if (!use_mouse_ && carrying_ && selected_ >= 0 && selected_ < int(doc_->level.objects.size())) {
            int lx, ly;
            pointer_level(lx, ly);
            selected_ = level_editor::move_object(doc_->level, selected_, lx, ly);
        }
        if (!use_mouse_ && pad_a_held_ && mode_ != Mode::Objects) {
            int lx, ly;
            pointer_level(lx, ly);
            paint_at(lx, ly);
        }
    }
    zoom_repeat_ -= dt;
    if (std::fabs(held.zoom) > 0.5f && zoom_repeat_ <= 0) {
        zoom_by(held.zoom > 0 ? 1 : -1, width_ * 0.5f, height_ * 0.5f);
        zoom_repeat_ = 0.3;
    } else if (std::fabs(held.zoom) <= 0.5f) {
        zoom_repeat_ = 0;
    }
}

// -- The menu ----------------------------------------------------------------

void LevelEditorView::open_menu(Menu m) {
    menu_ = m;
    row_ = 0;
    drag_ = Drag::None;
    carrying_ = pad_a_held_ = false;
    build_menu();
}

void LevelEditorView::build_menu() {
    rows_.clear();
    const bool sel = selected_ >= 0 && selected_ < int(doc_->level.objects.size());
    if (menu_ == Menu::Main) {
        rows_.push_back({"RESUME EDITING", "", 1});
        rows_.push_back({"MODE", mode_name(mode_), 2});
        if (sel) {
            const level_mods::Object& o = doc_->level.objects[size_t(selected_)];
            rows_.push_back({"OBJECT TYPE", hex(o.type, 4), 3});
            rows_.push_back({"PARAMETER", hex(o.param, 4), 4});
            rows_.push_back({"DELETE OBJECT", "", 5});
        }
        rows_.push_back({"UNDO (" + std::to_string(doc_->undo.size()) + (doc_->undo.size() == 1 ? " STEP)" : " STEPS)"), "", 6});
        rows_.push_back({"LEVEL BOUNDS", "", 7});
        rows_.push_back({"SAVE", "", 8});
        rows_.push_back({"TEST", "", 9});
        rows_.push_back({"EXIT EDITOR", "", 10});
    } else if (menu_ == Menu::Bounds) {
        static const char* names[] = {"LEFT", "RIGHT", "TOP", "BOTTOM"};
        for (int p = 0; p < 2; ++p) {
            const level_mods::Plane& pl = doc_->level.plane[size_t(p)];
            const int16_t v[4] = {pl.left, pl.right, pl.top, pl.bottom};
            for (int k = 0; k < 4; ++k)
                rows_.push_back({std::string(p ? "PLANE B " : "PLANE A ") + names[k], std::to_string(v[k]), 20 + p * 4 + k});
        }
        rows_.push_back({"BACK", "", 29});
    } else if (menu_ == Menu::Confirm) {
        rows_.push_back({"SAVE AND EXIT", "", 30});
        rows_.push_back({"EXIT WITHOUT SAVING", "", 31});
        rows_.push_back({"KEEP EDITING", "", 32});
    }
    row_ = std::clamp(row_, 0, std::max(0, int(rows_.size()) - 1));
}

void LevelEditorView::menu_key(int dx, int dy, bool enter, bool back) {
    if (rows_.empty()) return;
    if (back) {
        if (menu_ == Menu::Bounds) { open_menu(Menu::Main); row_ = 0; return; }
        menu_ = Menu::None;
        return;
    }
    if (dy) {
        const int n = int(rows_.size());
        row_ = ((row_ + dy) % n + n) % n;
        return;
    }
    const Row r = rows_[size_t(row_)];
    if (dx && !r.value.empty()) menu_do(r, dx);
    else if (enter) menu_do(r, r.value.empty() ? 0 : 1);
}

void LevelEditorView::menu_do(const Row& r, int step) {
    const int keep = row_;
    const bool sel = selected_ >= 0 && selected_ < int(doc_->level.objects.size());
    switch (r.id) {
    case 1: menu_ = Menu::None; return;
    case 2: set_mode(Mode(((int(mode_) + step) % 3 + 3) % 3)); break;
    case 3:
        if (sel) {
            const auto kinds = level_editor::object_kinds(doc_->level);
            level_mods::Object& o = doc_->level.objects[size_t(selected_)];
            size_t k = 0;
            while (k < kinds.size() && kinds[k].type != o.type) ++k;
            if (!kinds.empty()) {
                const int n = int(kinds.size());
                const int to = ((int(k) + step) % n + n) % n;
                doc_->checkpoint();
                o.type = kinds[size_t(to)].type;
                o.param = kinds[size_t(to)].param;
                kind_ = to;
            }
        }
        break;
    case 4: step_param(step); break;
    case 5: delete_selected(); menu_ = Menu::None; return;
    case 6: if (!doc_->undo_last()) say("NOTHING TO UNDO"); break;
    case 7: open_menu(Menu::Bounds); return;
    case 8: request_ = Request::Save; menu_ = Menu::None; return;
    case 9: request_ = Request::Test; menu_ = Menu::None; return;
    case 10:
        if (doc_->dirty()) { open_menu(Menu::Confirm); return; }
        request_ = Request::Exit;
        menu_ = Menu::None;
        return;
    case 29: open_menu(Menu::Main); return;
    case 30: request_ = Request::SaveExit; menu_ = Menu::None; return;
    case 31: request_ = Request::Discard; menu_ = Menu::None; return;
    case 32: menu_ = Menu::None; return;
    default:
        if (r.id >= 20 && r.id < 28) {
            const int p = (r.id - 20) / 4, k = (r.id - 20) % 4;
            level_mods::Plane& pl = doc_->level.plane[size_t(p)];
            int v[4] = {pl.left, pl.right, pl.top, pl.bottom};
            v[k] += step * 16;
            doc_->checkpoint();
            level_editor::set_bounds(doc_->level, p, v[0], v[1], v[2], v[3]);
        }
        break;
    }
    build_menu();
    row_ = std::min(keep, int(rows_.size()) - 1);
}

// -- Drawing -----------------------------------------------------------------

void LevelEditorView::draw(ui::Ui& g, SDL_Renderer* renderer) {
    if (!doc_) return;
    width_ = g.width();
    height_ = g.height();
    clamp_camera();
    draw_map(g, renderer);
    if (mode_ != Mode::PlaneB) draw_objects(g);
    draw_bars(g);
    if (menu_ != Menu::None) draw_menu(g);
}

void LevelEditorView::draw_map(ui::Ui& g, SDL_Renderer* renderer) {
    const int p = plane();
    const level_editor::Level& lv = doc_->level;
    const float z = zoom();
    g.rect({0, 0, width_, height_}, col::ink);
    const int cols = level_editor::columns(lv, p), nrows = level_editor::rows(lv, p);
    float x0, y0, x1, y1;
    to_screen(0, 0, x0, y0);
    to_screen(float(cols * kChunk), float(nrows * kChunk), x1, y1);
    const uint32_t bd = level_editor::backdrop_rgb(*doc_);
    g.rect({x0, y0, x1 - x0, y1 - y0}, {uint8_t(bd >> 16), uint8_t(bd >> 8), uint8_t(bd), 255});
    SDL_Texture* atlas = atlas_[size_t(p)];
    const int c0 = std::max(0, int(std::floor(cam_x_ / kChunk))), r0 = std::max(0, int(std::floor(cam_y_ / kChunk)));
    const int c1 = std::min(cols - 1, int(std::floor((cam_x_ + width_ / z) / kChunk)));
    const int r1 = std::min(nrows - 1, int(std::floor((cam_y_ + height_ / z) / kChunk)));
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
            const int v = level_editor::cell(lv, p, c, r);
            if (v < 0 || v >= atlas_chunks_[size_t(p)] || !atlas) continue;
            float sx0, sy0, sx1, sy1;
            to_screen(float(c * kChunk), float(r * kChunk), sx0, sy0);
            to_screen(float((c + 1) * kChunk), float((r + 1) * kChunk), sx1, sy1);
            sx0 = std::floor(sx0); sy0 = std::floor(sy0); sx1 = std::floor(sx1); sy1 = std::floor(sy1);
            const SDL_FRect src{float((v % kAtlasColumns) * kChunk), float((v / kAtlasColumns) * kChunk), float(kChunk),
                                float(kChunk)};
            const SDL_FRect dst{sx0, sy0, sx1 - sx0, sy1 - sy0};
            SDL_RenderTexture(renderer, atlas, &src, &dst);
        }
    // The chunk grid while chunks are edited, and the cell the pointer is on.
    if (mode_ != Mode::Objects && kChunk * z >= 10) {
        const ui::Color line = col::cream.alpha(60);
        for (int c = c0; c <= c1 + 1; ++c) {
            float sx, sy;
            to_screen(float(c * kChunk), 0, sx, sy);
            g.rect({std::floor(sx), std::max(0.0f, y0), 1, std::min(height_, y1) - std::max(0.0f, y0)}, line);
        }
        for (int r = r0; r <= r1 + 1; ++r) {
            float sx, sy;
            to_screen(0, float(r * kChunk), sx, sy);
            g.rect({std::max(0.0f, x0), std::floor(sy), std::min(width_, x1) - std::max(0.0f, x0), 1}, line);
        }
        int lx, ly;
        pointer_level(lx, ly);
        if (lx >= 0 && ly >= 0 && level_editor::cell(lv, p, lx / kChunk, ly / kChunk) >= 0) {
            float sx, sy;
            to_screen(float(lx / kChunk * kChunk), float(ly / kChunk * kChunk), sx, sy);
            g.outline({sx, sy, kChunk * z, kChunk * z}, col::gold, 0, std::max(2.0f, g.px(2)));
        }
    }
    // The camera's bounds: where the screen's top left may go, plus a screen.
    const level_mods::Plane& pl = lv.plane[size_t(p)];
    float bx0, by0, bx1, by1;
    to_screen(float(pl.left), float(pl.top), bx0, by0);
    to_screen(float(pl.right + kScreenW), float(pl.bottom + kScreenH), bx1, by1);
    g.outline({bx0, by0, bx1 - bx0, by1 - by0}, col::magenta, 0, std::max(2.0f, g.px(2)));
}

void LevelEditorView::draw_objects(ui::Ui& g) {
    const float z = zoom();
    const bool dim = mode_ != Mode::Objects;
    const float s = std::max(g.px(7), 16.0f * z);
    const bool labels = !dim && s >= g.px(22);
    const auto& objs = doc_->level.objects;
    for (size_t i = 0; i < objs.size(); ++i) {
        float sx, sy;
        to_screen(objs[i].x, objs[i].y, sx, sy);
        if (sx < -s || sy < -s || sx > width_ + s || sy > height_ + s) continue;
        const ui::Color c = kind_colour(objs[i].type);
        const SDL_FRect r{sx - s * 0.5f, sy - s * 0.5f, s, s};
        g.rect(r, c.alpha(dim ? 50 : 170));
        g.outline(r, dim ? col::ink.alpha(120) : col::ink, 0, std::max(1.0f, g.px(1.5f)));
        g.outline({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, c.alpha(dim ? 90 : 255), 0, 1);
        if (int(i) == selected_ && !dim) {
            g.outline({r.x - g.px(4), r.y - g.px(4), r.w + g.px(8), r.h + g.px(8)}, col::cream, 0, std::max(2.0f, g.px(3)));
        }
        if (labels) g.text(Font::PixelSmall, r.x, r.y + r.h + g.px(2), hex(objs[i].type, 4), col::cream);
    }
    // The controller's pointer: the middle of the map.
    if (!use_mouse_ || pad_last_) {
        const float cx = width_ * 0.5f, cy = height_ * 0.5f, a = g.px(14), t = std::max(2.0f, g.px(2));
        g.rect({cx - a, cy - t * 0.5f, a * 2, t}, col::cream);
        g.rect({cx - t * 0.5f, cy - a, t, a * 2}, col::cream);
    }
}

void LevelEditorView::draw_bars(ui::Ui& g) {
    const level_editor::Level& lv = doc_->level;
    const float bar = std::max(28.0f, height_ * 0.06f);
    const float pad = g.px(10);
    // Top: the level, whether it is saved, the modes and the menu.
    g.rect({0, 0, width_, bar}, col::night.alpha(225));
    g.rect({0, bar - 2, width_, 2}, col::magenta);
    std::string title = "LEVEL EDITOR  " + level_mods::folder_name(lv.zone, lv.level, lv.time);
    std::replace(title.begin(), title.end(), '_', ' ');
    if (doc_->dirty()) title += "  *";
    const float ty = (bar - g.line_height(Font::Pixel)) * 0.5f;
    const float tab_w = bar * 3.4f;
    const float tabs_x = width_ - bar * 2.4f - tab_w * 3;
    g.text_fit(Font::Pixel, pad, ty, std::max(g.px(40), tabs_x - pad * 2), title, col::text);
    for (int m = 0; m < 3; ++m) {
        const SDL_FRect r{tabs_x + tab_w * float(m) + 2, 3, tab_w - 4, bar - 8};
        const bool on = int(mode_) == m;
        g.rect(r, on ? col::purple : col::ink.alpha(160));
        if (on) g.outline(r, col::gold, 0, 2);
        const std::string name = mode_name(Mode(m));
        g.text(Font::PixelSmall, r.x + (r.w - g.text_width(Font::PixelSmall, name)) * 0.5f,
               r.y + (r.h - g.line_height(Font::PixelSmall)) * 0.5f, name, on ? col::gold : col::text_dim);
    }
    {
        const SDL_FRect r{width_ - bar * 2.2f, 3, bar * 2.1f, bar - 8};
        g.rect(r, col::ink.alpha(160));
        const char* label = "MENU";
        g.text(Font::PixelSmall, r.x + (r.w - g.text_width(Font::PixelSmall, label)) * 0.5f,
               r.y + (r.h - g.line_height(Font::PixelSmall)) * 0.5f, label, col::text);
    }
    if (!message_.empty() && now_ms() < message_until_) {
        const float w = g.text_width(Font::Pixel, message_) + g.px(28), h = g.line_height(Font::Pixel) + g.px(12);
        const SDL_FRect r{(width_ - w) * 0.5f, bar + g.px(10), w, h};
        g.panel(r, col::ink.alpha(220), col::gold, h * 0.5f, 2);
        g.text(Font::Pixel, r.x + g.px(14), r.y + g.px(6), message_, col::text);
    }

    // Bottom: what is selected and what the keys do.
    const float bh = bar * 1.7f, by = height_ - bh;
    g.rect({0, by, width_, bh}, col::night.alpha(225));
    g.rect({0, by, width_, 2}, col::magenta);
    std::string info, hint;
    int lx, ly;
    pointer_level(lx, ly);
    const std::string at = "  AT " + hex(unsigned(std::max(0, lx)) & 0xFFFF, 4) + "," + hex(unsigned(std::max(0, ly)) & 0xFFFF, 4);
    if (mode_ == Mode::Objects) {
        const auto kinds = level_editor::object_kinds(lv);
        std::string add = kinds.empty() ? "-" : hex(kinds[size_t(std::clamp(kind_, 0, int(kinds.size()) - 1))].type, 4) +
                                                    "/" + hex(kinds[size_t(std::clamp(kind_, 0, int(kinds.size()) - 1))].param, 4);
        if (selected_ >= 0 && selected_ < int(lv.objects.size())) {
            const level_mods::Object& o = lv.objects[size_t(selected_)];
            info = "#" + std::to_string(selected_) + " X " + hex(o.x, 4) + " Y " + hex(o.y, 4) + " TYPE " + hex(o.type, 4) +
                   " PARAM " + hex(o.param, 4);
        } else {
            info = std::to_string(lv.objects.size()) + "/" + std::to_string(level_mods::kMaxObjects) + " OBJECTS";
        }
        info += "   ADD " + add + at;
        hint = pad_last_ ? "A PICK UP/PUT DOWN  Y ADD  X DELETE  LB/RB KIND  B LET GO  R-STICK MODE  START MENU"
                         : "CLICK SELECT, DRAG MOVE  N ADD  DEL DELETE  Q/E KIND  ,/. PARAM  TAB MODE  ESC MENU";
    } else {
        const int c = chunk_[plane()];
        const int under = lx >= 0 && ly >= 0 ? level_editor::cell(lv, plane(), lx / kChunk, ly / kChunk) : -1;
        info = "CHUNK " + hex(unsigned(c), 2) + " OF " + std::to_string(level_editor::chunk_count(lv, plane())) +
               (under >= 0 ? "   UNDER POINTER " + hex(unsigned(under), 2) : "") + at;
        hint = pad_last_ ? "A PAINT (HOLD)  Y PICK  LB/RB CHUNK  R-STICK MODE  L-STICK UNDO  START MENU"
                         : "CLICK/DRAG PAINT  RIGHT CLICK OR P PICK  Q/E CHUNK  CTRL+Z UNDO  TAB MODE  ESC MENU";
    }
    g.text_fit(Font::Pixel, pad, by + g.px(8), width_ - pad * 2, info, col::text);
    g.text_fit(Font::PixelSmall, pad, by + g.px(14) + g.line_height(Font::Pixel), width_ - pad * 2, hint, col::text_dim);

    // Over chunks, the ones near the one chosen, to click.
    strip_rects_.clear();
    if (mode_ != Mode::Objects && atlas_[size_t(plane())]) {
        const int n = atlas_chunks_[size_t(plane())];
        const float t = std::max(g.px(44), bar * 1.4f), gap = g.px(6);
        const int show = std::min(n, std::max(3, int((width_ * 0.7f) / (t + gap)) | 1));
        const float sx = (width_ - float(show) * (t + gap)) * 0.5f, sy = by - t - g.px(10);
        const int c = chunk_[plane()];
        for (int i = 0; i < show; ++i) {
            const int k = ((c - show / 2 + i) % n + n) % n;
            const SDL_FRect r{sx + float(i) * (t + gap), sy, t, t};
            const uint32_t bd = level_editor::backdrop_rgb(*doc_);
            g.rect(r, {uint8_t(bd >> 16), uint8_t(bd >> 8), uint8_t(bd), 255});
            const SDL_FRect src{float((k % kAtlasColumns) * kChunk), float((k / kAtlasColumns) * kChunk), float(kChunk), float(kChunk)};
            g.image(atlas_[size_t(plane())], src, r, false);
            g.outline(r, k == c ? col::gold : col::ink, 0, k == c ? std::max(2.0f, g.px(3)) : 1.5f);
            strip_rects_.push_back({k, r});
        }
    }
}

void LevelEditorView::draw_menu(ui::Ui& g) {
    g.rect({0, 0, width_, height_}, col::ink.alpha(150));
    const float rh = g.line_height(Font::Pixel) + g.px(14);
    const float w = std::min(width_ - g.px(40), g.px(560));
    const float head = g.line_height(Font::PixelBig) + g.px(30);
    const float note_h = g.line_height(Font::PixelSmall) * 2 + g.px(16);
    const float h = head + rh * float(rows_.size()) + note_h + g.px(16);
    const SDL_FRect box{(width_ - w) * 0.5f, std::max(g.px(10), (height_ - h) * 0.5f), w, h};
    g.panel(box, col::night.alpha(245), col::ink, g.px(6), 3);
    const char* title = menu_ == Menu::Bounds ? "LEVEL BOUNDS" : menu_ == Menu::Confirm ? "NOT SAVED" : "LEVEL EDITOR";
    award_art::heading(g, box.x + g.px(14), box.y + g.px(12), Font::PixelBig, title, w - g.px(28));
    row_rects_.clear();
    float y = box.y + head;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const SDL_FRect r{box.x + g.px(12), y, w - g.px(24), rh - g.px(4)};
        row_rects_.push_back(r);
        const bool on = int(i) == row_;
        if (on) {
            g.rect(r, col::purple);
            g.outline(r, col::magenta, 0, 2);
        }
        const float ty = r.y + (r.h - g.line_height(Font::Pixel)) * 0.5f;
        g.text(Font::Pixel, r.x + g.px(12), ty, rows_[i].label, on ? col::gold : col::text);
        if (!rows_[i].value.empty()) {
            const std::string v = "< " + rows_[i].value + " >";
            g.text(Font::Pixel, r.x + r.w - g.px(12) - g.text_width(Font::Pixel, v), ty, v, on ? col::cream : col::text_dim);
        }
        y += rh;
    }
    // What the chosen entry does.
    std::string note;
    if (!rows_.empty()) {
        switch (rows_[size_t(row_)].id) {
        case 2: note = "OBJECTS, OR THE CHUNKS OF THE LEVEL (A) OR ITS BACKGROUND (B)"; break;
        case 3: note = "THE KINDS THIS LEVEL HAS, EACH WITH ITS FIRST PARAMETER"; break;
        case 6: note = "TAKES BACK THE LAST EDIT"; break;
        case 7: note = "HOW FAR THE CAMERA GOES (THE PINK BOX)"; break;
        case 8: note = "WRITES A LEVEL MOD TO MODS/" + std::string(level_editor::kPackId) + "/LEVELS"; break;
        case 9: note = "PLAYS IT FROM THE START AS A PRACTICE RUN (NO SAVE): THE GAME YOU ARE PLAYING ENDS"; break;
        case 10: note = "BACK TO THE GAME WHERE IT WAS; SAVED EDITS COUNT FROM ITS NEXT LOAD"; break;
        case 31: note = "THE EDITS SINCE THE LAST SAVE ARE LOST"; break;
        default:
            if (rows_[size_t(row_)].id >= 20 && rows_[size_t(row_)].id < 28) note = "IN PIXELS, 16 A STEP";
            break;
        }
    }
    g.text_fit(Font::PixelSmall, box.x + g.px(16), y + g.px(8), w - g.px(32), note, col::text_dim);
    g.text_fit(Font::PixelSmall, box.x + g.px(16), y + g.px(12) + g.line_height(Font::PixelSmall), w - g.px(32),
               pad_last_ ? "D-PAD CHOOSE  A SELECT  B BACK" : "ARROWS CHOOSE  ENTER SELECT  ESC BACK", ui::theme::text_faint);
}

std::string LevelEditorView::describe() const {
    if (!doc_) return "closed";
    char b[256];
    std::snprintf(b, sizeof b, "mode %s, selected %d, chunk %02X, zoom %d, camera %d,%d, %zu objects, %s%s",
                  mode_name(mode_), selected_, unsigned(chunk_[plane()]), zoom_step_, int(cam_x_), int(cam_y_),
                  doc_->level.objects.size(), doc_->dirty() ? "unsaved" : "saved",
                  menu_ == Menu::None ? "" : menu_ == Menu::Main ? ", menu" : menu_ == Menu::Bounds ? ", bounds" : ", confirm");
    return b;
}

} // namespace chaotix
