// The level editor (issue #229, runtime/level_editor.h): its edits keep a
// level a valid level mod, what it saves reads back as the level edited, a
// TEST plays what a SAVE keeps, and where it refuses to open. The game
// itself is in test_level_editor.py.
#include "runtime/level_editor.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "runtime/system.h"
#include "test_framework.h"

using namespace chaotix;
using namespace chaotix::level_editor;
using level_mods::Plane;
namespace fs = std::filesystem;

namespace {

fs::path fresh(const std::string& name) {
    const fs::path d = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

// A small level shaped like the game's (as test_level_mods.cpp's): plane A
// with 4 blocks, 3 chunks and a 4-wide layout; plane B with blocks of its
// own and plane A's chunks.
Doc sample() {
    Doc d;
    Level& lv = d.level;
    lv.zone = 0;
    lv.level = 1;
    lv.time = 2;
    lv.name = level_mods::folder_name(0, 1, 2);
    Plane& a = lv.plane[0];
    a.stride = 4;
    a.layout = {0, 1, 1, 0, 1, 0, 0, 2};
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < level_mods::kChunkWords; ++i) a.chunks.push_back(uint16_t((i + c) % 4));
    for (int b = 0; b < 4 * level_mods::kBlockWords; ++b) a.blocks.push_back(uint16_t(0x2000 + b));
    a.left = 0; a.right = 192; a.top = 0; a.bottom = 32;
    Plane& b = lv.plane[1];
    b.stride = 2;
    b.layout = {1, 0};
    b.shared_chunks = true;
    for (int i = 0; i < 2 * level_mods::kBlockWords; ++i) b.blocks.push_back(uint16_t(0x4000 + i));
    b.left = 0; b.right = 64; b.top = 0; b.bottom = 0;
    lv.objects = {{0x0040, 0x0080, 0x0164, 0}, {0x0100, 0x0090, 0x0024, 0x0F1B}, {0x00F0, 0x0050, 0x010C, 3},
                  {0x0180, 0x0060, 0x0024, 0x0F1A}};  // the third out of place, as a few of the game's are
    for (auto& h : lv.has) h = {true, true, true, true, true, true};
    lv.has_collision = lv.has_objects = true;
    lv.collision_given.fill(true);
    d.opened = d.saved = edits_of(lv);
    return d;
}

} // namespace

TEST(LevelEditor, ObjectsKeepTheOrderTheGameWalks) {
    Doc d = sample();
    // Added before the first further right; the one out of place stays.
    CHECK_EQ(add_object(d.level, {0x0120, 0x10, 0x0024, 1}), 3);
    CHECK_EQ(d.level.objects[2].x, 0x00F0);
    CHECK_EQ(d.level.objects[3].x, 0x0120);
    // Moving within its neighbours keeps its place; past them it moves.
    CHECK_EQ(move_object(d.level, 3, 0x0130, 0x20), 3);
    CHECK_EQ(d.level.objects[3].y, 0x20);
    const int i = move_object(d.level, 3, 0x0010, 0x20);
    CHECK_EQ(i, 0);
    CHECK_EQ(d.level.objects[0].x, 0x0010);
    CHECK(delete_object(d.level, 0));
    CHECK(!delete_object(d.level, 99));
    // Not an object type, an X that ends the list, a full list: refused.
    CHECK_EQ(add_object(d.level, {0x10, 0x10, 0x0026, 0}), -1);
    CHECK_EQ(add_object(d.level, {0xFFFF, 0x10, 0x0024, 0}), -1);
    while (int(d.level.objects.size()) < level_mods::kMaxObjects) add_object(d.level, {0x10, 0x10, 0x0024, 0});
    CHECK_EQ(add_object(d.level, {0x10, 0x10, 0x0024, 0}), -1);
}

