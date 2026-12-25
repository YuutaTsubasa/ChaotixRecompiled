// Level mods (issue #229, docs/LEVEL_MODS.md): a level's layout, its 128 px
// chunks and 16 px blocks, the blocks' collision and its object placement
// as plain text files, dumped from the level as it loads and put back in
// its place when it loads again.
//
// Where the game keeps it (all found by ROM analysis, see the document):
//
//   $8B192A   the level loader. Per (zone, level, time of day) a list at
//             $92E974 names Enigma-compressed blocks, chunks and layouts,
//             which it unpacks one after the other into work RAM from
//             $FF0D08, then copies the collision index ($889480) and
//             returns to draw the planes ($8B1BA8, kLevelLoaded).
//   $FFC1DE   plane A's struct, $FFC21E plane B's: +$20 the layout (one
//             byte, a chunk number, per 128 x 128 px), +$24 the chunks
//             (8 x 8 block words, 128 bytes each), +$28 the blocks (four
//             nametable words each), +$4 / +$6 the layout's width (mask,
//             shift), +$8 / +$A / +$C / +$E the camera's right, left,
//             bottom and top bounds.
//   $FF0200   the collision index of path 0, $FF0600 of path 1: one byte
//             per block number.
//   $8B1804   the object manager takes the level's object list in a0
//             (kObjectList) and keeps it at $FFE09C: X, Y, type, parameter,
//             a word each, ending with $FFFF.
//
// A mod replaces what it has files for; the rest stays the level's own.
// Nothing here runs unless a Set is given or dumping is on, so without a
// level mod the game is the original, bit for bit.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace m68k {
struct State;
}

