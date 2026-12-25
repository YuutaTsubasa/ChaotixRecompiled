#include "runtime/level_editor.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "runtime/system.h"
#include "runtime/vdp.h"

namespace chaotix::level_editor {

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kGameMode = 0xDFDE;
constexpr uint16_t kLevelMode = 0x18;

const level_mods::Plane& chunks_of(const Level& lv, int plane) {
    return plane == 1 && lv.plane[1].shared_chunks ? lv.plane[0] : lv.plane[size_t(plane)];
}
const level_mods::Plane& blocks_of(const Level& lv, int plane) {
    return plane == 1 && lv.plane[1].shared_blocks ? lv.plane[0] : lv.plane[size_t(plane)];
}

bool parse_hex(const std::string& w, uint32_t& out) {
    if (w.empty() || w.size() > 4) return false;
    char* end = nullptr;
    const unsigned long v = std::strtoul(w.c_str(), &end, 16);
    if (!end || *end) return false;
    out = uint32_t(v);
    return true;
}
bool parse_dec(const std::string& w, long& out) {
    if (w.empty()) return false;
    char* end = nullptr;
    out = std::strtol(w.c_str(), &end, 10);
    return end && !*end;
}

} // namespace

bool editable_zone(int zone) { return zone >= 0 && zone <= 5; }

std::string refusal(const Machine& m, const Where& w) {
    if (!w.in_game) return "NOT IN A GAME";
    if (w.time_attack) return "NOT IN TIME ATTACK";
    if (w.vs_race) return "NOT IN A VS RACE";
    if (w.netplay) return "NOT DURING NETPLAY";
    const uint16_t mode = uint16_t(m.wram[kGameMode] << 8 | m.wram[kGameMode + 1]);
    if (mode != kLevelMode) return "ONLY IN A LEVEL";
    int zone = -1, level = -1, time = -1;
    level_mods::scene_of(m, &zone, &level, &time);
    if (!editable_zone(zone)) return "NOT IN THIS PLACE";
    return {};
}

Edits edits_of(const Level& lv) {
    Edits e;
    for (int p = 0; p < 2; ++p) {
        const level_mods::Plane& pl = lv.plane[size_t(p)];
        e.layout[size_t(p)] = pl.layout;
        e.bounds[size_t(p)] = {pl.left, pl.right, pl.top, pl.bottom};
    }
    e.objects = lv.objects;
    return e;
}

void apply_edits(Level& lv, const Edits& e) {
    for (int p = 0; p < 2; ++p) {
        level_mods::Plane& pl = lv.plane[size_t(p)];
        pl.layout = e.layout[size_t(p)];
        pl.left = e.bounds[size_t(p)][0];
        pl.right = e.bounds[size_t(p)][1];
        pl.top = e.bounds[size_t(p)][2];
        pl.bottom = e.bounds[size_t(p)][3];
    }
    lv.objects = e.objects;
}

void Doc::checkpoint() {
    undo.push_back(edits_of(level));
    if (undo.size() > kUndo) undo.erase(undo.begin());
}

bool Doc::undo_last() {
    if (undo.empty()) return false;
    apply_edits(level, undo.back());
    undo.pop_back();
    return true;
}

bool open(const Machine& m, Doc& doc, std::string* why) {
    Doc d;
    if (!level_mods::capture_loaded(m, d.level, why)) return false;
    d.opened = d.saved = edits_of(d.level);
    // A level mod in force: the parts it gave go with every save, since the
    // save's folder takes its place for this level.
    if (level_mods::active(m) && m.level_mods) {
        if (const Level* mod = m.level_mods->find(d.level.zone, d.level.level, d.level.time)) {
            for (int p = 0; p < 2; ++p) {
                d.carry.layout[size_t(p)] = mod->has[size_t(p)].layout;
                d.carry.chunks[size_t(p)] = mod->has[size_t(p)].chunks;
                d.carry.blocks[size_t(p)] = mod->has[size_t(p)].blocks;
            }
            d.carry.collision = mod->has_collision;
            d.carry.objects = mod->has_objects;
        }
    }
    d.vram.assign(m.vdp.vram, m.vdp.vram + 0x10000);
    std::copy(std::begin(m.vdp.cram), std::end(m.vdp.cram), d.cram.begin());
    d.backdrop = uint8_t(m.vdp.reg[7] & 0x3F);
    doc = std::move(d);
    return true;
}

// -- Edits -------------------------------------------------------------------

