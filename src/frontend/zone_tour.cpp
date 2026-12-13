// See zone_tour.h.
#include "frontend/zone_tour.h"
#include "runtime/system.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace chaotix::zone_tour {

namespace {

unsigned rd16(const Machine& m, uint32_t off) { return unsigned(m.wram[off] << 8 | m.wram[off + 1]); }
uint32_t rd32(const Machine& m, uint32_t off) { return uint32_t(rd16(m, off)) << 16 | rd16(m, off + 2); }

constexpr uint32_t kMode = 0xDFDE, kZone = 0xDFF2, kLevel = 0xDFF4, kProgress = 0xDFFE, kScore = 0xE00A,
                   kClock = 0xE010, kWins = 0xE01A, kSaveSlot = 0xE01C;
constexpr unsigned kModeLevel = 0x18, kModeSpecial = 0x20, kModeEnding = 0x28, kModePlayerSelect = 0x48,
                   kModeBonus = 0x50, kModeIntro = 0x58;

constexpr char kHeader[] = "chaotix-zone-tour 2";
constexpr char kHeaderV1[] = "chaotix-zone-tour 1";

} // namespace

const char* zone_name(int place) {
    if (place == kIsland) return "ISOLATED ISLAND";  // the stage select says INTRODUCTION
    return place >= 0 && place < stage_select::kPlaceCount ? stage_select::kPlaces[place].name : "";
}

int zone_of(int stop) {
    if (stop < 0 || stop >= kStopCount) return kZoneCount;
    for (int i = 0; i < kZoneCount; ++i)
        if (kZones[i] == kStops[stop].place) return i;
    return kZoneCount;
}

std::string stop_label(int stop) {
    if (stop < 0 || stop >= kStopCount) return "COMPLETE";
    const Stop& s = kStops[stop];
    std::string out = zone_name(s.place);
    if (s.acts > 1) out += " " + std::to_string(s.act) + "/" + std::to_string(s.acts);
    return out;
}

bool valid(const Slot& s) {
    auto character = [](int c) {
        return c >= 0 && c < stage_select::kCharacterCount;
    };
    return s.stop >= 0 && s.stop <= kFinished && character(s.player) && character(s.combi) && s.time >= 0 &&
           s.time <= 6 && !(s.time & 1) && s.chaos >= 0 && s.chaos <= kMostWins;
}

int stop_from_v1(int old_stop) {
    if (old_stop <= 0) return 0;                       // the island
    if (old_stop >= kOldStopCount) return kFinished;   // finished
    if (old_stop == kOldStopCount - 1) return kFinished - 1;  // the final battle
    // Old 1 + 2k + j (j = 0 for level 4, 1 for level 5) of the k-th
    // attraction is new 1 + 3k + 1 + j.
    const int k = (old_stop - 1) / 2, j = (old_stop - 1) % 2;
    return 1 + 3 * k + 1 + j;
}

std::string write_text(const File& f) {
    std::ostringstream out;
    out << kHeader << "\n# slot N STOP PLAYER PARTNER ALONE TWO-PLAYERS TIME CHAOS SCORE\n";
    for (int i = 0; i < kSlotCount; ++i) {
        const Slot& s = f.slots[i];
        if (!s.used) continue;
        out << "slot " << i + 1 << ' ' << s.stop << ' ' << s.player << ' ' << s.combi << ' ' << int(s.no_partner)
            << ' ' << int(s.two_players) << ' ' << s.time << ' ' << s.chaos << ' ' << s.score << '\n';
    }
    return out.str();
}

