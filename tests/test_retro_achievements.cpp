// RetroAchievements (issue #167, frontend/retro_achievements.h): the 32X
// memory as RA's sets read it, the game's hash, and a whole session against
// a pretend server speaking rcheevos' own request and answer formats (as
// rcheevos' tests do), since nothing here may log in to the real one.
#include "test_framework.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "frontend/retro_achievements.h"
#include "game/cheats.h"
#include "game/recomp_dispatch.h"
#include "runtime/rom.h"
#include "runtime/system.h"

#if CHAOTIX_HAVE_RCHEEVOS
#include <rc_consoles.h>
#endif

using namespace chaotix;

namespace {

uint32_t ra_read(const Machine& m, uint32_t a, uint32_t n, uint8_t* out) { return retro::read_memory(m, a, out, n); }

}  // namespace

TEST(retro, work_ram_is_seen_in_picodrives_byte_order) {
    auto m = std::make_unique<Machine>();
    // The 68K's word $FFE008 = $1234: big-endian in the machine.
    m->wram[0xE008] = 0x12;
    m->wram[0xE009] = 0x34;
    uint8_t b[4] = {};
    CHECK_EQ(ra_read(*m, 0xE008, 1, b), 1u);
    CHECK_EQ(b[0], 0x34);  // RA $E008 is the 68K's $FFE009
    CHECK_EQ(ra_read(*m, 0xE009, 1, b), 1u);
    CHECK_EQ(b[0], 0x12);
    // An RA "16-bit" read (little-endian) at $E008 is the 68K's word.
    CHECK_EQ(ra_read(*m, 0xE008, 2, b), 2u);
    CHECK_EQ(uint32_t(b[0] | b[1] << 8), 0x1234u);
    // The last byte of work RAM, and the first of SDRAM after it.
    m->wram[0xFFFE] = 0xAA;
    m->sdram[0x0001] = 0xBB;
    CHECK_EQ(ra_read(*m, 0xFFFF, 2, b), 2u);
    CHECK_EQ(b[0], 0xAA);
    CHECK_EQ(b[1], 0xBB);
}

TEST(retro, sdram_and_cartridge_ram_follow_the_32x_map) {
    auto m = std::make_unique<Machine>();
    m->sdram[0x3FFFE] = 0x56;
    m->sdram[0x3FFFF] = 0x78;
    uint8_t b[4] = {};
    // SDRAM's last word, $0603FFFE on the SH-2s, is RA $04FFFE.
    CHECK_EQ(ra_read(*m, 0x4FFFE, 2, b), 2u);
    CHECK_EQ(uint32_t(b[0] | b[1] << 8), 0x5678u);
    // Cartridge RAM: the game's SRAM bytes at the odd addresses of
    // $200000-$2003FF, zeros between, nothing past it.
    m->sram[0] = 0x11;
    m->sram[3] = 0x77;
    m->sram[0x1FF] = 0x99;
    CHECK_EQ(ra_read(*m, 0x50000, 2, b), 2u);
    CHECK_EQ(b[0], 0x00);
    CHECK_EQ(b[1], 0x11);
    CHECK_EQ(ra_read(*m, 0x50007, 1, b), 1u);
    CHECK_EQ(b[0], 0x77);
    CHECK_EQ(ra_read(*m, 0x503FF, 1, b), 1u);
    CHECK_EQ(b[0], 0x99);
    CHECK_EQ(ra_read(*m, 0x503FE, 4, b), 2u);  // stops where the block ends
    CHECK_EQ(ra_read(*m, 0x50400, 1, b), 0u);
    CHECK_EQ(ra_read(*m, 0x5FFFF, 1, b), 0u);
    CHECK_EQ(ra_read(*m, 0x60000, 1, b), 0u);
    CHECK_EQ(ra_read(*m, 0xFFFFFFFF, 1, b), 0u);
}