int columns(const Level& lv, int plane) { return lv.plane[size_t(plane)].stride; }

int rows(const Level& lv, int plane) {
    const level_mods::Plane& pl = lv.plane[size_t(plane)];
    return pl.stride > 0 ? int((pl.layout.size() + size_t(pl.stride) - 1) / size_t(pl.stride)) : 0;
}

int cell_index(const Level& lv, int plane, int col, int row) {
    const level_mods::Plane& pl = lv.plane[size_t(plane)];
    if (col < 0 || row < 0 || col >= pl.stride) return -1;
    const size_t i = size_t(row) * size_t(pl.stride) + size_t(col);
    return i < pl.layout.size() ? int(i) : -1;
}

int chunk_count(const Level& lv, int plane) {
    return int(chunks_of(lv, plane).chunks.size() / level_mods::kChunkWords);
}

int cell(const Level& lv, int plane, int col, int row) {
    const int i = cell_index(lv, plane, col, row);
    return i < 0 ? -1 : lv.plane[size_t(plane)].layout[size_t(i)];
}

bool set_cell(Level& lv, int plane, int col, int row, int chunk) {
    const int i = cell_index(lv, plane, col, row);
    if (i < 0 || chunk < 0 || chunk >= chunk_count(lv, plane) || chunk > 0xFF) return false;
    lv.plane[size_t(plane)].layout[size_t(i)] = uint8_t(chunk);
    return true;
}

bool valid_type(uint16_t type) { return type % 4 == 0 && type > 0 && type <= level_mods::kMaxObjectType; }

int add_object(Level& lv, const Object& o) {
    if (int(lv.objects.size()) >= level_mods::kMaxObjects || o.x == 0xFFFF || !valid_type(o.type)) return -1;
    size_t at = 0;
    while (at < lv.objects.size() && lv.objects[at].x <= o.x) ++at;
    lv.objects.insert(lv.objects.begin() + long(at), o);
    return int(at);
}

int move_object(Level& lv, int i, int x, int y) {
    if (i < 0 || i >= int(lv.objects.size())) return -1;
    Object o = lv.objects[size_t(i)];
    o.x = uint16_t(std::clamp(x, 0, 0xFFFE));
    o.y = uint16_t(std::clamp(y, 0, 0xFFFF));
    // Where it stands in the list stays as it is while it is still in
    // order there: the game's few out of place stay out of place.
    const bool after_prev = i == 0 || lv.objects[size_t(i - 1)].x <= o.x;
    const bool before_next = i + 1 >= int(lv.objects.size()) || o.x <= lv.objects[size_t(i + 1)].x;
    if (after_prev && before_next) {
        lv.objects[size_t(i)] = o;
        return i;
    }
    lv.objects.erase(lv.objects.begin() + i);
    return add_object(lv, o);
}

bool delete_object(Level& lv, int i) {
    if (i < 0 || i >= int(lv.objects.size())) return false;
    lv.objects.erase(lv.objects.begin() + i);
    return true;
}

int object_at(const Level& lv, int x, int y, int radius) {
    int best = -1;
    long best_d = 0;
    for (size_t i = 0; i < lv.objects.size(); ++i) {
        const long dx = long(lv.objects[i].x) - x, dy = long(lv.objects[i].y) - y;
        if (std::labs(dx) > radius || std::labs(dy) > radius) continue;
        const long d = dx * dx + dy * dy;
        if (best < 0 || d < best_d) { best = int(i); best_d = d; }
    }
    return best;
}

std::vector<Object> object_kinds(const Level& lv) {
    std::vector<Object> out;
    for (const Object& o : lv.objects)
        if (std::none_of(out.begin(), out.end(), [&](const Object& k) { return k.type == o.type; }))
            out.push_back({0, 0, o.type, o.param});
    std::sort(out.begin(), out.end(), [](const Object& a, const Object& b) { return a.type < b.type; });
    return out;
}

void set_bounds(Level& lv, int plane, int left, int right, int top, int bottom) {
    level_mods::Plane& pl = lv.plane[size_t(plane)];
    auto c = [](int v) { return int16_t(std::clamp(v, -32768, 32767)); };
    pl.left = c(left);
    pl.right = c(std::max(left, right));
    pl.top = c(top);
    pl.bottom = c(std::max(top, bottom));
}

// -- Scripted edits ----------------------------------------------------------

