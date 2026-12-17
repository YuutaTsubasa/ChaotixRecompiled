// See cheats.h.
#include "game/cheats.h"
#include "runtime/chaos_forms.h"
#include "runtime/system.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace chaotix::cheats {

const std::vector<Cheat>& builtin() {
    // Only codes whose effect was seen in the game (docs/CHEATS.md); others
    // from the same list did nothing visible and are left to the config.
    static const std::vector<Cheat> kCheats = {
        {"rings", "99 RINGS", "the ring count stays at 99", {{0xE008, 0x00}, {0xE009, 0x63}}},
        // The speed shoes timer is a word in each character's status object
        // (chaos_forms::kStatusShoes); its high byte kept at 1 or more keeps
        // them on. The community's code, FFADFC:01+FFAEBC:01, is where those
        // bytes are in BOTANIC BASE 1, but the objects are elsewhere in other
        // levels: in AMAZING ARENA 1 FFADFC is the partner's own object, and
        // with PARTNER SOLO that byte held the partner away until its size
        // reached 0 and the game divided by it, which stopped it two seconds
        // in (issue #216).
        {"speed", "SPEED SHOES", "both characters keep speed shoes",
         {{chaos_forms::kStatusShoes, 0x01, true, Base::PlayerStatus},
          {chaos_forms::kStatusShoes, 0x01, true, Base::PartnerStatus}}},
        // The Chaos Rings held are the word at $FFE01A (special stages won, 6
        // is all of them); the high byte is left as the game has it.
        {"chaosrings", "ALL CHAOS RINGS", "you hold all six Chaos Rings",
         {{0xE01B, 0x06, true}}},
    };
    return kCheats;
}

bool parse_codes(const std::string& text, std::vector<Write>& out) {
    std::vector<Write> found;
    size_t i = 0;
    auto skip = [&] {
        while (i < text.size() && (std::isspace(uint8_t(text[i])) || text[i] == '+' || text[i] == ',')) ++i;
    };
    auto hex = [&](size_t& digits) {
        uint32_t v = 0;
        digits = 0;
        while (i < text.size() && std::isxdigit(uint8_t(text[i]))) {
            v = v * 16 + uint32_t(std::strtoul(std::string(1, text[i]).c_str(), nullptr, 16));
            ++i;
            ++digits;
        }
        return v;
    };
    skip();
    while (i < text.size()) {
        size_t ad = 0, vd = 0;
        const uint32_t addr = hex(ad);
        if (ad != 6 || (addr >> 16) != 0xFF || i >= text.size() || text[i] != ':') return false;
        ++i;
        const uint32_t value = hex(vd);
        if (vd == 2) {
            found.push_back({uint16_t(addr), uint8_t(value)});
        } else if (vd == 4) {
            found.push_back({uint16_t(addr), uint8_t(value >> 8)});
            found.push_back({uint16_t(addr + 1), uint8_t(value)});
        } else {
            return false;
        }
        skip();
    }
    if (found.empty()) return false;
    out.insert(out.end(), found.begin(), found.end());
    return true;
}

namespace {

bool is_separator(char c) { return std::isspace(uint8_t(c)) || c == '+' || c == ','; }

std::string upper_trimmed(const std::string& text) {
    size_t a = 0, b = text.size();
    while (a < b && std::isspace(uint8_t(text[a]))) ++a;
    while (b > a && std::isspace(uint8_t(text[b - 1]))) --b;
    std::string out = text.substr(a, b - a);
    for (char& c : out) c = char(std::toupper(uint8_t(c)));
    return out;
}

// The parts of an entry: what lies between the separators.
std::vector<std::string> parts_of(const std::string& text) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : text) {
        if (is_separator(c)) {
            if (!cur.empty()) parts.push_back(cur);
            cur.clear();
        } else {
            cur += char(std::toupper(uint8_t(c)));
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

size_t hex_digits(const std::string& s) {
    size_t n = 0;
    while (n < s.size() && std::isxdigit(uint8_t(s[n]))) ++n;
    return n;
}

// "SAXT-DTWA", "SAXTDTWA": the Game Genie's own alphabet, eight letters,
// as the Mega Drive's codes are written.
bool looks_like_game_genie(const std::string& text) {
    static const std::string kAlphabet = "ABCDEFGHJKLMNPRSTVWXYZ0123456789";
    std::string letters;
    for (char c : text) {
        if (c == '-' || std::isspace(uint8_t(c))) continue;
        letters += char(std::toupper(uint8_t(c)));
    }
    if (letters.size() != 8) return false;
    for (char c : letters)
        if (kAlphabet.find(c) == std::string::npos) return false;
    return text.find(':') == std::string::npos;
}

} // namespace

std::string why_not_a_code(const std::string& text) {
    const std::vector<std::string> parts = parts_of(text);
    if (parts.empty()) return "type a code, as FFE009:63";
    if (looks_like_game_genie(text) || (text.find('-') != std::string::npos && text.find(':') == std::string::npos))
        return "a Game Genie code: those patch the ROM's instructions, which the recompiled game does not read";
    for (const std::string& p : parts) {
        const size_t colon = p.find(':');
        if (colon == std::string::npos) return "ADDRESS:VALUE, as FFE009:63";
        const std::string addr = p.substr(0, colon), value = p.substr(colon + 1);
        if (hex_digits(addr) != addr.size() || hex_digits(value) != value.size())
            return "only 0-9 and A-F, as FFE009:63";
        if (addr.size() != 6) return "the address is six hex digits, as FFE009";
        if (addr.compare(0, 2, "FF") != 0) return "only work RAM: addresses FF0000-FFFFFF";
        if (value.size() != 2 && value.size() != 4) return "the value is a byte or a word: 2 or 4 hex digits";
    }
    std::vector<Write> w;
    if (!parse_codes(text, w)) return "not an Action Replay code, as FFE009:63";
    return {};
}

std::string normalize_code(const std::string& text) {
    if (!why_not_a_code(text).empty()) return upper_trimmed(text);
    std::string out;
    for (const std::string& p : parts_of(text)) out += (out.empty() ? "" : "+") + p;
    return out;
}

std::vector<std::string> split_code_list(const std::string& line) {
    std::vector<std::string> out;
    size_t st = 0;
    for (;;) {
        const size_t comma = line.find(',', st);
        const size_t len = comma == std::string::npos ? std::string::npos : comma - st;
        const std::string one = normalize_code(line.substr(st, len));
        if (!one.empty()) out.push_back(one);
        if (comma == std::string::npos) break;
        st = comma + 1;
    }
    return out;
}

void apply(Machine& m, const std::vector<Write>& writes) {
    for (const Write& w : writes) {
        uint16_t addr = w.addr;
        if (w.base != Base::WorkRam) {
            if (!chaos_forms::in_level(m)) continue;
            const uint16_t st = chaos_forms::status_of(m, w.base == Base::PartnerStatus ? 1 : 0);
            if (!st) continue;
            addr = uint16_t(st + w.addr);
        }
        if (w.at_least) m.wram[addr] = std::max(m.wram[addr], w.value);
        else m.wram[addr] = w.value;
    }
}

} // namespace chaotix::cheats