#if CHAOTIX_HAVE_RCHEEVOS
TEST(retro, the_map_is_rcheevos_32x_map) {
    // The address space RA's sets are written in, as rcheevos defines it.
    const rc_memory_regions_t* r = rc_console_memory_regions(RC_CONSOLE_SEGA_32X);
    CHECK(r != nullptr);
    if (!r) return;
    CHECK_EQ(r->num_regions, 3u);
    CHECK_EQ(r->region[0].start_address, 0u);
    CHECK_EQ(r->region[0].end_address + 1, retro::kWorkRamEnd);
    CHECK_EQ(r->region[0].real_address, 0xFF0000u);
    CHECK_EQ(r->region[1].end_address + 1, retro::kSdramEnd);
    CHECK_EQ(r->region[1].real_address, 0x06000000u);
    CHECK_EQ(r->region[2].end_address + 1, retro::kCartRamEnd);
    CHECK_EQ(retro::kConsole32X, uint32_t(RC_CONSOLE_SEGA_32X));
}

TEST(retro, the_32x_hash_is_the_files_md5) {
    const std::string abc = "abc";
    CHECK_STR(retro::hash_bytes(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()),
              std::string("900150983cd24fb0d6963f7d28e17f72"));
    CHECK_STR(retro::hash_bytes(nullptr, 0), std::string(""));
}
#endif

TEST(retro, the_user_agent_names_the_program_and_nothing_else) {
    const std::string ua = retro::user_agent("0.16.0");
    CHECK(ua.rfind("ChaotixRecompiled/0.16.0 (", 0) == 0);
    const size_t close = ua.find(')');
    CHECK(close != std::string::npos);
#if CHAOTIX_HAVE_RCHEEVOS
    CHECK(ua.find(") rcheevos/") == close);
#endif
}

TEST(retro, what_pauses_it) {
    retro::Situation s;
    CHECK_STR(retro::pause_reason(s), std::string(""));
    s.cheats = true;
    CHECK_STR(retro::pause_reason(s), std::string("CHEATS ON"));
    s = {};
    s.tether = true;
    CHECK(!retro::pause_reason(s).empty());
    s = {};
    s.chaos_forms = true;
    CHECK(!retro::pause_reason(s).empty());
    s = {};
    s.lobby_shortcuts = true;
    CHECK(!retro::pause_reason(s).empty());
    s = {};
    s.rom_changed = true;
    CHECK(!retro::pause_reason(s).empty());
    s = {};
    s.level_select = true;
    CHECK_STR(retro::pause_reason(s), std::string("LEVEL SELECT"));
    s = {};
    s.time_attack = true;
    CHECK_STR(retro::pause_reason(s), std::string("TIME ATTACK"));
    s = {};
    s.zone_tour = true;
    CHECK(!retro::pause_reason(s).empty());
    s = {};
    s.netplay = true;
    CHECK(!retro::pause_reason(s).empty());
    // VS RACE (issue #203): two games racing, neither the player's own play.
    s = {};
    s.vs_race = true;
    CHECK_STR(retro::pause_reason(s), std::string("VS RACE"));
    // A level a level mod changed (issue #229).
    s = {};
    s.level_mod = true;
    CHECK_STR(retro::pause_reason(s), std::string("LEVEL MODS ON"));
}

#if CHAOTIX_HAVE_RCHEEVOS
namespace {

// Plays RetroAchievements' server: keeps what the client sent, and answers
// it when told, as the network would on another thread.
struct FakeServer {
    struct Sent {
        uint64_t id;
        retro::Request request;
    };
    std::vector<Sent> sent;
    retro::Client* client = nullptr;

    retro::Client::Send sender() {
        return [this](uint64_t id, const retro::Request& r) { sent.push_back({id, r}); };
    }
    // The last request whose body has `what` in it.
    const Sent* find(const std::string& what) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it)
            if (it->request.post_data.find(what) != std::string::npos) return &*it;
        return nullptr;
    }
    bool answer(const std::string& what, const std::string& json, int status = 200) {
        const Sent* s = find(what);
        if (!s) return false;
        retro::Response r;
        r.status = status;
        r.body = json;
        client->respond(s->id, r);
        client->pump();
        return true;
    }
};

