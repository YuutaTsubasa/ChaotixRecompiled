#include "runtime/level_mods.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "cpu/m68k/m68k.h"
#include "runtime/stage_select.h"
#include "runtime/system.h"

namespace chaotix::level_mods {

namespace fs = std::filesystem;

namespace {

// Zone, level, time of day as one number (the scene the hooks saw).
int pack_key(int zone, int level, int time) { return (zone & 0xFF) << 8 | (level & 0xF) << 4 | (time & 0xF); }

uint16_t rd16(const Machine& m, uint32_t a) { return uint16_t(m.wram[a & 0xFFFF] << 8 | m.wram[(a + 1) & 0xFFFF]); }
uint32_t rd32(const Machine& m, uint32_t a) { return uint32_t(rd16(m, a)) << 16 | rd16(m, a + 2); }
void wr16(Machine& m, uint32_t a, uint16_t v) {
    m.wram[a & 0xFFFF] = uint8_t(v >> 8);
    m.wram[(a + 1) & 0xFFFF] = uint8_t(v);
}
void wr32(Machine& m, uint32_t a, uint32_t v) {
    wr16(m, a, uint16_t(v >> 16));
    wr16(m, a + 2, uint16_t(v));
}

struct SceneKey {
    int zone, level, time;
};
SceneKey scene(const Machine& m) {
    return {int(rd16(m, 0xDFF2)), int(rd16(m, 0xDFF4)), int((rd16(m, 0xDFF6) & 6) >> 1)};
}

void say(Machine& m, std::string text) {
    // A machine nobody drains (a lockstep reference) stays small.
    if (m.level_messages.size() < 64) m.level_messages.push_back(std::move(text));
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// The line without its comment (# or ;).
std::string strip(const std::string& line) {
    const size_t c = line.find_first_of("#;");
    return trim(c == std::string::npos ? line : line.substr(0, c));
}
std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}
// A hex number of at most `digits` digits (an optional $ or 0x before it).
bool hex(std::string w, int digits, uint32_t& out) {
    if (!w.empty() && w[0] == '$') w.erase(0, 1);
    else if (w.size() > 2 && w[0] == '0' && (w[1] == 'x' || w[1] == 'X')) w.erase(0, 2);
    if (w.empty() || int(w.size()) > digits) return false;
    uint32_t v = 0;
    for (char ch : w) {
        const int d = std::isdigit(static_cast<unsigned char>(ch)) ? ch - '0'
                      : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10
                      : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v << 4 | uint32_t(d);
    }
    out = v;
    return true;
}
bool decimal(const std::string& w, long lo, long hi, long& out) {
    if (w.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(w.c_str(), &end, 10);
    if (!end || *end || v < lo || v > hi) return false;
    out = v;
    return true;
}

std::string hex2(unsigned v) { char b[8]; std::snprintf(b, sizeof b, "%02X", v & 0xFF); return b; }
std::string hex3(unsigned v) { char b[8]; std::snprintf(b, sizeof b, "%03X", v & 0xFFF); return b; }
std::string hex4(unsigned v) { char b[8]; std::snprintf(b, sizeof b, "%04X", v & 0xFFFF); return b; }

const char* zone_name(int zone) {
    return zone >= 0 && zone < stage_select::kPlaceCount ? stage_select::kPlaces[zone].name : "ZONE";
}

// Which plane a file is for: layout_a.txt -> 0.
int plane_of(const std::string& name, const char* stem) {
    const std::string s = stem;
    if (name == s + "_a.txt") return 0;
    if (name == s + "_b.txt") return 1;
    return -1;
}

// An object type the dispatcher ($891D2A) has a handler for: a multiple of
// 4 within its table. Anything else would jump outside the table. (Whether
// an object works in another zone's level is up to the mod's maker: it may
// need graphics that level does not load.)
bool known_type(uint16_t type) { return type % 4 == 0 && type > 0 && type <= kMaxObjectType; }

} // namespace

const Level* Set::find(int zone, int level, int time) const {
    const Level* any = nullptr;
    for (auto it = levels.rbegin(); it != levels.rend(); ++it) {
        if (it->zone != zone || it->level != level) continue;
        if (it->time == time) return &*it;
        if (it->time < 0 && !any) any = &*it;
    }
    return any;
}

std::string folder_name(int zone, int level, int time) {
    std::string s = zone_name(zone);
    for (auto& c : s)
        if (c == ' ') c = '_';
    s += "_" + std::to_string(level);
    if (time >= 0 && time < 4) s += std::string("_") + kTimeNames[time];
    return s;
}

// -- Writing -----------------------------------------------------------------

std::vector<std::pair<std::string, std::string>> to_files(const Level& lv) {
    std::vector<std::pair<std::string, std::string>> files;
    const std::string what = std::string(zone_name(lv.zone)) + " " + std::to_string(lv.level) +
                             (lv.time >= 0 && lv.time < 4 ? std::string(" ") + kTimeNames[lv.time] : std::string());
    {
        std::ostringstream o;
        o << "# A level mod for Knuckles' Chaotix Recompiled (docs/LEVEL_MODS.md): " << what << ".\n"
          << "# Put this folder in a mod pack's Levels folder. Leave out a file to keep that\n"
          << "# part of the level as it is; level.ini is needed.\n"
          << "[Level]\n"
          << "zone = " << lv.zone << "    # " << zone_name(lv.zone) << "\n"
          << "level = " << lv.level << "\n";
        if (lv.time >= 0) o << "time = " << lv.time << "    # 0 MORNING, 1 DAY, 2 SUNSET, 3 NIGHT; leave out for every time of day\n";
        for (int p = 0; p < 2; ++p) {
            const Plane& pl = lv.plane[size_t(p)];
            o << "\n[Plane" << char('A' + p) << "]\n"
              << (p == 0 ? "# The camera's bounds in pixels.\n" : "# Plane B's bounds (the game keeps them; the camera keeps to plane A's).\n")
              << "left = " << pl.left << "\nright = " << pl.right << "\ntop = " << pl.top << "\nbottom = " << pl.bottom << "\n";
            if (p == 1) {
                o << "# shared: plane B uses plane A's blocks / chunks; own: blocks_b.txt / chunks_b.txt\n"
                  << "blocks = " << (pl.shared_blocks ? "shared" : "own") << "\n"
                  << "chunks = " << (pl.shared_chunks ? "shared" : "own") << "\n";
            }
        }
        files.push_back({"level.ini", o.str()});
    }
    for (int p = 0; p < 2; ++p) {
        const Plane& pl = lv.plane[size_t(p)];
        const char letter = char('a' + p);
        if (pl.stride > 0) {
            std::ostringstream o;
            const size_t rows = (pl.layout.size() + size_t(pl.stride) - 1) / size_t(pl.stride);
            o << "# Plane " << char('A' + p) << "'s layout: the chunk (128 x 128 pixels) at each place, a hex\n"
              << "# number from chunks_" << letter << ".txt" << (p == 1 && pl.shared_chunks ? " (plane B shares plane A's: chunks_a.txt)" : "")
              << ". " << pl.stride << " to a row (the layout's width), " << rows << " rows,\n"
              << "# top to bottom. Keep every row this wide; rows may be added or taken away.\n";
            for (size_t r = 0; r < rows; ++r) {
                for (size_t i = r * size_t(pl.stride); i < std::min(pl.layout.size(), (r + 1) * size_t(pl.stride)); ++i)
                    o << (i == r * size_t(pl.stride) ? "" : " ") << hex2(pl.layout[i]);
                o << "\n";
            }
            files.push_back({std::string("layout_") + letter + ".txt", o.str()});
        }
        if (!(p == 1 && pl.shared_chunks)) {
            std::ostringstream o;
            o << "# Plane " << char('A' + p) << "'s chunks: 8 rows of 8 blocks each, a hex word per block:\n"
              << "#   bits 0-9 the block (blocks_" << letter << ".txt), bit 10 flipped left-right, bit 11 upside down,\n"
              << "#   bits 12-13 solid on path 1, bits 14-15 solid on path 0 (0 none, 1 top only,\n"
              << "#   2 sides and bottom, 3 all). Chunk 00 is usually empty.\n";
            for (size_t c = 0; c * kChunkWords < pl.chunks.size(); ++c) {
                o << "chunk " << hex2(unsigned(c)) << "\n";
                for (int r = 0; r < 8; ++r) {
                    for (int i = 0; i < 8; ++i) o << (i ? " " : "") << hex4(pl.chunks[c * kChunkWords + size_t(r * 8 + i)]);
                    o << "\n";
                }
            }
            files.push_back({std::string("chunks_") + letter + ".txt", o.str()});
        }
        if (!(p == 1 && pl.shared_blocks)) {
            std::ostringstream o;
            o << "# Plane " << char('A' + p) << "'s blocks (16 x 16 pixels): four 8 x 8 tiles each, top left, top\n"
              << "# right, bottom left, bottom right, as Mega Drive nametable words: bits 0-10 the tile\n"
              << "# in video memory, bit 11 flipped left-right, bit 12 upside down, bits 13-14 the\n"
              << "# palette line, bit 15 in front. The tiles' pictures are graphics mods\n"
              << "# (docs/TEXTURE_MODS.md).\n";
            for (size_t b = 0; b * kBlockWords < pl.blocks.size(); ++b) {
                o << hex3(unsigned(b)) << ":";
                for (int i = 0; i < kBlockWords; ++i) o << " " << hex4(pl.blocks[b * kBlockWords + size_t(i)]);
                o << "\n";
            }
            files.push_back({std::string("blocks_") + letter + ".txt", o.str()});
        }
    }
    {
        std::ostringstream o;
        o << "# The blocks' collision: for each block number, the shape it has on path 0 and on\n"
          << "# path 1, as a hex number into the game's table of shapes (00 none). Which side\n"
          << "# is solid comes from the chunks. A line left out keeps that block's collision.\n";
        for (int b = 0; b < kCollisionEntries; ++b)
            o << hex3(unsigned(b)) << ": " << hex2(lv.collision[0][size_t(b)]) << " " << hex2(lv.collision[1][size_t(b)]) << "\n";
        files.push_back({"collision.txt", o.str()});
    }
    {
        std::ostringstream o;
        o << "# The objects (rings, monitors, enemies, springs, ...): X, Y, type and its\n"
          << "# parameter, hex words. X and Y are the level's pixels. Keep them in order of\n"
          << "# X: the game makes each object as the camera comes near it, walking this list.\n"
          << "# At most " << kMaxObjects << ". Types are those the game's own levels use; an object from\n"
          << "# another zone may need graphics this level does not load.\n";
        for (const Object& ob : lv.objects)
            o << hex4(ob.x) << " " << hex4(ob.y) << " " << hex4(ob.type) << " " << hex4(ob.param) << "\n";
        files.push_back({"objects.txt", o.str()});
    }
    return files;
}

bool write_folder(const std::string& dir, const Level& lv, std::string* error) {
    std::error_code ec;
    const fs::path d = fs::u8path(dir);
    fs::create_directories(d, ec);
    if (ec) {
        if (error) *error = "cannot make " + dir + ": " + ec.message();
        return false;
    }
    for (const auto& f : to_files(lv)) {
        std::ofstream out(d / f.first, std::ios::binary);
        out << f.second;
        if (!out) {
            if (error) *error = "cannot write " + (d / f.first).u8string();
            return false;
        }
    }
    return true;
}

// -- Reading -----------------------------------------------------------------

bool parse_file(const std::string& name_in, const std::string& text_in, Level& lv, std::vector<std::string>* messages) {
    const std::string name = lower(name_in);
    std::string text = text_in;
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);  // a UTF-8 BOM, as Notepad writes
    bool ok = true;
    int number = 0;
    auto bad = [&](const std::string& why) {
        if (messages) messages->push_back(lv.name + "/" + name_in + ":" + std::to_string(number) + ": " + why);
        ok = false;
    };
    std::istringstream in(text);
    std::string raw;

