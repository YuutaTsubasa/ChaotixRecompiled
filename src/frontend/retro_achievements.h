// RetroAchievements in casual mode (issue #167, docs/RETROACHIEVEMENTS.md).
//
// RA lets recompilations use a game's existing achievement set in casual
// (softcore) mode, with no approval, as long as the set is used as it is,
// no hardcore unlock is ever sent and the requests say which program sends
// them. This is the program's side of that, around rcheevos' rc_client:
//
//  - the 32X memory as RA's sets see it (read_memory): PicoDrive's map, work
//    RAM, SDRAM and the cartridge's save RAM, in its byte order;
//  - the game's identity (game_hash): rcheevos' 32X hash, the MD5 of the
//    ROM file the player installed;
//  - a Client that logs in, loads the set, runs it once per emulated frame
//    and turns what happens into notices for the screen.
//
// The Client makes no requests itself: it hands each one to the program's
// `Send` and is given the answer back through respond(), from any thread;
// pump(), on the main thread, passes the answers on to rcheevos. So nothing
// blocks a frame, and tests can play the server.
//
// Built without rcheevos (CHAOTIX_RETROACHIEVEMENTS off), available() is
// false and the Client does nothing.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace chaotix {
class Machine;
struct Rom;
}

namespace chaotix::retro {

// Whether this build has RetroAchievements at all.
bool available();

// rcheevos' console id for the 32X (RC_CONSOLE_SEGA_32X).
inline constexpr uint32_t kConsole32X = 10;

// RA's 32X address space (rcheevos' consoleinfo.c), and how much of the
// cartridge RAM block PicoDrive fills for this game: its header asks for
// odd-byte SRAM at $200001-$2003FF, which PicoDrive keeps as the 0x400 bytes
// $200000-$2003FF.
inline constexpr uint32_t kWorkRamEnd = 0x010000;   // $000000-$00FFFF: $FF0000 on the 68K
inline constexpr uint32_t kSdramEnd = 0x050000;     // $010000-$04FFFF: SDRAM, $06000000 on the SH-2s
inline constexpr uint32_t kCartRamEnd = 0x060000;   // $050000-$05FFFF: cartridge RAM
inline constexpr uint32_t kCartRamBytes = 0x400;

// Reads `count` bytes from RA address `address` on: the number read, which
// stops short (or is 0) where nothing is mapped. Work RAM and SDRAM are seen
// as PicoDrive keeps them, in 16-bit words of the host's (little-endian)
// order, so RA's byte A is the machine's byte A ^ 1.
uint32_t read_memory(const Machine& m, uint32_t address, uint8_t* out, uint32_t count);

// rcheevos' hash of a 32X ROM file's bytes (32 lowercase hex digits), empty
// when rcheevos is not built in.
std::string hash_bytes(const uint8_t* data, size_t size);
// The hash of the player's ROM file: the image as it was before any patch,
// without the padding the program adds when it loads it.
std::string game_hash(const Rom& rom);

// The User-Agent RA asks for: the program, its version, the system it runs
// on and rcheevos' own clause. Nothing about the player or the machine.
std::string user_agent(const std::string& version);

// What this program does that the original game does not, and so stops RA
// from counting frames. Empty: nothing, RA counts. Otherwise the reason, as
// the menu shows it.
struct Situation {
    bool cheats = false;          // CHEATS (built-in or codes)
    bool tether = false;          // the ring tether options changed
    bool physics = false;         // GAMEPLAY > PHYSICS not ORIGINAL (issue #223)
    bool chaos_forms = false;     // the Chaos Forms built-in mod
    bool level_mod = false;       // a level mod changed the level played (issue #229)
    bool lobby_shortcuts = false; // partner / time of day chosen by us
    bool rom_changed = false;     // ROM patches or character mods' stats
    bool level_select = false;    // a LEVEL SELECT session
    bool time_attack = false;     // a TIME ATTACK run
    bool zone_tour = false;       // a ZONE TOUR stop
    bool netplay = false;         // a netplay session
    bool vs_race = false;         // a VS RACE (issue #203)
};
std::string pause_reason(const Situation& s);

// The account logged in with: its name and the token RA gave for it (never
// the password). Kept in a file of its own rather than Config/chaotix.ini,
// so that file can be shared, in a bug report say, without it. The program
// puts it where the system keeps an app's private files.
struct Credentials {
    std::string user;
    std::string token;
};
bool load_credentials(const std::string& path, Credentials* c);
// Writes them (readable by this user only, where the system has such a
// thing); with an empty token, removes the file instead.
bool save_credentials(const std::string& path, const Credentials& c);

// One request for the network, and its answer.
struct Request {
    std::string url;
    std::string post_data;     // empty: a GET
    std::string content_type;
};
struct Response {
    int status = 0;            // HTTP status; 0 when no answer came
    std::string body;
};

// Something to show the player, from RetroAchievements.
struct Notice {
    enum class Kind { Login, LoginFailed, Game, GameFailed, Unlock, Mastery, ServerError, Disconnected, Reconnected };
    Kind kind = Kind::Login;
    std::string title;
    std::string description;
    int points = 0;            // an unlock's
};

class Client {
public:
    // Hands a request to the network. Its answer is given back with
    // respond(id, ...), from any thread, or never: then it is as if the
    // network failed (rcheevos retries what it must).
    using Send = std::function<void(uint64_t id, const Request& request)>;

    Client(Send send, std::string user_agent);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // Logging in. With the password once (it is passed on and not kept),
    // then with the token RA gives back, which credentials() returns for
    // the program to keep.
    void login_password(const std::string& user, const std::string& password);
    void login_token(const std::string& user, const std::string& token);
    void logout();
    bool logged_in() const;
    // After a login with the password succeeded: the name and token to keep,
    // once (false otherwise). After RA refused a kept token: true with both
    // empty, meaning forget them.
    bool take_credentials(std::string* user, std::string* token);

    // The machine whose memory the set reads. rcheevos reads it outside
    // frames too (checking the set's addresses as it loads), so it is given
    // once, before anything else, and must outlive the Client or be
    // replaced.
    void attach(const Machine* m);
    // The game to play: its hash (game_hash). Loaded as soon as the player
    // is logged in; empty unloads it.
    void set_game(const std::string& hash);
    bool game_loaded() const;

    // Once per emulated frame, after it ran: rcheevos looks at the memory of
    // the attached machine, or, when `paused` names a reason (pause_reason),
    // does not and only keeps the session alive. Coming back from a pause
    // starts every achievement's progress again, as after a state is loaded:
    // what went on meanwhile is not the original game's.
    void frame(const std::string& paused);
    // Each pass round the main loop: answers to rcheevos, and the session's
    // upkeep while no frame runs (the menu is open, netplay owns the game).
    void pump();
    // The game was reset (back to the title): so is rcheevos.
    void reset();
    // The machine jumped in time (a state loaded, a rewind step): the
    // achievements' progress no longer matches, so it starts again.
    void time_jump();

    // Thread-safe: an answer to request `id`.
    void respond(uint64_t id, Response response);

    std::vector<Notice> take_notices();
    // One line for the menu: OFF, LOGGING IN, the user and the set, why it
    // is paused, what went wrong.
    std::string status() const;
    // For tests: how many achievements the set has, and how many rcheevos
    // could not use (addresses outside the 32X map, say).
    int achievement_count() const;
    int unsupported_count() const;

    struct Impl;

private:
    std::shared_ptr<Impl> impl_;
};

}  // namespace chaotix::retro
