// ZONE TOUR (issue #160, frontend/zone_tour.h): the route, the slots' file and
// following a stop, with a Machine whose work RAM is written by hand. No ROM.
#include "frontend/zone_tour.h"

#include "frontend/save_transfer.h"
#include "runtime/system.h"
#include "test_framework.h"

#include <filesystem>
#include <fstream>
#include <memory>

using namespace chaotix;
using namespace chaotix::zone_tour;

namespace {

void wr16(Machine& m, uint32_t off, unsigned v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}

// A game at a scene.
struct Game {
    std::unique_ptr<Machine> m = std::make_unique<Machine>();
    Session s;
    Slot slot;
    explicit Game(int stop, int chaos = 0) {
        slot.used = true;
        slot.stop = stop;
        slot.chaos = chaos;
        s.begin(0, slot);
        wr16(*m, 0xE01A, unsigned(chaos));
        wr16(*m, 0xE01C, 0xFFFF);
    }
    Event at(unsigned mode, unsigned zone, unsigned level) {
        wr16(*m, 0xDFDE, mode);
        wr16(*m, 0xDFF2, zone);
        wr16(*m, 0xDFF4, level);
        return s.update(*m);
    }
    // In the stop's level, as the request left it.
    void enter() {
        const Stop& t = kStops[slot.stop];
        m->wram[0xDFFE + t.place] = uint8_t(t.level);
        CHECK(at(0x18, unsigned(t.place), unsigned(t.level)) == Event::None);
        CHECK(s.reached);
    }
};

struct Folder {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "chaotix_zone_tour_test";
    Folder() { std::filesystem::create_directories(dir / "SaveData"); }
    ~Folder() {
        std::error_code ec;
        for (const char* f : {"SaveData/zone_tour.sav", "SaveData/zone_tour.sav.bad", "SaveData"})
            std::filesystem::remove(dir / f, ec);
        std::filesystem::remove(dir, ec);
    }
    std::string path() const { return (dir / "SaveData" / "zone_tour.sav").u8string(); }
};

} // namespace

TEST(zone_tour, the_route_is_the_island_three_levels_of_each_attraction_and_the_battle) {
    CHECK_EQ(kStopCount, 17);
    const int places[] = {6, 0, 0, 0, 1, 1, 1, 4, 4, 4, 2, 2, 2, 3, 3, 3, 7};
    for (int i = 0; i < kStopCount; ++i) {
        CHECK_EQ(kStops[i].place, places[i]);
        CHECK(stage_select::has_level(kStops[i].place, kStops[i].level));
        if (i > 0 && i < 16) {
            CHECK_EQ(kStops[i].level, 3 + (i - 1) % 3);
            CHECK_EQ(kStops[i].act, 1 + (i - 1) % 3);
            CHECK_EQ(kStops[i].acts, 3);
        }
        CHECK(zone_of(i) < kZoneCount);
    }
    CHECK_EQ(zone_of(kFinished), kZoneCount);
    CHECK_STR(stop_label(0), "ISOLATED ISLAND");
    CHECK_STR(stop_label(1), "BOTANIC BASE 1/3");
    CHECK_STR(stop_label(5), "SPEED SLIDER 2/3");
    CHECK_STR(stop_label(12), "AMAZING ARENA 3/3");
    CHECK_STR(stop_label(16), "WORLD ENTRANCE");
    CHECK_STR(stop_label(kFinished), "COMPLETE");
}

TEST(zone_tour, a_zone_starts_at_any_time_of_day_and_a_cleared_level_moves_it_on) {
    Slot s;
    advance(s, 7);  // into BOTANIC BASE: 7 % 4 is NIGHT
    CHECK_EQ(s.stop, 1);
    CHECK_EQ(s.time, 6);
    advance(s, 1);  // its second level: one step on, round to MORNING
    CHECK_EQ(s.stop, 2);
    CHECK_EQ(s.time, 0);
    advance(s, 2);  // its third
    CHECK_EQ(s.stop, 3);
    CHECK_EQ(s.time, 2);
    advance(s, 2);  // into SPEED SLIDER: 2 % 4 is EVENING
    CHECK_EQ(s.stop, 4);
    CHECK_EQ(s.time, 4);
    while (!s.finished()) advance(s, 0);
    CHECK_EQ(s.stop, kFinished);
    advance(s, 0);
    CHECK_EQ(s.stop, kFinished);
}