    if (name == "level.ini") {
        int section = -1;  // 0 Level, 1 PlaneA, 2 PlaneB
        int bounds_given[2] = {0, 0};  // per plane, a bit per bound
        while (std::getline(in, raw)) {
            ++number;
            const std::string line = strip(raw);
            if (line.empty()) continue;
            if (line.front() == '[' && line.back() == ']') {
                const std::string s = lower(trim(line.substr(1, line.size() - 2)));
                section = s == "level" ? 0 : s == "planea" ? 1 : s == "planeb" ? 2 : -1;
                if (section < 0) bad("unknown section [" + s + "]");
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string::npos) { bad("expected key = value"); continue; }
            const std::string key = lower(trim(line.substr(0, eq)));
            const std::string value = lower(trim(line.substr(eq + 1)));
            long v = 0;
            if (section == 0) {
                if (key == "zone") { if (decimal(value, 0, stage_select::kPlaceCount - 1, v)) lv.zone = int(v); else bad("zone is 0-10"); }
                else if (key == "level") { if (decimal(value, 0, 7, v)) lv.level = int(v); else bad("level is 0-7"); }
                else if (key == "time") { if (decimal(value, 0, 3, v)) lv.time = int(v); else bad("time is 0-3"); }
                else bad("unknown key '" + key + "'");
            } else if (section == 1 || section == 2) {
                Plane& pl = lv.plane[size_t(section - 1)];
                Level::Has& has = lv.has[size_t(section - 1)];
                int16_t* bound = key == "left" ? &pl.left : key == "right" ? &pl.right : key == "top" ? &pl.top
                                 : key == "bottom" ? &pl.bottom : nullptr;
                if (bound) {
                    if (decimal(value, -32768, 32767, v)) {
                        *bound = int16_t(v);
                        has.bounds = true;
                        bounds_given[section - 1] |= key == "left" ? 1 : key == "right" ? 2 : key == "top" ? 4 : 8;
                    }
                    else bad(key + " is a number of pixels");
                } else if (section == 2 && (key == "blocks" || key == "chunks")) {
                    if (value != "shared" && value != "own") { bad(key + " is shared or own"); continue; }
                    (key == "blocks" ? pl.shared_blocks : pl.shared_chunks) = value == "shared";
                    (key == "blocks" ? has.share_blocks : has.share_chunks) = true;
                } else bad("unknown key '" + key + "'");
            } else bad("a key outside [Level], [PlaneA] or [PlaneB]");
        }
        if (ok && (lv.zone < 0 || lv.level < 0)) { number = 0; bad("needs zone and level in [Level]"); }
        // A plane's bounds are given whole or not at all.
        for (int p = 0; p < 2 && ok; ++p)
            if (bounds_given[p] && bounds_given[p] != 15) {
                number = 0;
                bad(std::string("[Plane") + char('A' + p) + "] needs all of left, right, top and bottom, or none");
            }
        return ok;
    }