bool run_script(Doc& doc, const std::string& script, std::string* why) {
    std::string text = script;
    std::replace(text.begin(), text.end(), ';', '\n');
    std::istringstream in(text);
    std::string line;
    int number = 0;
    auto bad = [&](const std::string& w) {
        if (why) *why = "edit " + std::to_string(number) + " (" + line + "): " + w;
        return false;
    };
    Level& lv = doc.level;
    while (std::getline(in, line)) {
        ++number;
        std::istringstream ws(line);
        std::vector<std::string> w;
        for (std::string x; ws >> x;) w.push_back(x);
        if (w.empty()) continue;
        doc.checkpoint();
        const std::string& op = w[0];
        uint32_t h[4] = {};
        long d[5] = {};
        if (op == "move" && w.size() == 4 && parse_dec(w[1], d[0]) && parse_hex(w[2], h[0]) && parse_hex(w[3], h[1])) {
            if (move_object(lv, int(d[0]), int(h[0]), int(h[1])) < 0) return bad("no such object");
        } else if (op == "delete" && w.size() == 2 && parse_dec(w[1], d[0])) {
            if (!delete_object(lv, int(d[0]))) return bad("no such object");
        } else if (op == "add" && w.size() == 5 && parse_hex(w[1], h[0]) && parse_hex(w[2], h[1]) &&
                   parse_hex(w[3], h[2]) && parse_hex(w[4], h[3])) {
            if (add_object(lv, {uint16_t(h[0]), uint16_t(h[1]), uint16_t(h[2]), uint16_t(h[3])}) < 0)
                return bad("cannot add it (a full list or not an object type)");
        } else if (op == "param" && w.size() == 3 && parse_dec(w[1], d[0]) && parse_hex(w[2], h[0])) {
            if (d[0] < 0 || d[0] >= long(lv.objects.size())) return bad("no such object");
            lv.objects[size_t(d[0])].param = uint16_t(h[0]);
        } else if (op == "cell" && w.size() == 5 && (w[1] == "A" || w[1] == "B" || w[1] == "a" || w[1] == "b") &&
                   parse_dec(w[2], d[0]) && parse_dec(w[3], d[1]) && parse_hex(w[4], h[0])) {
            const int plane = (w[1] == "B" || w[1] == "b") ? 1 : 0;
            if (!set_cell(lv, plane, int(d[0]), int(d[1]), int(h[0]))) return bad("outside the layout, or no such chunk");
        } else if (op == "bounds" && w.size() == 6 && (w[1] == "A" || w[1] == "B" || w[1] == "a" || w[1] == "b") &&
                   parse_dec(w[2], d[0]) && parse_dec(w[3], d[1]) && parse_dec(w[4], d[2]) && parse_dec(w[5], d[3])) {
            set_bounds(lv, (w[1] == "B" || w[1] == "b") ? 1 : 0, int(d[0]), int(d[1]), int(d[2]), int(d[3]));
        } else {
            return bad("not an edit");
        }
    }
    return true;
}

// -- Saving ----------------------------------------------------------------

std::vector<std::pair<std::string, std::string>> files_to_save(const Doc& doc) {
    const Edits now = edits_of(doc.level);
    std::vector<std::pair<std::string, std::string>> out;
    for (auto& f : level_mods::to_files(doc.level)) {
        const std::string& n = f.first;
        bool keep = n == "level.ini";
        for (int p = 0; p < 2; ++p) {
            const char letter = char('a' + p);
            if (n == std::string("layout_") + letter + ".txt")
                keep = doc.carry.layout[size_t(p)] || now.layout[size_t(p)] != doc.opened.layout[size_t(p)];
            if (n == std::string("chunks_") + letter + ".txt") keep = doc.carry.chunks[size_t(p)];
            if (n == std::string("blocks_") + letter + ".txt") keep = doc.carry.blocks[size_t(p)];
        }
        if (n == "collision.txt") keep = doc.carry.collision;
        if (n == "objects.txt") keep = doc.carry.objects || now.objects != doc.opened.objects;
        if (keep) out.push_back(std::move(f));
    }
    return out;
}

Level as_mod(const Doc& doc) {
    Level lv;
    lv.name = "LEVEL EDITOR";
    std::vector<std::string> messages;
    // Read back from the very text a save writes, so a TEST plays what SAVE
    // would keep.
    for (const auto& f : files_to_save(doc)) level_mods::parse_file(f.first, f.second, lv, &messages);
    lv.name = "LEVEL EDITOR";
    return lv;
}