TEST(zone_tour, the_request_hands_the_game_what_the_slot_keeps) {
    auto m = std::make_unique<Machine>();
    Slot s;
    s.stop = 8;  // MARINA MADNESS 4
    s.player = 4;
    s.combi = 3;
    s.time = 4;
    s.chaos = 2;
    s.score = 0x00012345;
    m->wram[0xDFFE] = 6;
    stage_select::apply(*m, request(s));
    auto rd = [&m](uint32_t off) { return m->wram[off] << 8 | m->wram[off + 1]; };
    CHECK_EQ(rd(0xDFDE), 0x18);
    CHECK_EQ(rd(0xDFF2), 4);
    CHECK_EQ(rd(0xDFF4), 4);
    CHECK_EQ(rd(0xDFF6), 4);
    CHECK_EQ(rd(0xE038), 16);
    CHECK_EQ(rd(0xE03A), 12);
    CHECK_EQ(rd(0xE01A), 2);
    CHECK_EQ(rd(0xE00A), 1);
    CHECK_EQ(rd(0xE00C), 0x2345);
    CHECK_EQ(rd(0xE01C), 0xFFFF);  // NO SAVE
    for (int i = 0; i < 5; ++i) CHECK_EQ(int(m->wram[0xDFFE + i]), i == 4 ? 4 : 1);

    // The island is a new game: Knuckles and Espio, nothing won, the opening.
    s.stop = 0;
    stage_select::apply(*m, request(s));
    CHECK_EQ(rd(0xDFDE), 0x58);
    CHECK_EQ(rd(0xDFE6), 0);
    CHECK_EQ(rd(0xE038), 8);
    CHECK_EQ(rd(0xE03A), 28);
    CHECK_EQ(rd(0xE01A), 0);
    CHECK_EQ(rd(0xE01C), 0xFFFF);
    CHECK_EQ(int(m->wram[0xE05C]), 0xFE);
    s.two_players = true;
    stage_select::apply(*m, request(s));
    CHECK_EQ(int(m->wram[0xE05C]), 0x10);

    // LEVEL SELECT's and TIME ATTACK's requests leave all that alone.
    wr16(*m, 0xE01A, 5);
    m->wram[0xDFFE] = 3;
    stage_select::apply(*m, stage_select::Request{});
    CHECK_EQ(rd(0xE01A), 5);
    CHECK_EQ(int(m->wram[0xDFFE]), 3);
}

TEST(zone_tour, a_level_is_cleared_when_the_game_moves_its_progress_on) {
    Game g(5, 2);  // SPEED SLIDER 4, two Chaos Rings
    g.m->stage_pending = true;
    CHECK(g.at(0x08, 7, 5) == Event::None);
    CHECK(!g.s.reached);
    g.m->stage_pending = false;
    g.enter();
    // The bonus stage loads itself as WORLD ENTRANCE 3: not over.
    CHECK(g.at(0x18, 7, 3) == Event::None);
    CHECK(g.at(0x18, 1, 4) == Event::None);
    CHECK(g.s.running);
    g.m->wram[0xDFFF] = 5;
    wr16(*g.m, 0xE01A, 3);  // a special stage won on the way
    wr16(*g.m, 0xE00C, 700);
    CHECK(g.at(0x18, 7, 0) == Event::Cleared);
    CHECK(!g.s.running);
    CHECK_EQ(g.s.chaos, 3);
    CHECK_EQ(int(g.s.score), 700);
}

TEST(zone_tour, a_level_left_uncleared_comes_again) {
    Game g(5, 2);
    g.enter();
    CHECK(g.at(0x18, 7, 0) == Event::Again);
    CHECK(!g.s.lights_out);
    Game title(5);
    title.enter();
    CHECK(title.at(0x08, 1, 4) == Event::Again);
}

TEST(zone_tour, the_arena_comes_again_while_its_lights_are_out) {
    Game g(11);  // AMAZING ARENA 4: the goal passed, the progress left
    g.enter();
    g.m->wram[0xFDC5] = 0xFF;
    CHECK(g.at(0x18, 7, 0) == Event::Again);
    CHECK(g.s.lights_out);
    // Ten minutes up sets the goal's flag too.
    Game late(11);
    late.enter();
    late.m->wram[0xFDC5] = 0xFF;
    wr16(*late.m, 0xE010, 0xA000);
    late.at(0x18, 2, 4);
    wr16(*late.m, 0xE010, 0);  // the lobby clears it
    CHECK(late.at(0x18, 7, 0) == Event::Again);
    CHECK(!late.s.lights_out);
}