    if (int p = plane_of(name, "layout"); p >= 0) {
        Plane& pl = lv.plane[size_t(p)];
        pl.layout.clear();
        int width = 0;
        bool short_row = false;
        while (std::getline(in, raw)) {
            ++number;
            const auto w = words(strip(raw));
            if (w.empty()) continue;
            if (short_row) { bad("only the last row may be shorter"); break; }
            if (!width) width = int(w.size());
            if (int(w.size()) > width) { bad("a row wider than the first"); break; }
            if (int(w.size()) < width) short_row = true;
            for (const auto& x : w) {
                uint32_t v;
                if (!hex(x, 2, v)) { bad("'" + x + "' is not a chunk number (00-FF)"); break; }
                pl.layout.push_back(uint8_t(v));
            }
            if (!ok) break;
        }
        if (ok && pl.layout.empty()) { number = 0; bad("an empty layout"); }
        pl.stride = width;
        lv.has[size_t(p)].layout = ok;
        return ok;
    }

    if (int p = plane_of(name, "chunks"); p >= 0) {
        Plane& pl = lv.plane[size_t(p)];
        pl.chunks.clear();
        int rows = 8;  // of the chunk being read; 8 = none open
        while (std::getline(in, raw)) {
            ++number;
            const auto w = words(strip(raw));
            if (w.empty()) continue;
            if (lower(w[0]) == "chunk") {
                uint32_t id;
                if (rows != 8) { bad("the chunk before has fewer than 8 rows"); break; }
                if (w.size() != 2 || !hex(w[1], 2, id)) { bad("expected 'chunk NN'"); break; }
                if (id != pl.chunks.size() / kChunkWords) { bad("chunks go in order from 00; expected " + hex2(unsigned(pl.chunks.size() / kChunkWords))); break; }
                if (id >= kMaxChunks) { bad("more than 256 chunks"); break; }
                rows = 0;
                continue;
            }
            if (rows >= 8) { bad("blocks outside a chunk (a 'chunk NN' line first, 8 rows each)"); break; }
            if (w.size() != 8) { bad("a chunk row has 8 blocks"); break; }
            for (const auto& x : w) {
                uint32_t v;
                if (!hex(x, 4, v)) { bad("'" + x + "' is not a hex word"); break; }
                pl.chunks.push_back(uint16_t(v));
            }
            if (!ok) break;
            ++rows;
        }
        if (ok && rows != 8) { bad("the last chunk has fewer than 8 rows"); }
        if (ok && pl.chunks.empty()) { number = 0; bad("no chunks"); }
        lv.has[size_t(p)].chunks = ok;
        return ok;
    }