namespace chaotix {
class Machine;

namespace level_mods {

// Hooks (runtime/patches.h lists them with the others).
inline constexpr uint32_t kObjectList = 0x8B1804;   // move.l a0,($FFE09C).w
inline constexpr uint32_t kLevelLoaded = 0x8B1BA8;  // lea ($FFFFC1DE).w,a1, everything unpacked

inline constexpr uint32_t kPlaneA = 0xC1DE, kPlaneB = 0xC21E;
inline constexpr uint32_t kArena = 0xFF0D08;        // where the loader starts unpacking
inline constexpr uint32_t kCollision[2] = {0x0200, 0x0600};
inline constexpr int kCollisionEntries = 0x400;     // one per block number (10 bits)
inline constexpr uint32_t kObjectListRam = 0xE09C;
inline constexpr int kMaxObjects = 255;             // the respawn table at $FFE0A2 has 256 bytes, its index is a byte
inline constexpr int kChunkWords = 64, kBlockWords = 4;
inline constexpr int kMaxChunks = 256;              // a layout cell is a byte
inline constexpr int kMaxBlocks = 0x400;            // a chunk's block number is 10 bits
// The object dispatcher ($891D2A) jumps through a table at $891D72 of 201
// handlers by the type, a byte offset: types are multiples of 4 up to this.
inline constexpr uint16_t kMaxObjectType = 0x320;
// A modded object list is put where the 68K can read it in any bank: the
// unused, $FF-filled end of the ROM's first 512 KB (ROM $4E7FC-$4FFFF, the
// 68K's $8CE7FC-$8CFFFF), at the same place for every level.
inline constexpr uint32_t kObjectSlotRom = 0x4E800;
inline constexpr uint32_t kObjectSlotSize = 0x1800;
inline constexpr uint32_t kObjectSlot68k = 0x880000 + kObjectSlotRom;

inline constexpr const char* kTimeNames[] = {"MORNING", "DAY", "SUNSET", "NIGHT"};

struct Object {
    uint16_t x = 0, y = 0, type = 0, param = 0;
    bool operator==(const Object& o) const { return x == o.x && y == o.y && type == o.type && param == o.param; }
};

struct Plane {
    // Bytes per layout row (1 << plane.$6); the layout's last row may be
    // shorter (the unpacked size need not be whole rows).
    int stride = 0;
    std::vector<uint8_t> layout;
    std::vector<uint16_t> chunks;   // kChunkWords per chunk
    std::vector<uint16_t> blocks;   // kBlockWords per block: top left, top right, bottom left, bottom right
    // Plane B only: it uses plane A's blocks / chunks (the loader's flag
    // bit 25), so it has none of its own.
    bool shared_blocks = false, shared_chunks = false;
    int16_t right = 0, left = 0, bottom = 0, top = 0;  // camera bounds, pixels
};

struct Level {
    int zone = -1, level = -1;
    int time = -1;                  // 0-3; -1 in a mod: every time of day
    std::string name;               // for messages: the folder, or the dump's name
    std::array<Plane, 2> plane;
    std::array<std::array<uint8_t, kCollisionEntries>, 2> collision{};
    std::vector<Object> objects;
    // What a mod gives (a capture has everything).
    struct Has {
        bool layout = false, chunks = false, blocks = false, bounds = false;
        bool share_blocks = false, share_chunks = false;  // plane B: level.ini says blocks / chunks =
    };
    std::array<Has, 2> has;
    bool has_collision = false;
    std::array<bool, kCollisionEntries> collision_given{};  // per block: a collision.txt line for it
    bool has_objects = false;
};

// The mods, lowest priority first as read; find() takes the last that
// matches, an exact time of day before "every time".
struct Set {
    std::vector<Level> levels;
    const Level* find(int zone, int level, int time) const;
    bool empty() const { return levels.empty(); }
};

// -- Text files ------------------------------------------------------------

// "Zone, level and time" as the dump names its folder: BOTANIC_BASE_1_MORNING.
std::string folder_name(int zone, int level, int time);
// The files of a level, by name (level.ini, layout_a.txt, ...), in the
// format docs/LEVEL_MODS.md describes.
std::vector<std::pair<std::string, std::string>> to_files(const Level& lv);
// Parses one file into `lv` (its part of it). False, with messages, when the
// file is damaged; `lv` is then not to be used.
bool parse_file(const std::string& name, const std::string& text, Level& lv, std::vector<std::string>* messages);
// A level folder: its level.ini and the files it has. False when the folder
// is not a level mod or any file in it is damaged (said in `messages`).
bool read_folder(const std::string& dir, Level& lv, std::vector<std::string>* messages);
// Every level folder in each Levels folder given, lowest priority first
// (the Dump folder is skipped). Damaged ones are left out and said so.
std::shared_ptr<Set> load(const std::vector<std::string>& levels_dirs, std::vector<std::string>* messages);
// Writes a captured level as a folder in `dir`; false (and why) on failure.
bool write_folder(const std::string& dir, const Level& lv, std::string* error = nullptr);

// -- In the machine ----------------------------------------------------------

// The hooks (patches.cpp calls them for kObjectList and kLevelLoaded).
void on_object_list(Machine& m, m68k::State* c);
void on_level_loaded(Machine& m, m68k::State* c);
// After a save state or rewind snapshot is put back: the object list a
// modded level reads is in the ROM, not the state, so it is put there again.
void after_restore(Machine& m);
// Whether the scene on screen is a level a mod changed (awards, bests and
// RetroAchievements pause, as for a cheat).
bool active(const Machine& m);
// The level on screen as the game has it now, a mod's changes included:
// what the level editor (runtime/level_editor.h) opens. Its blocks, chunks,
// layouts and bounds from work RAM, laid out as the loader left them (the
// end of its data as kLevelLoaded saw it), and its object list from where
// $FFE09C points. Only reads. False, and why, when the level was not loaded
// by the level loader since the machine started (a save state of another
// scene loaded, say) or is not laid out as it lays a level out.
bool capture_loaded(const Machine& m, Level& out, std::string* why);
// The scene the game is in (zone, level, time of day 0-3), as the hooks see
// it.
void scene_of(const Machine& m, int* zone, int* level, int* time);

// What the mod changes, merged over what the level has: the parts it gives,
// the rest from `original`. False, with a message, when the result cannot
// be put in place (does not fit the level's memory, refers to a chunk or
// block that is not there, ...).
bool merge(const Level& original, const Level& mod, uint32_t arena_bytes, Level& out, std::string* why);
// Bytes of level memory a level needs.
uint32_t arena_size(const Level& lv);

} // namespace level_mods
} // namespace chaotix