TEST(LevelEditor, FindsObjectsAndKinds) {
    const Doc d = sample();
    CHECK_EQ(object_at(d.level, 0x0102, 0x0092, 8), 1);
    CHECK_EQ(object_at(d.level, 0x0300, 0x0092, 8), -1);
    const auto kinds = object_kinds(d.level);
    CHECK_EQ(kinds.size(), size_t(3));
    CHECK_EQ(kinds[0].type, 0x0024);
    CHECK_EQ(kinds[0].param, 0x0F1B);  // the first one's
    CHECK_EQ(kinds[2].type, 0x0164);
}

TEST(LevelEditor, CellsStayInTheLayout) {
    Doc d = sample();
    CHECK_EQ(rows(d.level, 0), 2);
    CHECK_EQ(columns(d.level, 0), 4);
    CHECK_EQ(chunk_count(d.level, 1), 3);  // plane B shares plane A's
    CHECK(set_cell(d.level, 0, 1, 1, 2));
    CHECK_EQ(cell(d.level, 0, 1, 1), 2);
    CHECK(!set_cell(d.level, 0, 4, 0, 1));   // past the row
    CHECK(!set_cell(d.level, 0, 0, 2, 1));   // past the last row
    CHECK(!set_cell(d.level, 0, 0, 0, 3));   // no chunk 3
    CHECK(set_cell(d.level, 1, 1, 0, 2));
    CHECK_EQ(cell(d.level, 0, 0, 5), -1);
}

TEST(LevelEditor, ScriptAndUndo) {
    Doc d = sample();
    std::string why;
    CHECK(run_script(d, "add 0200 0040 0024 0F1B; move 0 0050 0070\ncell A 2 0 2; bounds A 0 100 0 16; param 1 0007", &why));
    CHECK(d.dirty());
    CHECK_EQ(d.level.plane[0].right, 100);
    CHECK_EQ(cell(d.level, 0, 2, 0), 2);
    CHECK_EQ(d.undo.size(), size_t(5));
    while (d.undo_last()) {}
    CHECK(!d.dirty());
    CHECK(!run_script(d, "cell A 9 9 01", &why));
    CHECK(why.find("outside the layout") != std::string::npos);
    CHECK(!run_script(d, "jump 1", &why));
    CHECK(!run_script(d, "delete 40", &why));
}

TEST(LevelEditor, SavesOnlyWhatChanged) {
    Doc d = sample();
    auto names = [](const Doc& doc) {
        std::string s;
        for (const auto& f : files_to_save(doc)) s += f.first + " ";
        return s;
    };
    CHECK_STR(names(d), "level.ini ");
    set_cell(d.level, 0, 0, 0, 2);
    CHECK_STR(names(d), "level.ini layout_a.txt ");
    add_object(d.level, {0x10, 0x10, 0x0024, 0});
    CHECK_STR(names(d), "level.ini layout_a.txt objects.txt ");
    // A mod in force when it opened: the parts it gave go along.
    Doc m = sample();
    m.carry.chunks[0] = m.carry.blocks[1] = m.carry.collision = true;
    CHECK_STR(names(m), "level.ini chunks_a.txt blocks_b.txt collision.txt ");
}

TEST(LevelEditor, SavedReadsBackAsTheLevelEdited) {
    Doc d = sample();
    const Level original = d.level;
    std::string why, folder;
    CHECK(run_script(d, "add 0200 0040 0024 0F1B; delete 0; cell A 3 1 1; cell B 0 0 2; bounds A 0 128 0 0", &why));
    const fs::path pack = fresh("chaotix_level_editor_save") / kPackId;
    CHECK(save(d, pack.u8string(), &folder, &why));
    CHECK(!d.dirty());
    CHECK(fs::exists(pack / "mod.ini"));
    const fs::path dir = pack / "Levels" / "BOTANIC_BASE_1_SUNSET";
    CHECK(fs::exists(dir / "level.ini"));
    CHECK(fs::exists(dir / "objects.txt"));
    CHECK(!fs::exists(dir / "chunks_a.txt"));
    // Read as the game reads it, over the level as it was: the edits.
    Level mod, merged;
    std::vector<std::string> messages;
    CHECK(level_mods::read_folder(dir.u8string(), mod, &messages));
    CHECK(level_mods::merge(original, mod, level_mods::arena_size(original), merged, &why));
    CHECK(edits_of(merged) == edits_of(d.level));
    CHECK(merged.plane[0].chunks == original.plane[0].chunks);
    // And the in-memory mod a TEST plays is the same.
    Level tested;
    CHECK(level_mods::merge(original, as_mod(d), level_mods::arena_size(original), tested, &why));
    CHECK(edits_of(tested) == edits_of(d.level));
    // Undone back to the level's own objects, the next save takes the file away.
    d.level.objects = original.objects;
    CHECK(save(d, pack.u8string(), &folder, &why));
    CHECK(!fs::exists(dir / "objects.txt"));
    CHECK(fs::exists(dir / "layout_a.txt"));
}