const char kHash[] = "47b1095e68b053125cd2cd5b1ac4eb50";

// A set of the 32X kind: one achievement when RA's byte $0001 (the 68K's
// $FF0000) is 3, and one reading SDRAM's first word.
const char kSet[] =
    "{\"Success\":true,\"GameId\":10023,\"Title\":\"Knuckles' Chaotix\",\"ConsoleId\":10,"
    "\"ImageIconUrl\":\"http://server/Images/000001.png\",\"RichPresenceGameId\":10023,\"RichPresencePatch\":\"\","
    "\"Sets\":[{\"AchievementSetId\":1,\"GameId\":10023,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"http://server/Images/000001.png\",\"Achievements\":["
    "{\"ID\":5501,\"Title\":\"Ring Test\",\"Description\":\"Byte one is three\",\"Flags\":3,\"Points\":5,"
    "\"MemAddr\":\"0xH0001=3\",\"Author\":\"Test\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":5502,\"Title\":\"SDRAM Test\",\"Description\":\"SDRAM word\",\"Flags\":3,\"Points\":10,"
    "\"MemAddr\":\"0x 10000=4660\",\"Author\":\"Test\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":5503,\"Title\":\"Off The Map\",\"Description\":\"Reads past the cartridge RAM\",\"Flags\":3,"
    "\"Points\":1,\"MemAddr\":\"0xH50500=1\",\"Author\":\"Test\",\"BadgeName\":\"00003\",\"Created\":1,"
    "\"Modified\":1}],\"Leaderboards\":[]}]}";

bool has_notice(const std::vector<retro::Notice>& n, retro::Notice::Kind k) {
    return std::any_of(n.begin(), n.end(), [&](const retro::Notice& x) { return x.kind == k; });
}

}  // namespace