    if (int p = plane_of(name, "blocks"); p >= 0) {
        Plane& pl = lv.plane[size_t(p)];
        pl.blocks.clear();
        while (std::getline(in, raw)) {
            ++number;
            std::string line = strip(raw);
            if (line.empty()) continue;
            const size_t colon = line.find(':');
            uint32_t id;
            if (colon == std::string::npos || !hex(trim(line.substr(0, colon)), 3, id)) { bad("expected 'NNN: TL TR BL BR'"); break; }
            if (id != pl.blocks.size() / kBlockWords) { bad("blocks go in order from 000; expected " + hex3(unsigned(pl.blocks.size() / kBlockWords))); break; }
            if (id >= kMaxBlocks) { bad("more than 1024 blocks"); break; }
            const auto w = words(line.substr(colon + 1));
            if (w.size() != kBlockWords) { bad("a block has 4 tiles"); break; }
            for (const auto& x : w) {
                uint32_t v;
                if (!hex(x, 4, v)) { bad("'" + x + "' is not a hex word"); break; }
                pl.blocks.push_back(uint16_t(v));
            }
            if (!ok) break;
        }
        if (ok && pl.blocks.empty()) { number = 0; bad("no blocks"); }
        lv.has[size_t(p)].blocks = ok;
        return ok;
    }

    if (name == "collision.txt") {
        while (std::getline(in, raw)) {
            ++number;
            const std::string line = strip(raw);
            if (line.empty()) continue;
            const size_t colon = line.find(':');
            uint32_t id, a, b;
            const auto w = colon == std::string::npos ? std::vector<std::string>{} : words(line.substr(colon + 1));
            if (colon == std::string::npos || !hex(trim(line.substr(0, colon)), 3, id) || id >= kCollisionEntries ||
                w.size() != 2 || !hex(w[0], 2, a) || !hex(w[1], 2, b)) {
                bad("expected 'NNN: P0 P1' (block 000-3FF, two hex bytes)");
                break;
            }
            lv.collision[0][id] = uint8_t(a);
            lv.collision[1][id] = uint8_t(b);
            lv.collision_given[id] = true;
        }
        lv.has_collision = ok;
        return ok;
    }

    if (name == "objects.txt") {
        lv.objects.clear();
        while (std::getline(in, raw)) {
            ++number;
            const auto w = words(strip(raw));
            if (w.empty()) continue;
            uint32_t v[4];
            if (w.size() != 4 || !hex(w[0], 4, v[0]) || !hex(w[1], 4, v[1]) || !hex(w[2], 4, v[2]) || !hex(w[3], 4, v[3])) {
                bad("expected X Y TYPE PARAMETER, four hex words");
                break;
            }
            if (v[0] == 0xFFFF) { bad("X FFFF ends the game's list; use a smaller X"); break; }
            if (!known_type(uint16_t(v[2]))) { bad("type " + hex4(v[2]) + " is not an object type (a multiple of 4, 0004-0320)"); break; }
            if (int(lv.objects.size()) >= kMaxObjects) { bad("more than 255 objects"); break; }
            lv.objects.push_back({uint16_t(v[0]), uint16_t(v[1]), uint16_t(v[2]), uint16_t(v[3])});
        }
        lv.has_objects = ok;
        return ok;
    }