bool save(Doc& doc, const std::string& pack_dir, std::string* folder, std::string* why) {
    std::error_code ec;
    const fs::path pack = fs::u8path(pack_dir);
    const fs::path dir = pack / "Levels" / fs::u8path(level_mods::folder_name(doc.level.zone, doc.level.level, doc.level.time));
    fs::create_directories(dir, ec);
    if (ec) {
        if (why) *why = "cannot make " + dir.u8string() + ": " + ec.message();
        return false;
    }
    const fs::path ini = pack / "mod.ini";
    if (!fs::exists(ini, ec)) {
        std::ofstream out(ini, std::ios::binary);
        out << "[Mod]\n"
               "name = Level editor\n"
               "description = The levels saved with the game's LEVEL EDITOR (pause menu, in a level).\n"
               "description = Each folder in Levels is a level mod (docs/LEVEL_MODS.md); its files can be edited by hand too.\n";
        if (!out) {
            if (why) *why = "cannot write " + ini.u8string();
            return false;
        }
    }
    const auto files = files_to_save(doc);
    for (const auto& f : files) {
        std::ofstream out(dir / f.first, std::ios::binary);
        out << f.second;
        if (!out) {
            if (why) *why = "cannot write " + (dir / f.first).u8string();
            return false;
        }
    }
    // A part an earlier save wrote and this one does not: the level's own
    // again (UNDO back to it, say), so its file goes.
    static const char* const kParts[] = {"layout_a.txt", "layout_b.txt", "chunks_a.txt", "chunks_b.txt", "blocks_a.txt",
                                         "blocks_b.txt", "collision.txt", "objects.txt"};
    for (const char* n : kParts)
        if (std::none_of(files.begin(), files.end(), [&](const auto& f) { return f.first == n; }))
            fs::remove(dir / n, ec);
    doc.saved = edits_of(doc.level);
    if (folder) *folder = dir.u8string();
    return true;
}

// -- Drawing -----------------------------------------------------------------

uint32_t backdrop_rgb(const Doc& doc) { return Vdp::cram_to_rgb(doc.cram[doc.backdrop & 63]); }

void render_chunk(const Doc& doc, int plane, int chunk, uint32_t* out, int pitch) {
    const level_mods::Plane& cp = chunks_of(doc.level, plane);
    const level_mods::Plane& bp = blocks_of(doc.level, plane);
    const size_t nblocks = bp.blocks.size() / level_mods::kBlockWords;
    uint32_t pal[64];
    for (int i = 0; i < 64; ++i) pal[i] = Vdp::cram_to_rgb(doc.cram[size_t(i)]);
    for (int y = 0; y < 128; ++y) std::fill(out + y * pitch, out + y * pitch + 128, 0u);
    if (chunk < 0 || size_t(chunk + 1) * level_mods::kChunkWords > cp.chunks.size() || doc.vram.size() < 0x10000) return;
    for (int by = 0; by < 8; ++by)
        for (int bx = 0; bx < 8; ++bx) {
            const uint16_t bw = cp.chunks[size_t(chunk) * level_mods::kChunkWords + size_t(by * 8 + bx)];
            const size_t block = bw & 0x3FF;
            if (block >= nblocks) continue;
            const bool bh = (bw & 0x400) != 0, bv = (bw & 0x800) != 0;
            for (int q = 0; q < 4; ++q) {
                // A block flipped swaps its tiles as well as flipping each.
                const int qx = (q & 1) ^ (bh ? 1 : 0), qy = (q >> 1) ^ (bv ? 1 : 0);
                const uint16_t t = bp.blocks[block * level_mods::kBlockWords + size_t(q)];
                const bool th = ((t & 0x800) != 0) != bh, tv = ((t & 0x1000) != 0) != bv;
                const uint32_t base = (uint32_t(t) & 0x7FF) << 5;
                const int line = (t >> 13) & 3;
                for (int py = 0; py < 8; ++py) {
                    const int sy = tv ? 7 - py : py;
                    uint32_t* row = out + (by * 16 + qy * 8 + py) * pitch + bx * 16 + qx * 8;
                    for (int px = 0; px < 8; ++px) {
                        const int sx = th ? 7 - px : px;
                        const uint8_t b = doc.vram[(base + uint32_t(sy) * 4 + uint32_t(sx >> 1)) & 0xFFFF];
                        const int c = (sx & 1) ? (b & 15) : (b >> 4);
                        row[px] = c ? pal[line * 16 + c] : 0u;
                    }
                }
            }
        }
}

} // namespace chaotix::level_editor