TEST(retro, a_session_logs_in_loads_the_set_and_unlocks_in_casual_mode) {
    auto m = std::make_unique<Machine>();
    FakeServer server;
    retro::Client client(server.sender(), retro::user_agent("0.16.0"));
    server.client = &client;
    client.attach(m.get());
    client.set_game(kHash);
    CHECK_STR(client.status(), std::string("NOT LOGGED IN"));
    CHECK(server.sent.empty());  // nothing asked before a login

    client.login_password("User", "Pa$$word");
    CHECK_STR(client.status(), std::string("LOGGING IN"));
    const FakeServer::Sent* login = server.find("r=login2");
    CHECK(login != nullptr);
    if (!login) return;
    // The password goes in the POST body, never in the address.
    CHECK(login->request.post_data.find("p=Pa%24%24word") != std::string::npos);
    CHECK(login->request.url.find("Pa") == std::string::npos);
    CHECK(login->request.url.rfind("https://", 0) == 0);
    CHECK(server.answer("r=login2",
                        "{\"Success\":true,\"User\":\"User\",\"Token\":\"ApiToken\",\"Score\":0,"
                        "\"SoftcoreScore\":15,\"Messages\":0}"));
    CHECK(client.logged_in());
    std::string user, token;
    CHECK(client.take_credentials(&user, &token));
    CHECK_STR(user, std::string("User"));
    CHECK_STR(token, std::string("ApiToken"));
    CHECK(!client.take_credentials(&user, &token));  // once
    CHECK(has_notice(client.take_notices(), retro::Notice::Kind::Login));

    // Logged in, the set is asked for by the ROM's hash, then the session
    // is started -- in casual mode (h=0).
    const FakeServer::Sent* sets = server.find("r=achievementsets");
    CHECK(sets != nullptr);
    if (sets) CHECK(sets->request.post_data.find(std::string("m=") + kHash) != std::string::npos);
    CHECK(server.answer("r=achievementsets", kSet));
    const FakeServer::Sent* session = server.find("r=startsession");
    CHECK(session != nullptr);
    if (session) CHECK(session->request.post_data.find("&h=0&") != std::string::npos);
    CHECK(server.answer("r=startsession", "{\"Success\":true}"));
    client.frame("");  // the set may go live at the first frame
    CHECK(client.game_loaded());
    CHECK_EQ(client.achievement_count(), 3);
    // The one reading past PicoDrive's cartridge RAM cannot be used.
    CHECK_EQ(client.unsupported_count(), 1);
    CHECK(has_notice(client.take_notices(), retro::Notice::Kind::Game));
    CHECK_STR(client.status(), std::string("0/3 UNLOCKED"));

    // An achievement waits to see its condition false before it can fire.
    for (int i = 0; i < 3; ++i) client.frame("");
    // Paused (a cheat on): what happens meanwhile does not count...
    m->wram[0x0000] = 3;  // RA $0001
    for (int i = 0; i < 5; ++i) client.frame("CHEATS ON");
    CHECK_STR(client.status(), std::string("PAUSED: CHEATS ON"));
    CHECK(server.find("r=awardachievement") == nullptr);
    CHECK(!has_notice(client.take_notices(), retro::Notice::Kind::Unlock));
    // ...nor when it ends with the condition still holding: progress starts
    // again, and the condition has to become true in the game itself.
    for (int i = 0; i < 5; ++i) client.frame("");
    CHECK(server.find("r=awardachievement") == nullptr);
    m->wram[0x0000] = 0;
    for (int i = 0; i < 2; ++i) client.frame("");
    m->wram[0x0000] = 3;
    client.frame("");
    const FakeServer::Sent* award = server.find("r=awardachievement");
    CHECK(award != nullptr);
    if (award) {
        CHECK(award->request.post_data.find("a=5501") != std::string::npos);
        CHECK(award->request.post_data.find("&h=0") != std::string::npos);  // casual
    }
    const auto notices = client.take_notices();
    CHECK(has_notice(notices, retro::Notice::Kind::Unlock));
    for (const auto& n : notices)
        if (n.kind == retro::Notice::Kind::Unlock) {
            CHECK_STR(n.title, std::string("Ring Test"));
            CHECK_EQ(n.points, 5);
        }
    CHECK(server.answer("r=awardachievement",
                        "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":20,\"AchievementID\":5501,"
                        "\"AchievementsRemaining\":1}"));

    // SDRAM: RA's 16-bit read at $010000 is the SH-2s' word at $06000000.
    m->sdram[0] = 0x12;
    m->sdram[1] = 0x34;  // 0x1234 = 4660
    client.frame("");
    const FakeServer::Sent* award2 = server.find("a=5502");
    CHECK(award2 != nullptr);
    if (award2) CHECK(award2->request.post_data.find("&h=0") != std::string::npos);

    // No request ever asks for hardcore.
    for (const auto& s : server.sent) CHECK(s.request.post_data.find("&h=1") == std::string::npos);

    client.logout();
    CHECK(!client.logged_in());
    CHECK_STR(client.status(), std::string("NOT LOGGED IN"));
}