TEST(LevelEditor, DrawsChunksFromTheTiles) {
    Doc d = sample();
    d.vram.assign(0x10000, 0);
    // Tile 1: its top left pixel colour 5, its top right colour 9.
    d.vram[32 + 0] = 0x50;
    d.vram[32 + 3] = 0x09;
    for (int i = 0; i < 64; ++i) d.cram[size_t(i)] = uint16_t(i * 2);
    // Block 0 of plane A: tile 1 at the top left on palette line 1, the
    // rest tile 0 (empty). Chunk 0: block 0, then block 0 flipped
    // left-right.
    d.level.plane[0].blocks[0] = 0x2001;
    d.level.plane[0].blocks[1] = d.level.plane[0].blocks[2] = d.level.plane[0].blocks[3] = 0;
    d.level.plane[0].chunks[0] = 0x0000;
    d.level.plane[0].chunks[1] = 0x0400;
    std::vector<uint32_t> px(128 * 128);
    render_chunk(d, 0, 0, px.data(), 128);
    CHECK_EQ(px[0], Vdp::cram_to_rgb(uint16_t((16 + 5) * 2)));
    CHECK_EQ(px[7], Vdp::cram_to_rgb(uint16_t((16 + 9) * 2)));
    CHECK_EQ(px[1], 0u);                     // colour 0: nothing drawn
    CHECK_EQ(px[16 + 15], px[0]);            // the flipped block's right edge
    CHECK_EQ(px[16 + 8], px[7]);
    CHECK_EQ(px[128 * 8], 0u);
}

TEST(LevelEditor, OpensOnlyInALevelItCanEdit) {
    auto m = std::make_unique<Machine>();
    auto set16 = [&](uint32_t a, uint16_t v) { m->wram[a] = uint8_t(v >> 8); m->wram[a + 1] = uint8_t(v); };
    set16(0xDFDE, 0x18);  // a level
    set16(0xDFF2, 0);     // BOTANIC BASE
    set16(0xDFF4, 1);
    Where w;
    w.in_game = true;
    CHECK_STR(refusal(*m, w), "");
    Where t = w; t.time_attack = true;
    CHECK(!refusal(*m, t).empty());
    Where v = w; v.vs_race = true;
    CHECK(!refusal(*m, v).empty());
    Where n = w; n.netplay = true;
    CHECK(!refusal(*m, n).empty());
    CHECK(!refusal(*m, Where{}).empty());   // the title
    for (const uint16_t zone : {uint16_t(6), uint16_t(7), uint16_t(9), uint16_t(10)}) {  // INTRODUCTION, WORLD ENTRANCE, bonus, special
        set16(0xDFF2, zone);
        CHECK(!refusal(*m, w).empty());
    }
    set16(0xDFF2, 5);                       // TRAINING
    CHECK_STR(refusal(*m, w), "");
    set16(0xDFDE, 0x0C);                    // not playing a level
    CHECK(!refusal(*m, w).empty());
    // A level the loader did not load here (a fresh machine): not opened.
    set16(0xDFDE, 0x18);
    Doc d;
    std::string why;
    CHECK(!open(*m, d, &why));
    CHECK(!why.empty());
}
