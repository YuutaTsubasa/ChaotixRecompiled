// Level mods (issue #229): the text files a level is written to and read
// from, what a damaged one is refused for, and how a mod goes over the level
// the game loaded. The game itself is in test_level_mods.py.
#include "runtime/level_mods.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "runtime/mod_packs.h"
#include "test_framework.h"

using namespace chaotix;
using namespace chaotix::level_mods;
namespace fs = std::filesystem;

namespace {

fs::path fresh(const std::string& name) {
    const fs::path d = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

void write_text(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

// A small level, shaped like the game's: plane A with 4 blocks, 2 chunks
// and a 4-wide layout; plane B with blocks of its own and plane A's chunks.
Level sample() {
    Level lv;
    lv.zone = 0;
    lv.level = 1;
    lv.time = 2;
    lv.name = folder_name(0, 1, 2);
    Plane& a = lv.plane[0];
    a.stride = 4;
    a.layout = {0, 1, 1, 0, 1, 0, 0};  // the last row shorter, as in the game
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < kChunkWords; ++i) a.chunks.push_back(uint16_t((i + c) % 4 | (c ? 0xC000 : 0)));
    for (int b = 0; b < 4 * kBlockWords; ++b) a.blocks.push_back(uint16_t(0x2000 + b));
    a.left = 0; a.right = 4032; a.top = 0; a.bottom = 2048;
    Plane& b = lv.plane[1];
    b.stride = 2;
    b.layout = {1, 0};
    b.shared_chunks = true;
    for (int i = 0; i < 2 * kBlockWords; ++i) b.blocks.push_back(uint16_t(0x4000 + i));
    b.left = -8; b.right = 192; b.top = 0; b.bottom = 384;
    for (int i = 0; i < kCollisionEntries; ++i) {
        lv.collision[0][size_t(i)] = uint8_t(i);
        lv.collision[1][size_t(i)] = uint8_t(255 - (i & 0xFF));
    }
    lv.objects = {{0x00B3, 0x0280, 0x0164, 0}, {0x00BD, 0x051C, 0x0024, 0x0F1B}};
    for (auto& h : lv.has) h = {true, true, true, true, true, true};
    lv.has_collision = lv.has_objects = true;
    lv.collision_given.fill(true);
    return lv;
}

// The level read back from its files, as a mod.
bool reparse(const Level& lv, Level& out, std::vector<std::string>* messages = nullptr) {
    const fs::path dir = fresh("chaotix_level_mods_rt") / lv.name;
    if (!write_folder(dir.u8string(), lv)) return false;
    return read_folder(dir.u8string(), out, messages);
}

bool refused(const std::string& file, const std::string& text, std::string* said = nullptr) {
    Level lv;
    lv.name = "T";
    std::vector<std::string> messages;
    const bool ok = parse_file(file, text, lv, &messages);
    if (said) *said = messages.empty() ? std::string() : messages.front();
    return !ok && !messages.empty();
}

} // namespace

TEST(LevelMods, FolderNames) {
    CHECK_STR(folder_name(0, 1, 0), "BOTANIC_BASE_1_MORNING");
    CHECK_STR(folder_name(4, 3, 3), "MARINA_MADNESS_3_NIGHT");
    CHECK_STR(folder_name(2, 0, -1), "AMAZING_ARENA_0");
}

TEST(LevelMods, WrittenAndReadBackTheSame) {
    const Level lv = sample();
    Level back;
    CHECK(reparse(lv, back));
    CHECK_EQ(back.zone, 0);
    CHECK_EQ(back.level, 1);
    CHECK_EQ(back.time, 2);
    for (int p = 0; p < 2; ++p) {
        CHECK_EQ(back.plane[p].stride, lv.plane[p].stride);
        CHECK(back.plane[p].layout == lv.plane[p].layout);
        CHECK_EQ(back.plane[p].left, lv.plane[p].left);
        CHECK_EQ(back.plane[p].right, lv.plane[p].right);
        CHECK_EQ(back.plane[p].top, lv.plane[p].top);
        CHECK_EQ(back.plane[p].bottom, lv.plane[p].bottom);
    }
    CHECK(back.plane[0].chunks == lv.plane[0].chunks);
    CHECK(back.plane[0].blocks == lv.plane[0].blocks);
    CHECK(back.plane[1].blocks == lv.plane[1].blocks);
    CHECK(back.plane[1].shared_chunks);
    CHECK(!back.plane[1].shared_blocks);
    CHECK(!back.has[1].chunks);  // shared: no chunks_b.txt
    CHECK(back.collision == lv.collision);
    CHECK(back.objects == lv.objects);
    // Merged over the level it came from, it is that level.
    Level merged;
    std::string why;
    CHECK(merge(lv, back, arena_size(lv), merged, &why));
    CHECK(merged.plane[0].layout == lv.plane[0].layout);
    CHECK(merged.plane[1].blocks == lv.plane[1].blocks);
    CHECK(merged.objects == lv.objects);
}

TEST(LevelMods, OnlyLevelIniChangesNothing) {
    const Level lv = sample();
    Level mod;
    mod.name = "M";
    CHECK(parse_file("level.ini", "[Level]\nzone = 0\nlevel = 1\n", mod, nullptr));
    CHECK_EQ(mod.time, -1);
    Level merged;
    CHECK(merge(lv, mod, arena_size(lv), merged, nullptr));
    CHECK(merged.plane[0].layout == lv.plane[0].layout);
    CHECK(merged.plane[0].chunks == lv.plane[0].chunks);
    CHECK(merged.collision == lv.collision);
    CHECK(merged.objects == lv.objects);
}

TEST(LevelMods, AnEditGoesIn) {
    const Level lv = sample();
    Level mod;
    mod.name = "M";
    CHECK(parse_file("level.ini", "[Level]\nzone=0\nlevel=1\ntime=2\n", mod, nullptr));
    CHECK(parse_file("layout_a.txt", "01 01 01 01\n00 00 00\n", mod, nullptr));
    CHECK(parse_file("collision.txt", "# one block\n005: 12 34\n", mod, nullptr));
    CHECK(parse_file("objects.txt", "0100 0200 0024 0F05 # a ring row\n", mod, nullptr));
    Level merged;
    std::string why;
    CHECK(merge(lv, mod, arena_size(lv), merged, &why));
    CHECK(merged.plane[0].layout == (std::vector<uint8_t>{1, 1, 1, 1, 0, 0, 0}));
    CHECK_EQ(merged.collision[0][5], 0x12);
    CHECK_EQ(merged.collision[1][5], 0x34);
    CHECK_EQ(merged.collision[0][6], 6);  // a block not given keeps its own
    CHECK_EQ(merged.objects.size(), 1u);
    CHECK_EQ(merged.objects[0].x, 0x100);
    CHECK_EQ(merged.objects[0].param, 0x0F05);
}

TEST(LevelMods, DamagedFilesAreRefused) {
    std::string said;
    CHECK(refused("layout_a.txt", "01 02\n01 0G\n", &said));
    CHECK(said.find("layout_a.txt:2") != std::string::npos);
    CHECK(refused("layout_a.txt", "01 02\n01 02 03\n"));          // wider than the first row
    CHECK(refused("layout_a.txt", "01 02\n01\n01 02\n"));         // a short row before the last
    CHECK(refused("layout_a.txt", "100\n"));                      // not a byte
    CHECK(refused("layout_a.txt", "# nothing\n"));                // empty
    CHECK(refused("chunks_a.txt", "chunk 01\n"));                 // out of order
    CHECK(refused("chunks_a.txt", "chunk 00\n0000 0000\n"));      // a short row
    CHECK(refused("chunks_a.txt", "chunk 00\n" + std::string(7, '\n') + "0 0 0 0 0 0 0 0\n"));  // 1 row of 8
    CHECK(refused("chunks_a.txt", "0000 0000 0000 0000 0000 0000 0000 0000\n"));  // no chunk line
    CHECK(refused("blocks_a.txt", "001: 0 0 0 0\n"));             // starts at 001
    CHECK(refused("blocks_a.txt", "000: 0 0 0\n"));               // 3 tiles
    CHECK(refused("blocks_a.txt", "000: 0 0 0 10000\n"));         // not a word
    CHECK(refused("collision.txt", "400: 00 00\n"));              // no block 400
    CHECK(refused("collision.txt", "000: 00\n"));
    CHECK(refused("objects.txt", "0100 0200 0025 0000\n"));       // not a type
    CHECK(refused("objects.txt", "0100 0200 0000 0000\n"));
    CHECK(refused("objects.txt", "0100 0200 0324 0000\n"));       // past the last
    CHECK(refused("objects.txt", "FFFF 0200 0024 0000\n"));       // the list's end mark
    CHECK(refused("objects.txt", "0100 0200 0024\n"));
    std::string many;
    for (int i = 0; i < 256; ++i) many += "0100 0200 0024 0000\n";
    CHECK(refused("objects.txt", many));
    CHECK(refused("level.ini", "[Level]\nzone = 11\nlevel = 0\n"));
    CHECK(refused("level.ini", "[Level]\nlevel = 0\n"));          // no zone
    CHECK(refused("level.ini", "[Level]\nzone = 0\nlevel = 0\ncolour = red\n"));
    CHECK(refused("level.ini", "[PlaneB]\nblocks = maybe\n[Level]\nzone=0\nlevel=0\n"));
    CHECK(refused("level.ini", "[Level]\nzone=0\nlevel=0\n[PlaneA]\nright = 3000\n"));  // one bound of four
    // Bytes that are no text at all: refused, not a crash.
    std::string junk;
    for (int i = 0; i < 4096; ++i) junk += char((i * 37) & 0xFF);
    for (const char* f : {"level.ini", "layout_a.txt", "chunks_b.txt", "blocks_a.txt", "collision.txt", "objects.txt"})
        CHECK(refused(f, junk));
}

TEST(LevelMods, CommentsBomAndCaseAreFine) {
    Level lv;
    lv.name = "T";
    CHECK(parse_file("LEVEL.INI", "\xEF\xBB\xBF; made by hand\n[level]\nZone = 3 # TECHNO TOWER\nlevel=2\n", lv, nullptr));
    CHECK_EQ(lv.zone, 3);
    CHECK(parse_file("objects.txt", "$0100 0x0200 0024 0f1b\n\n", lv, nullptr));
    CHECK_EQ(lv.objects[0].x, 0x100);
    CHECK_EQ(lv.objects[0].param, 0x0F1B);
}

TEST(LevelMods, AFolderThatDoesNotFitItselfIsRefused) {
    Level lv = sample();
    lv.plane[0].layout[2] = 5;  // chunk 05; there are 2
    Level back;
    std::vector<std::string> messages;
    CHECK(!reparse(lv, back, &messages));
    bool told = false;
    for (const auto& msg : messages) told = told || msg.find("chunk 05") != std::string::npos;
    CHECK(told);
    lv = sample();
    lv.plane[0].chunks[3] = 0x0010;  // block 010; there are 4
    CHECK(!reparse(lv, back));
}

TEST(LevelMods, MergeChecksWhatTheLevelCanHold) {
    const Level lv = sample();
    std::string why;
    Level merged;
    // Rows of another width: the game's layout width stays.
    Level mod;
    mod.name = "M";
    CHECK(parse_file("layout_a.txt", "01 01\n", mod, nullptr));
    CHECK(!merge(lv, mod, arena_size(lv), merged, &why));
    CHECK(why.find("rows of 2") != std::string::npos);
    // A layout using a chunk the level does not have.
    mod = Level{};
    CHECK(parse_file("layout_a.txt", "01 01 07 01\n", mod, nullptr));
    CHECK(!merge(lv, mod, arena_size(lv), merged, &why));
    // More data than the level's memory.
    mod = Level{};
    std::string text;
    for (int r = 0; r < 4; ++r) text += "01 01 01 01\n";
    CHECK(parse_file("layout_a.txt", text, mod, nullptr));
    CHECK(!merge(lv, mod, arena_size(lv), merged, &why));
    CHECK(why.find("bytes of level memory") != std::string::npos);
    CHECK(merge(lv, mod, arena_size(lv) + 9, merged, &why));
    // Plane B told to have its own chunks without any.
    mod = Level{};
    CHECK(parse_file("level.ini", "[Level]\nzone=0\nlevel=1\n[PlaneB]\nchunks = own\n", mod, nullptr));
    CHECK(!merge(lv, mod, arena_size(lv), merged, &why));
    // Plane B sharing plane A's blocks: they are no longer its own.
    mod = Level{};
    CHECK(parse_file("level.ini", "[Level]\nzone=0\nlevel=1\n[PlaneB]\nblocks = shared\n", mod, nullptr));
    CHECK(merge(lv, mod, arena_size(lv), merged, &why));
    CHECK(merged.plane[1].shared_blocks);
    CHECK(merged.plane[1].blocks.empty());
    CHECK_EQ(arena_size(merged), arena_size(lv) - uint32_t(lv.plane[1].blocks.size() * 2));
}

TEST(LevelMods, LoadFindsLevelsAndSkipsDump) {
    const fs::path a = fresh("chaotix_level_mods_a"), b = fresh("chaotix_level_mods_b");
    write_text(a / "Dump" / "X" / "level.ini", "[Level]\nzone=0\nlevel=1\n");
    write_text(a / "Any" / "level.ini", "[Level]\nzone=0\nlevel=1\n");
    write_text(a / "Any" / "objects.txt", "0100 0200 0024 0000\n");
    write_text(a / "Broken" / "level.ini", "[Level]\nzone=0\nlevel=2\n");
    write_text(a / "Broken" / "layout_a.txt", "zz\n");
    write_text(a / "NoIni" / "objects.txt", "0100 0200 0024 0000\n");
    write_text(b / "Night" / "level.ini", "[Level]\nzone=0\nlevel=1\ntime=3\n");
    write_text(b / "Night" / "objects.txt", "0300 0200 0024 0000\n0400 0200 0024 0000\n");
    std::vector<std::string> messages;
    const auto set = load({a.u8string(), b.u8string()}, &messages);
    CHECK_EQ(set->levels.size(), 2u);
    CHECK(set->find(0, 2, 0) == nullptr);  // the broken one
    const Level* any = set->find(0, 1, 0);
    CHECK(any && any->objects.size() == 1);
    const Level* night = set->find(0, 1, 3);
    CHECK(night && night->objects.size() == 2);
    CHECK(set->find(1, 1, 0) == nullptr);
    bool told_broken = false, told_noini = false;
    for (const auto& msg : messages) {
        told_broken = told_broken || msg.find("Broken") != std::string::npos;
        told_noini = told_noini || msg.find("NoIni") != std::string::npos;
    }
    CHECK(told_broken);
    CHECK(told_noini);
}

TEST(LevelMods, AModPackWithLevels) {
    const fs::path root = fresh("chaotix_level_mods_packs");
    write_text(root / "OnlyDump" / "Levels" / "Dump" / "X" / "level.ini", "[Level]\nzone=0\nlevel=1\n");
    write_text(root / "Real" / "Levels" / "BB1" / "level.ini", "[Level]\nzone=0\nlevel=1\n");
    const auto packs = mod_packs::discover(root.u8string(), "1.0.0", nullptr);
    bool only_dump = true, real = false;
    for (const auto& p : packs) {
        if (p.id == "OnlyDump") only_dump = p.levels;
        if (p.id == "Real") real = p.levels && p.has(mod_packs::kLevels);
    }
    CHECK(!only_dump);
    CHECK(real);
}