    if (messages) messages->push_back(lv.name + "/" + name_in + ": not a level mod file, ignored");
    return true;
}

bool read_folder(const std::string& dir, Level& lv, std::vector<std::string>* messages) {
    std::error_code ec;
    const fs::path d = fs::u8path(dir);
    lv = Level{};
    lv.name = d.filename().u8string();
    auto read = [&](const fs::path& p, std::string& out) {
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;
        std::ostringstream s;
        s << f.rdbuf();
        out = s.str();
        // A file this big is not a level (the largest, collision.txt, is
        // some 15 KB); refusing it keeps a damaged one from filling memory.
        return out.size() < (4u << 20);
    };
    // level.ini first: it says which level the rest belongs to.
    fs::path ini;
    std::vector<fs::path> rest;
    for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string n = lower(it->path().filename().u8string());
        if (n == "level.ini") ini = it->path();
        else if (n != "readme.txt" && n.rfind('.', 0) != 0) rest.push_back(it->path());
    }
    if (ini.empty()) {
        if (messages) messages->push_back(lv.name + ": no level.ini, not a level mod");
        return false;
    }
    std::sort(rest.begin(), rest.end());
    std::string text;
    if (!read(ini, text) || !parse_file("level.ini", text, lv, messages)) {
        if (messages) messages->push_back(lv.name + ": refused");
        return false;
    }
    for (const auto& p : rest) {
        if (!read(p, text)) {
            if (messages) messages->push_back(lv.name + "/" + p.filename().u8string() + ": cannot be read; refused");
            return false;
        }
        if (!parse_file(p.filename().u8string(), text, lv, messages)) {
            if (messages) messages->push_back(lv.name + ": refused");
            return false;
        }
    }
    // Within the files, what can be checked before the level is there.
    std::vector<std::string> why;
    for (int p = 0; p < 2; ++p) {
        const Plane& pl = lv.plane[size_t(p)];
        const Level::Has& has = lv.has[size_t(p)];
        if (has.chunks && has.blocks)
            for (uint16_t w : pl.chunks)
                if ((w & 0x3FF) >= pl.blocks.size() / kBlockWords) {
                    why.push_back(std::string("chunks_") + char('a' + p) + ".txt uses block " + hex3(w & 0x3FFu) + ", which blocks_" + char('a' + p) + ".txt does not have");
                    break;
                }
        if (has.layout && has.chunks)
            for (uint8_t c : pl.layout)
                if (c >= pl.chunks.size() / kChunkWords) {
                    why.push_back(std::string("layout_") + char('a' + p) + ".txt uses chunk " + hex2(c) + ", which chunks_" + char('a' + p) + ".txt does not have");
                    break;
                }
    }
    if ((lv.has[1].share_blocks && lv.plane[1].shared_blocks && lv.has[1].blocks) ||
        (lv.has[1].share_chunks && lv.plane[1].shared_chunks && lv.has[1].chunks))
        why.push_back("level.ini says plane B shares plane A's, but there is a file of its own for it");
    if (!why.empty()) {
        if (messages)
            for (const auto& w : why) messages->push_back(lv.name + ": " + w + "; refused");
        return false;
    }
    return true;
}

std::shared_ptr<Set> load(const std::vector<std::string>& levels_dirs, std::vector<std::string>* messages) {
    auto set = std::make_shared<Set>();
    for (const auto& dir : levels_dirs) {
        std::error_code ec;
        std::vector<fs::path> subs;
        for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec))
            if (it->is_directory(ec) && lower(it->path().filename().u8string()) != "dump") subs.push_back(it->path());
        std::sort(subs.begin(), subs.end());
        for (const auto& s : subs) {
            Level lv;
            if (read_folder(s.u8string(), lv, messages)) set->levels.push_back(std::move(lv));
        }
    }
    return set;
}

// -- Merging -------------------------------------------------------------------

uint32_t arena_size(const Level& lv) {
    uint32_t n = 0;
    for (int p = 0; p < 2; ++p) {
        const Plane& pl = lv.plane[size_t(p)];
        if (!(p == 1 && pl.shared_blocks)) n += uint32_t(pl.blocks.size()) * 2;
        if (!(p == 1 && pl.shared_chunks)) n += uint32_t(pl.chunks.size()) * 2;
        n += uint32_t(pl.layout.size());
    }
    return n;
}

bool merge(const Level& original, const Level& mod, uint32_t arena_bytes, Level& out, std::string* why) {
    out = original;
    for (int p = 0; p < 2; ++p) {
        Plane& o = out.plane[size_t(p)];
        const Plane& m = mod.plane[size_t(p)];
        const Level::Has& has = mod.has[size_t(p)];
        if (has.layout) {
            // The game draws and collides with the layout by its width, a
            // power of two in the plane's struct; it stays the level's.
            if (m.stride != o.stride) {
                if (why) *why = std::string("layout_") + char('a' + p) + ".txt has rows of " + std::to_string(m.stride) +
                                " chunks; this level's are " + std::to_string(o.stride);
                return false;
            }
            o.layout = m.layout;
        }
        if (has.share_blocks) o.shared_blocks = m.shared_blocks;
        if (has.share_chunks) o.shared_chunks = m.shared_chunks;
        if (has.blocks) { o.blocks = m.blocks; if (p == 1) o.shared_blocks = false; }
        if (has.chunks) { o.chunks = m.chunks; if (p == 1) o.shared_chunks = false; }
        if (p == 1 && o.shared_blocks) o.blocks.clear();
        if (p == 1 && o.shared_chunks) o.chunks.clear();
        if (p == 1 && !o.shared_blocks && o.blocks.empty()) {
            if (why) *why = "plane B has no blocks of its own in this level (say blocks = own and give blocks_b.txt)";
            return false;
        }
        if (p == 1 && !o.shared_chunks && o.chunks.empty()) {
            if (why) *why = "plane B has no chunks of its own in this level (say chunks = own and give chunks_b.txt)";
            return false;
        }
        if (has.bounds) { o.left = m.left; o.right = m.right; o.top = m.top; o.bottom = m.bottom; }
    }
    if (mod.has_collision)
        for (int b = 0; b < kCollisionEntries; ++b)
            if (mod.collision_given[size_t(b)]) {
                out.collision[0][size_t(b)] = mod.collision[0][size_t(b)];
                out.collision[1][size_t(b)] = mod.collision[1][size_t(b)];
            }
    if (mod.has_objects) out.objects = mod.objects;
    // What refers to what, now that both are known.
    for (int p = 0; p < 2; ++p) {
        const Plane& pl = out.plane[size_t(p)];
        const Plane& chunks_of = p == 1 && pl.shared_chunks ? out.plane[0] : pl;
        const Plane& blocks_of = p == 1 && pl.shared_blocks ? out.plane[0] : pl;
        const size_t nchunks = chunks_of.chunks.size() / kChunkWords, nblocks = blocks_of.blocks.size() / kBlockWords;
        for (uint8_t c : pl.layout)
            if (c >= nchunks) {
                if (why) *why = std::string("plane ") + char('A' + p) + "'s layout uses chunk " + hex2(c) + "; there are " + std::to_string(nchunks);
                return false;
            }
        if (!(p == 1 && pl.shared_chunks))
            for (uint16_t w : pl.chunks)
                if ((w & 0x3FFu) >= nblocks) {
                    if (why) *why = std::string("plane ") + char('A' + p) + "'s chunks use block " + hex3(w & 0x3FFu) + "; there are " + std::to_string(nblocks);
                    return false;
                }
    }
    const uint32_t need = arena_size(out);
    if (need > arena_bytes) {
        if (why) *why = "needs " + std::to_string(need) + " bytes of level memory; this level has " + std::to_string(arena_bytes);
        return false;
    }
    return true;
}