Loaded read_text(const std::string& text, File& f) {
    f = File{};
    std::istringstream in(text);
    std::string line;
    auto next = [&] {
        if (!std::getline(in, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    if (!next()) return Loaded::Damaged;
    const bool v1 = line == kHeaderV1;
    if (!v1 && line != kHeader) return Loaded::Damaged;
    Loaded result = Loaded::Ok;
    while (next()) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        std::string word, more;
        int n = 0, none = 0, two = 0;
        long long score = 0;
        Slot s;
        const bool read = bool(words >> word >> n >> s.stop >> s.player >> s.combi >> none >> two >> s.time >>
                               s.chaos >> score) && !(words >> more);
        s.used = true;
        s.no_partner = none == 1;
        s.two_players = two == 1;
        s.score = uint32_t(score);
        if (v1) s.stop = s.stop >= 0 && s.stop <= kOldStopCount ? stop_from_v1(s.stop) : -1;
        if (!read || word != "slot" || n < 1 || n > kSlotCount || f.slots[n - 1].used || none < 0 || none > 1 ||
            two < 0 || two > 1 || score < 0 || score > 0xFFFFFFFFll || !valid(s)) {
            result = Loaded::Damaged;
            continue;
        }
        f.slots[n - 1] = s;
    }
    return result;
}

std::string file_path(const std::string& save_dir) { return save_dir + "zone_tour.sav"; }

Loaded load(const std::string& path, File& f) {
    f = File{};
    const std::filesystem::path p = std::filesystem::u8path(path);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return Loaded::Missing;
    std::string text;
    {
        std::ifstream in(p, std::ios::binary);
        std::ostringstream all;
        all << in.rdbuf();
        text = all.str();
    }
    const Loaded result = read_text(text, f);
    if (result == Loaded::Damaged)
        std::filesystem::copy_file(p, std::filesystem::u8path(path + ".bad"),
                                   std::filesystem::copy_options::overwrite_existing, ec);
    return result;
}

bool save(const std::string& path, const File& f) {
    const std::filesystem::path p = std::filesystem::u8path(path), tmp = std::filesystem::u8path(path + ".tmp");
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << write_text(f);
        out.close();
        if (!out) return false;
    }
    std::filesystem::rename(tmp, p, ec);
    return !ec;
}

stage_select::Request request(const Slot& s) {
    stage_select::Request r;
    const Stop& at = kStops[s.stop < 0 || s.stop >= kStopCount ? 0 : s.stop];
    r.place = uint16_t(at.place);
    r.level = uint16_t(at.level);
    r.two_players = s.two_players;
    if (at.place == kIsland) {
        // The island is the story's own: Knuckles finds Espio there.
        r.new_game = true;
        return r;
    }
    // The final battle has one time of day ($8BBA1E clears it).
    r.attime = uint16_t(at.place == kWorldEntrance ? 0 : s.time);
    r.player = uint16_t(s.player);
    r.combi = uint16_t(s.combi);
    r.story = true;
    r.chaos = uint16_t(s.chaos);
    r.score = s.score;
    return r;
}

void advance(Slot& s, uint32_t random) {
    if (s.finished()) return;
    const int zone = zone_of(s.stop);
    ++s.stop;
    if (zone_of(s.stop) == zone) s.time = (s.time + 2) & 6;
    else s.time = int(random % uint32_t(stage_select::kTimeCount)) * 2;
}

void Session::begin(int slot_index, const Slot& s) {
    *this = Session{};
    if (s.finished()) return;
    running = true;
    slot = slot_index;
    stop = kStops[s.stop < 0 ? 0 : s.stop];
    solo = s.solo();
    // The island starts the story: nothing won yet, whatever the slot says.
    chaos = stop.place == kIsland ? 0 : s.chaos;
    score = stop.place == kIsland ? 0 : s.score;
}

// A level has one special stage at most, so the count is the one it started
// with or the next. Anything else came from somewhere else (a save state of
// another tour), and does not go into the slot.
void Session::note_winnings(const Machine& m) {
    const int now = int(rd16(m, kWins));
    if (now == chaos + 1 && now <= kMostWins) chaos = now;
    score = rd32(m, kScore);
}

Event Session::update(const Machine& m) {
    // Taken at the game's mode dispatcher; until then it is on its title.
    if (!running || m.stage_pending) return Event::None;
    const unsigned mode = rd16(m, kMode), zone = rd16(m, kZone), level = rd16(m, kLevel);
    const bool island = stop.place == kIsland, battle = stop.place == kWorldEntrance;
    if (!reached) {
        reached = island ? mode == kModeIntro
                         : mode == kModeLevel && zone == unsigned(stop.place) && level == unsigned(stop.level);
        return Event::None;
    }
    if (ending) {
        if (mode == kModeEnding) return Event::None;
        running = false;
        return Event::Over;
    }
    if (battle && mode == kModeEnding) {
        note_winnings(m);
        ending = true;
        return Event::Finished;
    }
    // The end of the island goes on to PLAYER SELECT ($890FF0).
    if (island && mode == kModePlayerSelect) {
        note_winnings(m);
        running = false;
        return Event::Cleared;
    }
    // The bonus stage loads itself as WORLD ENTRANCE 3 for a moment, so it is
    // the lobby's own level 0 that says a level is over.
    const bool lobby = mode == kModeLevel && zone == unsigned(stage_select::kLobbyPlace) && level == 0;
    const bool playing = mode == kModeLevel || mode == kModeSpecial || mode == kModeBonus || mode == kModeIntro;
    if (playing && !lobby) {
        clock = rd16(m, kClock);
        return Event::None;
    }
    running = false;
    if (!lobby) return Event::Again;  // the title screen: the island's clock ran out
    note_winnings(m);
    // The island too can end in the lobby: finished in under a minute, it
    // leaves the choice between the two to a register nobody set ($890F5C).
    // Its clock running out goes to the title ($8AB768), so this is the goal.
    if (island) return Event::Cleared;
    if (!battle && m.wram[kProgress + uint32_t(stop.place)] == stop.level + 1) return Event::Cleared;
    // The goal was passed ($890882 sets FFFDC5, which the lobby clears some
    // frames later) and the progress stayed: the arena's lights. The clock
    // running out sets the flag too ($8AB042), with the clock at ten minutes.
    lights_out = stop.place == kArena && m.wram[stage_select::kReachedGoal] != 0 && clock < 0xA000;
    return Event::Again;
}

bool Session::still_there(const Machine& m) const {
    if (rd16(m, kSaveSlot) != 0xFFFF) return false;
    const unsigned mode = rd16(m, kMode), zone = rd16(m, kZone), level = rd16(m, kLevel);
    if (ending) return mode == kModeEnding;
    if (stop.place == kIsland) return (mode == kModeIntro || mode == kModeLevel) && zone == unsigned(kIsland);
    return mode == kModeLevel && zone == unsigned(stop.place) && level == unsigned(stop.level);
}

} // namespace chaotix::zone_tour