TEST(retro, a_refused_token_is_forgotten_and_no_answer_is_not_a_crash) {
    auto m = std::make_unique<Machine>();
    FakeServer server;
    retro::Client client(server.sender(), "ChaotixRecompiled/0.16.0 (Test)");
    server.client = &client;
    client.attach(m.get());
    client.login_token("User", "Old");
    CHECK(server.find("t=Old") != nullptr);
    CHECK(server.answer("r=login2", "{\"Success\":false,\"Status\":401,\"Code\":\"invalid_credentials\","
                                    "\"Error\":\"Invalid user/token combination.\"}", 401));
    CHECK(!client.logged_in());
    std::string user = "x", token = "y";
    CHECK(client.take_credentials(&user, &token));
    CHECK(user.empty() && token.empty());
    CHECK(has_notice(client.take_notices(), retro::Notice::Kind::LoginFailed));
    CHECK_STR(client.status(), std::string("LOGIN FAILED"));

    // No network: the request is answered with nothing.
    client.login_password("User", "pw");
    const FakeServer::Sent* again = server.find("p=pw");
    CHECK(again != nullptr);
    if (again) {
        client.respond(again->id, retro::Response{});
        client.pump();
    }
    // rcheevos may try again or give up; either way the client is not
    // logged in and says so.
    CHECK(!client.logged_in());
    for (int i = 0; i < 10; ++i) client.pump();
}
#endif

#ifdef CHAOTIX_TEST_ROM
TEST(retro, the_installed_rom_is_ra_game_10023s_hash) {
    // RA's server resolves this hash to game 10023, Knuckles' Chaotix (32X)
    // (docs/RETROACHIEVEMENTS.md). The program pads the ROM to 4 MB and may
    // patch it; the hash is of the file as installed.
    Rom rom;
    std::string err;
    CHECK(rom.load(CHAOTIX_TEST_ROM, &err));
    CHECK_EQ(rom.file_size, size_t(3145728));
    CHECK(rom.data.size() > rom.file_size);
#if CHAOTIX_HAVE_RCHEEVOS
    CHECK_STR(retro::game_hash(rom), std::string(kHash));
#endif
}

TEST(retro, the_ring_count_reads_as_ra_sees_it_in_a_real_level) {
    // BOTANIC BASE 1 with the 99 RINGS cheat: the game's ring count, the
    // 68K's word $FFE008, is RA's 16-bit value at $E008.
    auto m = std::make_unique<Machine>();
    std::string err;
    CHECK(m->load_rom(CHAOTIX_TEST_ROM, &err));
    m->reset();
    install_recompiled_code(*m, true);
    std::vector<cheats::Write> w;
    CHECK(cheats::parse_codes("FFE009:63", w));
    for (int f = 0; f < 900; ++f) {
        if (f == 300) { m->stage_request.place = 0; m->stage_request.level = 1; m->stage_pending = true; }
        m->input.pad[0] = (f >= 300 && f < 400 && (f % 24) < 6) ? 0x80 : 0;
        cheats::apply(*m, w);
        m->run_frame();
    }
    uint8_t b[2] = {};
    CHECK_EQ(retro::read_memory(*m, 0xE008, b, 2), 2u);
    CHECK_EQ(uint32_t(b[0] | b[1] << 8), uint32_t(m->wram[0xE008] << 8 | m->wram[0xE009]));
    CHECK_EQ(uint32_t(b[0] | b[1] << 8), 99u);
}
#endif

TEST(retro, the_account_file_keeps_the_token_and_log_out_removes_it) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "chaotix_ra_credentials_test";
    const std::string path = (dir / "Config" / "retroachievements.ini").string();
    std::error_code ec;
    fs::remove_all(dir, ec);
    retro::Credentials c;
    CHECK(!retro::load_credentials(path, &c));
    CHECK(retro::save_credentials(path, {"User", "ApiToken"}));
    CHECK(retro::load_credentials(path, &c));
    CHECK_STR(c.user, std::string("User"));
    CHECK_STR(c.token, std::string("ApiToken"));
    // A token, never a password.
    std::FILE* f = std::fopen(path.c_str(), "rb");
    std::string text;
    if (f) {
        char buf[1024];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
        std::fclose(f);
    }
    CHECK(text.find("Token = ApiToken") != std::string::npos);
    CHECK(text.find("Password") == std::string::npos);
    CHECK(retro::save_credentials(path, {}));
    CHECK(!fs::exists(path));
    CHECK(!retro::load_credentials(path, &c));
    fs::remove_all(dir, ec);
}