// -- In the machine ------------------------------------------------------------

namespace {

// The level's data where the loader left it. False when it is not laid out
// the way the loader lays it out (then nothing is touched).
bool capture(const Machine& m, uint32_t end, Level& lv, std::string* why) {
    const uint32_t blk_a = rd32(m, kPlaneA + 0x28), chk_a = rd32(m, kPlaneA + 0x24), lay_a = rd32(m, kPlaneA + 0x20);
    const uint32_t blk_b = rd32(m, kPlaneB + 0x28), chk_b = rd32(m, kPlaneB + 0x24), lay_b = rd32(m, kPlaneB + 0x20);
    const bool shared_blocks = blk_b == blk_a, shared_chunks = chk_b == chk_a;
    const uint32_t blk_a_end = shared_blocks ? chk_a : blk_b;
    const uint32_t chk_a_end = shared_chunks ? lay_a : chk_b;
    auto fail = [&](const char* w) { if (why) *why = w; return false; };
    if (end <= kArena) return fail("no level data (nothing unpacked)");
    if (blk_a != kArena) return fail("plane A's blocks are not where the loader starts");
    if (!(blk_a <= blk_a_end && (shared_blocks || blk_b <= chk_a) && chk_a <= chk_a_end &&
          (shared_chunks || chk_b <= lay_a) && lay_a <= lay_b && lay_b <= end))
        return fail("the planes' data is not in the loader's order");
    if ((blk_a_end - blk_a) % 8 || (shared_blocks ? 0 : (chk_a - blk_b) % 8)) return fail("blocks are not whole");
    if ((chk_a_end - chk_a) % 128 || (shared_chunks ? 0 : (lay_a - chk_b) % 128)) return fail("chunks are not whole");
    auto words_at = [&](uint32_t from, uint32_t to, std::vector<uint16_t>& out) {
        out.clear();
        for (uint32_t a = from; a < to; a += 2) out.push_back(rd16(m, a));
    };
    lv.plane[0].shared_blocks = lv.plane[0].shared_chunks = false;
    lv.plane[1].shared_blocks = shared_blocks;
    lv.plane[1].shared_chunks = shared_chunks;
    words_at(blk_a, blk_a_end, lv.plane[0].blocks);
    words_at(chk_a, chk_a_end, lv.plane[0].chunks);
    if (shared_blocks) lv.plane[1].blocks.clear(); else words_at(blk_b, chk_a, lv.plane[1].blocks);
    if (shared_chunks) lv.plane[1].chunks.clear(); else words_at(chk_b, lay_a, lv.plane[1].chunks);
    const uint32_t lay[2][2] = {{lay_a, lay_b}, {lay_b, end}};
    for (int p = 0; p < 2; ++p) {
        const uint32_t s = p ? kPlaneB : kPlaneA;
        Plane& pl = lv.plane[size_t(p)];
        const int shift = m.wram[(s + 6) & 0xFFFF];
        if (shift > 10) return fail("a plane's layout is wider than 1024 chunks");
        pl.stride = 1 << shift;
        pl.layout.clear();
        for (uint32_t a = lay[p][0]; a < lay[p][1]; ++a) pl.layout.push_back(m.wram[a & 0xFFFF]);
        pl.right = int16_t(rd16(m, s + 8));
        pl.left = int16_t(rd16(m, s + 0xA));
        pl.bottom = int16_t(rd16(m, s + 0xC));
        pl.top = int16_t(rd16(m, s + 0xE));
        lv.has[size_t(p)] = {true, true, true, true, true, true};
    }
    // Everything the layouts use is in the level's memory. Not so in WORLD
    // ENTRANCE, whose layout uses chunks the lobby's own code puts
    // elsewhere: such a scene is neither dumped nor changed.
    for (int p = 0; p < 2; ++p) {
        const Plane& pl = lv.plane[size_t(p)];
        const Plane& chunks_of = p == 1 && shared_chunks ? lv.plane[0] : pl;
        const Plane& blocks_of = p == 1 && shared_blocks ? lv.plane[0] : pl;
        for (uint8_t c : pl.layout)
            if (c >= chunks_of.chunks.size() / kChunkWords) return fail("its layout uses chunks outside the level's memory");
        if (!(p == 1 && shared_chunks))
            for (uint16_t w : pl.chunks)
                if ((w & 0x3FFu) >= blocks_of.blocks.size() / kBlockWords) return fail("its chunks use blocks outside the level's memory");
    }
    for (int k = 0; k < 2; ++k)
        for (int b = 0; b < kCollisionEntries; ++b) lv.collision[size_t(k)][size_t(b)] = m.wram[kCollision[k] + uint32_t(b)];
    lv.has_collision = true;
    lv.collision_given.fill(true);
    return true;
}

// Writes `lv` into the level's memory the way the loader lays it out, and
// points the planes at it.
void put(Machine& m, const Level& lv) {
    uint32_t at = kArena;
    auto words = [&](const std::vector<uint16_t>& v) {
        const uint32_t start = at;
        for (uint16_t w : v) { wr16(m, at, w); at += 2; }
        return start;
    };
    const Plane& a = lv.plane[0];
    const Plane& b = lv.plane[1];
    const uint32_t blk_a = words(a.blocks);
    const uint32_t blk_b = b.shared_blocks ? blk_a : words(b.blocks);
    const uint32_t chk_a = words(a.chunks);
    const uint32_t chk_b = b.shared_chunks ? chk_a : words(b.chunks);
    uint32_t lay[2];
    for (int p = 0; p < 2; ++p) {
        lay[p] = at;
        for (uint8_t c : lv.plane[size_t(p)].layout) m.wram[(at++) & 0xFFFF] = c;
    }
    const uint32_t ptr[2][3] = {{lay[0], chk_a, blk_a}, {lay[1], chk_b, blk_b}};
    for (int p = 0; p < 2; ++p) {
        const uint32_t s = p ? kPlaneB : kPlaneA;
        wr32(m, s + 0x20, ptr[p][0]);
        wr32(m, s + 0x24, ptr[p][1]);
        wr32(m, s + 0x28, ptr[p][2]);
        const Plane& pl = lv.plane[size_t(p)];
        wr16(m, s + 8, uint16_t(pl.right));
        wr16(m, s + 0xA, uint16_t(pl.left));
        wr16(m, s + 0xC, uint16_t(pl.bottom));
        wr16(m, s + 0xE, uint16_t(pl.top));
    }
    for (int k = 0; k < 2; ++k)
        for (int b2 = 0; b2 < kCollisionEntries; ++b2) m.wram[kCollision[k] + uint32_t(b2)] = lv.collision[size_t(k)][size_t(b2)];
}

// The object slot in the ROM can be used: the ROM there is the $FF padding
// of the user's image and no ROM patch put anything in it.
bool slot_free(const Machine& m) {
    const std::vector<uint8_t>& base = m.rom.unpatched();
    if (base.size() < kObjectSlotRom + kObjectSlotSize || m.rom.data.size() < kObjectSlotRom + kObjectSlotSize) return false;
    for (uint32_t i = 0; i < kObjectSlotSize; ++i)
        if (base[kObjectSlotRom + i] != 0xFF) return false;
    for (const auto& r : m.rom.patched) {
        // (offset, length) ranges; read as (offset, end) as well, to be sure.
        const uint32_t lo = r.first, hi = std::max(r.first + r.second, r.second);
        if (lo < kObjectSlotRom + kObjectSlotSize && hi > kObjectSlotRom) return false;
    }
    return true;
}

void put_objects(Machine& m, const std::vector<Object>& list) {
    uint8_t* p = m.rom.data.data() + kObjectSlotRom;
    std::fill(p, p + kObjectSlotSize, uint8_t(0xFF));
    for (const Object& o : list) {
        const uint16_t w[4] = {o.x, o.y, o.type, o.param};
        for (uint16_t v : w) { *p++ = uint8_t(v >> 8); *p++ = uint8_t(v); }
    }
    // The $FFFF that ends it is the padding's own.
}

} // namespace