TEST(zone_tour, the_island_is_cleared_at_player_select) {
    Game g(0);
    CHECK(g.at(0x08, 7, 5) == Event::None);
    CHECK(g.at(0x58, 6, 0) == Event::None);
    CHECK(g.s.reached);
    CHECK(g.at(0x58, 6, 3) == Event::None);
    CHECK(g.at(0x48, 6, 3) == Event::Cleared);
    Game quick(0);  // done in under a minute, the game may go to the lobby
    quick.at(0x58, 6, 0);
    CHECK(quick.at(0x18, 7, 0) == Event::Cleared);
    Game late(0);  // its clock ran out: the game goes to its title
    late.at(0x58, 6, 0);
    CHECK(late.at(0x08, 6, 0) == Event::Again);
}

TEST(zone_tour, the_battle_finishes_it_and_the_ending_plays_on) {
    Game lost(16);
    lost.enter();
    CHECK(lost.at(0x18, 7, 0) == Event::Again);
    Game g(16, 6);
    g.enter();
    CHECK(g.at(0x28, 7, 2) == Event::Finished);
    CHECK(g.s.running);
    CHECK(g.at(0x28, 7, 5) == Event::None);
    CHECK(g.at(0x00, 7, 5) == Event::Over);
    CHECK(!g.s.running);
}

TEST(zone_tour, a_save_state_of_another_game_ends_the_session_and_gives_no_rings) {
    Game g(5, 1);
    g.enter();
    CHECK(g.s.still_there(*g.m));
    wr16(*g.m, 0xDFF4, 5);  // another level
    CHECK(!g.s.still_there(*g.m));
    wr16(*g.m, 0xDFF4, 4);
    wr16(*g.m, 0xE01C, 0);  // story mode, DATA 1
    CHECK(!g.s.still_there(*g.m));
    wr16(*g.m, 0xE01C, 0xFFFF);
    // The same level from a tour with all six: the slot keeps its own count.
    wr16(*g.m, 0xE01A, 6);
    g.m->wram[0xDFFF] = 5;
    CHECK(g.at(0x18, 7, 0) == Event::Cleared);
    CHECK_EQ(g.s.chaos, 1);
    // Nor does an ending loaded at the battle finish the tour.
    Game battle(16);
    battle.enter();
    wr16(*battle.m, 0xDFDE, 0x28);
    CHECK(!battle.s.still_there(*battle.m));
}

TEST(zone_tour, the_slots_survive_the_file) {
    Folder tmp;
    File f;
    CHECK(load(tmp.path(), f) == Loaded::Missing);
    Slot& s = f.slots[1];
    s.used = true;
    s.stop = 8;
    s.player = 0;
    s.combi = 6;
    s.no_partner = true;
    s.time = 2;
    s.chaos = 11;
    s.score = 4000000000u;
    CHECK(save(tmp.path(), f));
    File r;
    CHECK(load(tmp.path(), r) == Loaded::Ok);
    CHECK(!r.slots[0].used && !r.slots[2].used);
    CHECK(r.slots[1].used);
    CHECK_EQ(r.slots[1].stop, 8);
    CHECK_EQ(r.slots[1].combi, 6);
    CHECK(r.slots[1].solo());
    CHECK_EQ(r.slots[1].rings(), 6);
    CHECK(r.slots[1].score == 4000000000u);
    CHECK_STR(write_text(r), write_text(f));
    // SAVE DATA's export takes it along.
    std::vector<save_transfer::Entry> entries;
    std::string why;
    CHECK(save_transfer::collect(tmp.dir.u8string() + "/", entries, &why));
    CHECK_EQ(int(entries.size()), 1);
    if (!entries.empty()) CHECK_STR(entries[0].path, "SaveData/zone_tour.sav");
}

