// See stage_select.h for where each address and table came from.
#include "runtime/stage_select.h"
#include "runtime/rom.h"
#include "runtime/system.h"

#include <cstdio>

namespace chaotix::stage_select {

namespace {

// 68K work RAM is $FF0000-$FFFFFF, so the low word of the address indexes it.
void wr16(Machine& m, uint32_t off, uint16_t v) {
    m.wram[off] = uint8_t(v >> 8);
    m.wram[off + 1] = uint8_t(v);
}
uint16_t rd16(const Machine& m, uint32_t off) {
    return uint16_t(m.wram[off] << 8 | m.wram[off + 1]);
}

enum : uint32_t {
    kPlaceVar = 0xFBC0,    // the stage select's own PLACE
    kZone = 0xDFF2,        // what the level engine reads
    kLevel = 0xDFF4,
    kAtTime = 0xDFF6,
    kPlayer = 0xE038,
    kCombi = 0xE03A,
    kPlayers = 0xE04C,
    kPadOffset = 0xE05C,
    kMode = 0xDFDE,
    kSceneFlag = 0xDFE6,   // $8F72C8 sets this to -1 before starting
    kSceneStep = 0xDFE0,
    kRings = 0xE008,
    kSpecialLevel = 0xE01A,
    kSpecialPlayer = 0xE048,
    kSaveSlot = 0xE01C,    // DATA slot the level end saves to; -1 is NO SAVE
    kProgress = 0xDFFE,    // one byte per attraction: the level it is up to
    kScore = 0xE00A,       // long
    kClock = 0xE010,
    kPlayTime = 0xE016,    // long
    kTraining = 0xFCC0,    // byte: DATA LOAD is for TRAINING ($8BE5E2 clears it)
    kIntroScene = 0xFDE2,  // which scene of INTRODUCTION mode 0x58 starts
};

constexpr uint16_t kModeLevel = 0x18;
constexpr uint16_t kModeSpecial = 0x20;
constexpr uint16_t kModeUnused = 0x28;
constexpr uint16_t kModeBonus = 0x50;
constexpr uint16_t kModeIntro = 0x58;

void wr32(Machine& m, uint32_t off, uint32_t v) {
    wr16(m, off, uint16_t(v >> 16));
    wr16(m, off + 2, uint16_t(v));
}

// Every attraction's progress as a new game has it.
void fresh_progress(Machine& m) {
    for (uint32_t i = 0; i < 5; ++i) m.wram[kProgress + i] = 1;
}

// $8BEF6C transcribed (START on an empty slot, or on NO SAVE, in DATA LOAD),
// less the sound it plays. $8BE6F8 clears the scene number when DATA LOAD
// opens, and the title screen the scene flag, which the stage select sets.
void new_game(Machine& m, bool two_players) {
    wr16(m, kSaveSlot, 0xFFFF);
    wr16(m, kSceneFlag, 0);
    wr16(m, kSceneStep, 0);
    wr16(m, kIntroScene, 0);
    m.wram[kTraining] = 0;
    fresh_progress(m);
    wr32(m, kScore, 0);
    wr16(m, kSpecialLevel, 0);
    wr16(m, kAtTime, 0);
    wr32(m, kPlayTime, 0);
    wr16(m, kRings, 0);
    wr16(m, kClock, 0);
    wr16(m, kPlayer, uint16_t(kKnuckles << 2));
    wr16(m, kCombi, uint16_t(kEspio << 2));
    m.wram[kPlayers] = 0;
    m.wram[kPadOffset] = two_players ? 0x10 : 0xFE;
    wr16(m, kMode, kModeIntro);
}

} // namespace

std::string format_time(int frames) {
    frames -= kHudLag;
    if (frames < 0) frames = 0;
    const int cs = frames * 100 / 60;
    char out[32];
    std::snprintf(out, sizeof out, "%d'%02d\"%02d", cs / 6000, (cs / 100) % 60, cs % 100);
    return out;
}

std::vector<std::string> character_names(const Rom& rom) {
    constexpr uint32_t kTable = 0x077254;  // $8F7254
    constexpr size_t kLongest = 30;
    std::vector<std::string> names;
    for (int id = 0; id < kCharacterCount; ++id) {
        std::string name;
        bool ok = false;
        const uint32_t at = kTable + 2 * uint32_t(id);
        if (at + 2 <= rom.file_size) {
            // The offset is signed and counted from the word itself.
            const uint32_t text = uint32_t(int32_t(at) + int16_t(rom.read16(at)));
            for (uint32_t p = text; p < rom.file_size && name.size() <= kLongest; ++p) {
                const uint8_t ch = rom.data[p];
                if (!ch) { ok = true; break; }
                if (ch < 0x20 || ch > 0x7E) break;
                name.push_back(char(ch));
            }
        }
        while (!name.empty() && name.back() == ' ') name.pop_back();
        names.push_back(ok && name.size() <= kLongest ? name : std::string(kCharacters[id]));
    }
    return names;
}

std::vector<std::string> place_names(const Rom& rom) {
    constexpr uint32_t kTable = 0x07739E;  // $8F739E
    constexpr uint32_t kStride = 0x15;
    std::vector<std::string> names;
    for (int id = 0; id < kPlaceCount; ++id) {
        std::string name;
        bool ok = false;
        const uint32_t at = kTable + kStride * uint32_t(id);
        for (uint32_t p = at; p < rom.file_size && p < at + kStride; ++p) {
            const uint8_t ch = rom.data[p];
            if (!ch) { ok = true; break; }
            if (ch < 0x20 || ch > 0x7E) break;
            name.push_back(char(ch));
        }
        while (!name.empty() && name.back() == ' ') name.pop_back();
        names.push_back(ok && !name.empty() ? name : std::string(kPlaces[id].name));
    }
    return names;
}

bool is_placeholder_name(const std::string& name) {
    return name.find_first_not_of('*') == std::string::npos;
}

bool has_level(int place, int level) {
    if (place < 0 || place >= kPlaceCount || level < 0 || level > 7) return false;
    return (kPlaces[place].levels >> level) & 1;
}

int first_level(int place) {
    for (int l = 0; l <= 7; ++l)
        if (has_level(place, l)) return l;
    return 0;
}

bool valid(const Request& r) {
    if (!has_level(int(r.place), int(r.level))) return false;
    if (r.attime > 6 || (r.attime & 1)) return false;
    if (r.player >= kCharacterCount || r.combi >= kCharacterCount) return false;
    return true;
}

void apply(Machine& m, const Request& r) {
    if (r.new_game) {
        new_game(m, r.two_players);
        return;
    }
    // The stage select's own set-up ($8F6FD8) makes the run NO SAVE before
    // anything is chosen. Skipping it left the slot at the 0 the title
    // screen has, which is DATA 1: the end of every level reached this way
    // saved the run over DATA 1 ($890FD2), and once BACK TO TITLE kept the
    // save that reached the disk.
    wr16(m, kSaveSlot, 0xFFFF);
    wr16(m, kPlaceVar, r.place);
    wr16(m, kLevel, r.level);
    wr16(m, kAtTime, r.attime);
    wr16(m, kPlayer, r.player);
    wr16(m, kCombi, r.combi);
    m.wram[kPlayers] = r.two_players ? 1 : 0;

    // From here on this is $8F72C8 transcribed.
    wr16(m, kSceneFlag, 0xFFFF);
    // $8F7352: both character numbers become table offsets (four bytes each).
    wr16(m, kPlayer, uint16_t(rd16(m, kPlayer) << 2));
    wr16(m, kCombi, uint16_t(rd16(m, kCombi) << 2));
    // The PLAYERS setting picks where a player reads its controller from:
    // -2 (one player, both on pad 1) or +0x10 (the partner on pad 2).
    m.wram[kPlayers] = 0;
    m.wram[kPadOffset] = r.two_players ? 0x10 : 0xFE;
    // Places 8-10 start in game modes of their own and leave the zone alone.
    if (r.place == 8) {  // NOT USED
        wr16(m, kSpecialLevel, 0);
        wr16(m, kSceneStep, 0);
        wr16(m, kMode, kModeUnused);
        return;
    }
    if (r.place >= 9) {  // BONUS STAGE, SPECIAL STAGE
        wr16(m, kSpecialPlayer, rd16(m, kPlayer));
        if (r.place == 10) wr16(m, kSpecialLevel, rd16(m, kLevel));
        wr16(m, kRings, 200);
        wr16(m, kMode, r.place == 10 ? kModeSpecial : kModeBonus);
        return;
    }
    // The place is the zone the level engine loads.
    wr16(m, kZone, r.place);
    // One special case in the game's own code: WORLD ENTRANCE level 1 is the
    // hub after the five attractions are open, so it seeds the progress words
    // and starts at level 0 instead.
    if (r.place == 7 && r.level == 1) {
        wr16(m, 0xDFFE, 0x0606);
        wr16(m, 0xE000, 0x0606);
        wr16(m, 0xE002, 0x0600);
        wr16(m, kLevel, 0);
    }
    if (r.story) {
        fresh_progress(m);
        if (r.place < 5) m.wram[kProgress + r.place] = uint8_t(r.level);
        wr16(m, kSpecialLevel, r.chaos);
        wr32(m, kScore, r.score);
    }
    wr16(m, kMode, kModeLevel);
}

} // namespace chaotix::stage_select