// The game's own list, as the 68K reads it (any bank).
static std::vector<Object> read_list(m68k::State* c, uint32_t a) {
    std::vector<Object> out;
    for (int i = 0; i < 256 && m68k::rd16(c, a) != 0xFFFF; ++i, a += 8)
        out.push_back({uint16_t(m68k::rd16(c, a)), uint16_t(m68k::rd16(c, a + 2)), uint16_t(m68k::rd16(c, a + 4)),
                       uint16_t(m68k::rd16(c, a + 6))});
    return out;
}

void on_object_list(Machine& m, m68k::State* c) {
    if (!m.level_mods && !m.dump_levels) return;
    const SceneKey k = scene(m);
    m.level_objects_key = -1;
    if (m.dump_levels) {
        m.level_objects = read_list(c, c->a[0]);
        m.level_objects_key = pack_key(k.zone, k.level, k.time);
    }
    m.level_mod_objects = -1;
    m.level_mod_scene = -1;
    const Level* lv = m.level_mods ? m.level_mods->find(k.zone, k.level, k.time) : nullptr;
    if (!lv || !lv->has_objects) return;
    // The level's own list (a dump put back unchanged): left where it is,
    // so the game is exactly the original.
    if (read_list(c, c->a[0]) == lv->objects) return;
    if (!slot_free(m)) {
        say(m, lv->name + ": objects not used: a ROM patch uses the place they would go");
        return;
    }
    put_objects(m, lv->objects);
    c->a[0] = kObjectSlot68k;
    m.level_mod_objects = pack_key(k.zone, k.level, k.time);
    m.level_mod_scene = m.level_mod_objects;
    say(m, lv->name + ": " + std::to_string(lv->objects.size()) + " objects placed");
}