TEST(zone_tour, a_damaged_file_keeps_the_slots_that_can_be_read) {
    File f;
    CHECK(read_text("", f) == Loaded::Damaged);
    CHECK(read_text("chaotix-zone-tour 3\nslot 1 1 2 7 0 0 0 0 0\n", f) == Loaded::Damaged);  // a later version
    CHECK(!f.slots[0].used);
    const std::string head = "chaotix-zone-tour 2\r\n";
    CHECK(read_text(head + "slot 1 1 2 7 0 0 0 0 0\r\n", f) == Loaded::Ok);  // copied through Windows
    CHECK(f.slots[0].used);
    CHECK(read_text(head + "slot 1 17 2 7 0 0 0 0 0\r\n", f) == Loaded::Ok);  // finished
    CHECK(f.slots[0].finished());
    for (const char* bad : {"slot 1 18 2 7 0 0 0 0 0", "slot 1 1 8 7 0 0 0 0 0", "slot 1 1 2 -1 0 0 0 0 0",
                            "slot 1 1 2 7 0 0 3 0 0", "slot 1 1 2 7 0 0 0 12 0", "slot 1 1 2 7 2 0 0 0 0",
                            "slot 1 1 2 7 0 0 0 0 -1", "slot 1 1 2 7 0 0 0 0", "slot 1 1 2 7 0 0 0 0 0 9",
                            "slot 4 1 2 7 0 0 0 0 0", "slot 0 1 2 7 0 0 0 0 0", "what", "slot 1 99999999999999 2 7 0 0 0 0 0"}) {
        CHECK(read_text(head + bad + "\nslot 2 3 2 7 0 0 0 0 0\n", f) == Loaded::Damaged);
        CHECK(!f.slots[0].used);
        CHECK(f.slots[1].used);
    }
    // The damaged file is kept beside, for anyone who wants to mend it.
    Folder tmp;
    { std::ofstream(std::filesystem::u8path(tmp.path())) << "junk"; }
    CHECK(load(tmp.path(), f) == Loaded::Damaged);
    CHECK(std::filesystem::exists(std::filesystem::u8path(tmp.path() + ".bad")));
}

TEST(zone_tour, a_slot_of_the_two_level_tour_goes_on_where_it_was) {
    // 0.16.x: the island, levels 4 and 5 of each attraction, the battle; 12
    // was finished. The same level next on the new route.
    const int want[] = {0, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 16, 17};
    for (int old = 0; old <= kOldStopCount; ++old) {
        CHECK_EQ(stop_from_v1(old), want[old]);
        if (old > 0 && old < kOldStopCount - 1) CHECK_EQ(kStops[stop_from_v1(old)].level, old % 2 ? 4 : 5);
    }
    // Read from a file of the first format: a slot that had cleared
    // BOTANIC BASE 4 goes on at BOTANIC BASE 5, the rest as it was.
    File f;
    CHECK(read_text("chaotix-zone-tour 1\n# slot N STOP PLAYER PARTNER ALONE TWO-PLAYERS TIME CHAOS SCORE\n"
                    "slot 1 2 4 3 0 0 6 2 1500\nslot 2 12 0 6 1 0 2 11 7\nslot 3 11 2 7 0 1 0 6 0\n",
                    f) == Loaded::Ok);
    CHECK_EQ(f.slots[0].stop, 3);
    CHECK_STR(stop_label(f.slots[0].stop), "BOTANIC BASE 3/3");
    CHECK_EQ(f.slots[0].player, 4);
    CHECK_EQ(f.slots[0].combi, 3);
    CHECK_EQ(f.slots[0].time, 6);
    CHECK_EQ(f.slots[0].chaos, 2);
    CHECK(f.slots[0].score == 1500u);
    CHECK(f.slots[1].finished());
    CHECK(f.slots[1].solo());
    CHECK_EQ(f.slots[2].stop, 16);
    CHECK(f.slots[2].two_players);
    // A first-format stop past its end is a damaged line, not a later stop.
    CHECK(read_text("chaotix-zone-tour 1\nslot 1 13 2 7 0 0 0 0 0\n", f) == Loaded::Damaged);
    CHECK(!f.slots[0].used);
    // And it is written back in the new format.
    CHECK(read_text("chaotix-zone-tour 1\nslot 1 2 4 3 0 0 6 2 1500\n", f) == Loaded::Ok);
    CHECK_STR(write_text(f), "chaotix-zone-tour 2\n# slot N STOP PLAYER PARTNER ALONE TWO-PLAYERS TIME CHAOS SCORE\n"
                             "slot 1 3 4 3 0 0 6 2 1500\n");
}
