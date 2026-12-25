// The level editor (issue #229, step 2; docs/LEVEL_EDITOR.md): what it edits
// and how, apart from the screen. It opens the level the game is in as the
// game has it (level_mods::capture_loaded), lets its objects, the chunks of
// its layouts and its bounds be changed, and writes the result as a level
// mod (docs/LEVEL_MODS.md) the game then loads like any other: the editor
// adds no format of its own, so what it saves stays a folder of text files
// a person can edit too.
//
// Nothing here touches the machine: opening only reads it, and the edits
// reach the game only through the level mod saved (or the in-memory one a
// TEST plays). So with the editor never opened the game is unchanged.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "runtime/level_mods.h"

namespace chaotix {
class Machine;

namespace level_editor {

using level_mods::Level;
using level_mods::Object;

// Where the game is, beyond what the machine says.
struct Where {
    bool in_game = false;      // handed over to the game (not the title, not the front end)
    bool time_attack = false;  // a TIME ATTACK run: times and ghosts compare like with like
    bool vs_race = false;      // VS RACE: every game plays the same level
    bool netplay = false;      // likewise
};
// Why the editor cannot open now, in a few words for the screen; empty when
// it can. It opens in the levels level mods change and a TEST can start:
// the five attractions and TRAINING, in play (game mode $18). Not in TIME
// ATTACK, VS RACE or netplay (level mods are off there), WORLD ENTRANCE,
// the INTRODUCTION scenes, the bonus or the special stages.
std::string refusal(const Machine& m, const Where& w);
// Whether the zone is one the editor opens in.
bool editable_zone(int zone);

// Which parts of a level a save writes: the parts the editor changed, and
// the parts the level mod in force when it opened had (the save replaces
// that mod's folder for this level, so it carries them on).
struct Parts {
    std::array<bool, 2> layout{}, chunks{}, blocks{};
    bool collision = false, objects = false;
};

// What an edit changes, kept for UNDO and for "changed since saved".
struct Edits {
    std::array<std::vector<uint8_t>, 2> layout;
    std::vector<Object> objects;
    std::array<std::array<int16_t, 4>, 2> bounds{};  // left, right, top, bottom
    bool operator==(const Edits& o) const { return layout == o.layout && objects == o.objects && bounds == o.bounds; }
    bool operator!=(const Edits& o) const { return !(*this == o); }
};
Edits edits_of(const Level& lv);
void apply_edits(Level& lv, const Edits& e);

// A level being edited, with the picture it is drawn from.
struct Doc {
    Level level;       // as edited
    Edits opened;      // as it was opened
    Edits saved;       // as last saved (opened until then)
    Parts carry;       // the mod in force when it opened (see Parts)
    std::vector<Edits> undo;
    // The video memory and colours when it opened: the level's tiles and
    // palette, so the editor draws the level as the game draws it.
    std::vector<uint8_t> vram;      // 64 KB
    std::array<uint16_t, 64> cram{};
    uint8_t backdrop = 0;           // VDP register 7: the backdrop's colour
    bool dirty() const { return edits_of(level) != saved; }
    bool changed() const { return edits_of(level) != opened; }
    // Before an edit: keeps the level as it is for UNDO (at most kUndo).
    void checkpoint();
    bool undo_last();
    static constexpr size_t kUndo = 200;
};

// Opens the level the machine is in (Doc::carry from the level mods the
// machine has). False, and why, when it cannot.
bool open(const Machine& m, Doc& doc, std::string* why);

// -- Edits (each keeps the level a valid level mod) --------------------------

// Plane index of a layout cell, or -1 outside the layout.
int cell_index(const Level& lv, int plane, int col, int row);
int rows(const Level& lv, int plane);
int columns(const Level& lv, int plane);
// The chunks a plane's layout may use (its own, or plane A's when shared).
int chunk_count(const Level& lv, int plane);
// Puts chunk `chunk` at (col, row); false (and nothing changed) outside the
// layout or for a chunk the plane does not have.
bool set_cell(Level& lv, int plane, int col, int row, int chunk);
int cell(const Level& lv, int plane, int col, int row);

// The game walks the object list in order of X as the camera moves, so an
// object goes in before the first one further right; the rest keep their
// order (the game's own lists have a few out of order, kept as they are).
// Returns its index, or -1 when the list is full (level_mods::kMaxObjects)
// or the object is not one the format allows.
int add_object(Level& lv, const Object& o);
// Moves object `i` to (x, y), keeping the list in that order; returns its
// new index.
int move_object(Level& lv, int i, int x, int y);
bool delete_object(Level& lv, int i);
// The object under (x, y) in level pixels, within `radius`: the nearest; -1
// for none.
int object_at(const Level& lv, int x, int y, int radius);
// The kinds of object the level has, each with the parameter its first one
// has: what ADD offers.
std::vector<Object> object_kinds(const Level& lv);
bool valid_type(uint16_t type);

// The camera's bounds of a plane: left, right, top, bottom, in pixels.
void set_bounds(Level& lv, int plane, int left, int right, int top, int bottom);

// -- Scripted edits ----------------------------------------------------------

// Edits written as text, one a line or separated by ';', for tests and the
// headless runner (chaotix_headless --edit-level):
//   move I X Y        object I (decimal, its place in the list) to X, Y (hex)
//   delete I
//   add X Y TYPE PARAM   (hex)
//   param I PARAM     (hex)
//   cell A|B COL ROW CHUNK   (COL, ROW decimal; CHUNK hex)
//   bounds A|B LEFT RIGHT TOP BOTTOM   (decimal)
// False, with the line and why, at the first that cannot be done.
bool run_script(Doc& doc, const std::string& script, std::string* why);

// -- Saving ----------------------------------------------------------------

// The pack the editor saves into, in the Mods folder.
inline constexpr const char* kPackId = "LevelEditor";
// The files a save writes, by name: level.ini always, and the parts the
// editor changed or Doc::carry names.
std::vector<std::pair<std::string, std::string>> files_to_save(const Doc& doc);
// Writes them to pack_dir/Levels/<ZONE_LEVEL_TIME>/ (making the pack, with a
// mod.ini, the first time), taking away the level mod files of that folder a
// save no longer writes. On success the folder written is in *folder and
// doc.saved is the level as saved.
bool save(Doc& doc, const std::string& pack_dir, std::string* folder, std::string* why);
// The level as a mod by itself (TEST plays it without saving): the parts a
// save would write.
Level as_mod(const Doc& doc);

// -- Drawing -----------------------------------------------------------------

// Chunk `chunk` of a plane, 128 x 128 pixels as the game draws it, into
// `out` (ARGB; alpha 0 where nothing is drawn, the backdrop shows there),
// `pitch` pixels to a row.
void render_chunk(const Doc& doc, int plane, int chunk, uint32_t* out, int pitch);
// The backdrop's colour, ARGB.
uint32_t backdrop_rgb(const Doc& doc);

} // namespace level_editor
} // namespace chaotix