void on_level_loaded(Machine& m, m68k::State* c) {
    const SceneKey k = scene(m);
    const int key = pack_key(k.zone, k.level, k.time);
    // The loader pushed the end of what it unpacked ($8B1B94) and has not
    // taken it back yet. Kept for the level editor (capture_loaded), on the
    // host's side only: a read of the stack, nothing the game sees.
    const uint32_t end = 0xFF0000u | m68k::rd16(c, c->a[7]);
    m.level_loaded_key = key;
    m.level_loaded_end = end;
    if (!m.level_mods && !m.dump_levels) return;
    const Level* mod = m.level_mods ? m.level_mods->find(k.zone, k.level, k.time) : nullptr;
    // Changed by a mod so far: this scene's objects, if they were placed.
    m.level_mod_scene = m.level_mod_objects == key ? key : -1;
    if (!mod && !m.dump_levels) return;
    Level original;
    original.zone = k.zone;
    original.level = k.level;
    original.time = k.time;
    original.name = folder_name(k.zone, k.level, k.time);
    std::string why;
    if (!capture(m, end, original, &why)) {
        say(m, (mod ? mod->name + ": not used: " : original.name + ": not dumped: ") + why);
        return;
    }
    if (m.level_objects_key == key) original.objects = m.level_objects;
    original.has_objects = m.level_objects_key == key;
    if (m.dump_levels && m.level_dumps.size() < 8) m.level_dumps.push_back(original);
    if (!mod || !(mod->has[0].layout || mod->has[0].chunks || mod->has[0].blocks || mod->has[0].bounds || mod->has[1].layout ||
                  mod->has[1].chunks || mod->has[1].blocks || mod->has[1].bounds || mod->has[1].share_blocks || mod->has[1].share_chunks || mod->has_collision))
        return;
    Level merged;
    if (!merge(original, *mod, end - kArena, merged, &why)) {
        say(m, mod->name + ": not used: " + why);
        return;
    }
    put(m, merged);
    m.level_loaded_end = kArena + arena_size(merged);
    m.level_mod_scene = key;
    say(m, mod->name + ": level replaced (" + std::to_string(arena_size(merged)) + " of " + std::to_string(end - kArena) +
               " bytes of level memory)");
}

void after_restore(Machine& m) {
    const uint32_t list = rd32(m, kObjectListRam) & 0xFFFFFF;
    const SceneKey k = scene(m);
    const int key = pack_key(k.zone, k.level, k.time);
    m.level_mod_scene = -1;
    const Level* lv = m.level_mods ? m.level_mods->find(k.zone, k.level, k.time) : nullptr;
    if (lv) m.level_mod_scene = key;
    if (list < kObjectSlot68k || list >= kObjectSlot68k + kObjectSlotSize) return;
    // The state is of a level whose objects a mod placed: they are put back
    // in the ROM, or, without that mod now, none (the list there may be
    // another level's).
    if (lv && lv->has_objects && slot_free(m)) {
        put_objects(m, lv->objects);
        m.level_mod_objects = key;
    } else if (slot_free(m)) {
        put_objects(m, {});
        m.level_mod_objects = -1;
        say(m, "a state saved in a level a mod changed, loaded without that mod: its objects are left out");
    }
}

void scene_of(const Machine& m, int* zone, int* level, int* time) {
    const SceneKey k = scene(m);
    if (zone) *zone = k.zone;
    if (level) *level = k.level;
    if (time) *time = k.time;
}

bool capture_loaded(const Machine& m, Level& out, std::string* why) {
    const SceneKey k = scene(m);
    const int key = pack_key(k.zone, k.level, k.time);
    if (m.level_loaded_key != key || m.level_loaded_end <= kArena) {
        if (why) *why = "the level was not loaded here (enter it again)";
        return false;
    }
    out = Level{};
    out.zone = k.zone;
    out.level = k.level;
    out.time = k.time;
    out.name = folder_name(k.zone, k.level, k.time);
    if (!capture(m, m.level_loaded_end, out, why)) return false;
    // The object list, read through the 68K's own map (the ROM bank of the
    // level: $9xxxxx shows bank 2), only where that is plain memory.
    uint32_t a = rd32(m, kObjectListRam) & 0xFFFFFF;
    out.objects.clear();
    for (int i = 0; i <= kMaxObjects; ++i, a += 8) {
        auto word = [&](uint32_t at, uint16_t& v) {
            const uint8_t* p = m.m68k.bus.rpage[(at >> 16) & 0xFF];
            if (!p) return false;
            const uint32_t o = at & 0xFFFF;
            if (o > 0xFFFE) return false;
            v = uint16_t(p[o] << 8 | p[o + 1]);
            return true;
        };
        uint16_t w[4];
        if (!word(a, w[0])) { if (why) *why = "the object list is not in memory the editor can read"; return false; }
        if (w[0] == 0xFFFF) break;
        if (i == kMaxObjects || !word(a + 2, w[1]) || !word(a + 4, w[2]) || !word(a + 6, w[3])) {
            if (why) *why = "the object list does not end where it should";
            return false;
        }
        out.objects.push_back({w[0], w[1], w[2], w[3]});
    }
    out.has_objects = true;
    return true;
}

bool active(const Machine& m) {
    if (m.level_mod_scene < 0 || !m.level_mods) return false;
    const SceneKey k = scene(m);
    return pack_key(k.zone, k.level, k.time) == m.level_mod_scene && rd16(m, 0xDFDE) == 0x18;
}

} // namespace chaotix::level_mods
