#include "frontend/retro_achievements.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <utility>

#include "runtime/log.h"
#include "runtime/rom.h"
#include "runtime/system.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if CHAOTIX_HAVE_RCHEEVOS
#include <rc_api_request.h>
#include <rc_client.h>
#include <rc_consoles.h>
#include <rc_error.h>
#include <rc_hash.h>
#endif

namespace chaotix::retro {

namespace {

uint8_t read_byte(const Machine& m, uint32_t a, bool* ok) {
    *ok = true;
    if (a < kWorkRamEnd) return m.wram[a ^ 1];
    if (a < kSdramEnd) return m.sdram[(a - kWorkRamEnd) ^ 1];
    if (a < kCartRamEnd) {
        // PicoDrive's block is the cartridge's bytes $200000 on, where the
        // game's SRAM is the odd ones; it has nothing for the even ones but
        // zeros (it allocates them cleared, and the game never writes them).
        const uint32_t n = a - kSdramEnd;
        if (n < kCartRamBytes) return (n & 1) ? m.sram[n >> 1] : 0;
    }
    *ok = false;
    return 0;
}

}  // namespace

uint32_t read_memory(const Machine& m, uint32_t address, uint8_t* out, uint32_t count) {
    uint32_t n = 0;
    for (; n < count; ++n) {
        bool ok = false;
        const uint8_t b = read_byte(m, address + n, &ok);
        if (!ok) break;
        out[n] = b;
    }
    return n;
}

std::string game_hash(const Rom& rom) {
    const std::vector<uint8_t>& image = rom.unpatched();
    const size_t size = std::min(rom.file_size ? rom.file_size : image.size(), image.size());
    return hash_bytes(image.data(), size);
}

bool load_credentials(const std::string& path, Credentials* c) {
    *c = {};
    std::ifstream f(std::filesystem::u8path(path));
    if (!f) return false;
    auto trim = [](const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    std::string line;
    while (std::getline(f, line)) {
        const size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (k == "User") c->user = v;
        else if (k == "Token") c->token = v;
    }
    return !c->user.empty() && !c->token.empty();
}

bool save_credentials(const std::string& path, const Credentials& c) {
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::u8path(path);
    if (c.token.empty()) {
        std::filesystem::remove(p, ec);
        return !ec;
    }
    std::filesystem::create_directories(p.parent_path(), ec);
    {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << "# RetroAchievements: the account this device logs in with (docs/RETROACHIEVEMENTS.md).\n"
             "# The token stands in for the password; LOG OUT in the game removes this file.\n"
          << "User = " << c.user << "\nToken = " << c.token << "\n";
        if (!f) return false;
    }
    // Only its owner may read it, where the system has owners.
    std::filesystem::permissions(p, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
    return true;
}

std::string pause_reason(const Situation& s) {
    if (s.netplay) return "NETPLAY";
    if (s.vs_race) return "VS RACE";
    if (s.time_attack) return "TIME ATTACK";
    if (s.level_select) return "LEVEL SELECT";
    if (s.zone_tour) return "ZONE TOUR";
    if (s.cheats) return "CHEATS ON";
    if (s.rom_changed) return "ROM PATCHES ON";
    if (s.chaos_forms) return "CHAOS FORMS ON";
    if (s.level_mod) return "LEVEL MODS ON";
    if (s.tether) return "RING TETHER CHANGED";
    if (s.physics) return "PHYSICS CHANGED";
    if (s.lobby_shortcuts) return "LOBBY SHORTCUTS ON";
    return "";
}

namespace {
const char* os_name() {
#if defined(__ANDROID__)
    return "Android";
#elif defined(__APPLE__)
#if TARGET_OS_IPHONE
    return "iOS";
#else
    return "macOS";
#endif
#elif defined(_WIN32)
    return "Windows";
#elif defined(__linux__)
    return "Linux";
#else
    return "Unknown";
#endif
}
}  // namespace

#if CHAOTIX_HAVE_RCHEEVOS

bool available() { return true; }

std::string hash_bytes(const uint8_t* data, size_t size) {
    char hash[33] = {};
    if (!data || !size || !rc_hash_generate_from_buffer(hash, kConsole32X, data, size)) return "";
    return hash;
}

std::string user_agent(const std::string& version) {
    // "<product>/<version> (<system>) <extensions>" (rcheevos' integration
    // guide); the clause is "rcheevos/12.5".
    std::string ua = "ChaotixRecompiled/" + version + " (" + os_name() + ")";
    char clause[64] = {};
    if (rc_client_get_user_agent_clause(nullptr, clause, sizeof clause) > 0) ua += std::string(" ") + clause;
    return ua;
}

struct Client::Impl {
    rc_client_t* client = nullptr;
    Send send;
    std::string agent;
    const Machine* machine = nullptr;

    // Requests sent and not yet answered, by id; the answers that came, for
    // pump() to pass on. Only `answers` is touched off the main thread.
    struct Pending {
        rc_client_server_callback_t callback = nullptr;
        void* data = nullptr;
    };
    uint64_t next_id = 1;
    std::map<uint64_t, Pending> pending;
    std::mutex answers_lock;
    std::vector<std::pair<uint64_t, Response>> answers;

    std::vector<Notice> notices;
    // Credentials for the program to keep (take_credentials).
    bool credentials_ready = false;
    std::string new_user, new_token;
    bool password_login = false;
    bool logging_in = false;
    std::string login_error;
    std::string hash;           // the game set_game asked for
    bool loading = false;
    std::string game_error;
    std::string paused;         // why the last frame was not counted
    bool was_paused = false;
    bool frame_since_pump = false;

    void say(Notice::Kind kind, std::string title, std::string description, int points = 0) {
        Notice n;
        n.kind = kind;
        n.title = std::move(title);
        n.description = std::move(description);
        n.points = points;
        notices.push_back(std::move(n));
    }

    void load_game() {
        if (hash.empty() || loading || !rc_client_get_user_info(client)) return;
        if (rc_client_is_game_loaded(client)) return;
        loading = true;
        game_error.clear();
        rc_client_begin_load_game(client, hash.c_str(), &Impl::game_loaded, this);
    }

    static Impl* of(const rc_client_t* c) { return static_cast<Impl*>(rc_client_get_userdata(c)); }

    static uint32_t RC_CCONV read(uint32_t address, uint8_t* buffer, uint32_t count, rc_client_t* c) {
        const Impl* self = of(c);
        if (!self || !self->machine) return 0;
        return read_memory(*self->machine, address, buffer, count);
    }

    static void RC_CCONV server_call(const rc_api_request_t* request, rc_client_server_callback_t callback,
                                     void* callback_data, rc_client_t* c) {
        Impl* self = of(c);
        const uint64_t id = self->next_id++;
        self->pending[id] = Pending{callback, callback_data};
        Request r;
        r.url = request->url ? request->url : "";
        r.post_data = request->post_data ? request->post_data : "";
        r.content_type = request->content_type ? request->content_type : "";
        if (self->send) self->send(id, r);
    }

    static void RC_CCONV log_message(const char* message, const rc_client_t*) { LOGI("ra", "%s", message); }

    static void RC_CCONV logged_in(int result, const char* error, rc_client_t* c, void* userdata) {
        Impl* self = static_cast<Impl*>(userdata);
        self->logging_in = false;
        if (result != RC_OK) {
            self->login_error = error && *error ? error : rc_error_str(result);
            LOGW("ra", "login failed: %s", self->login_error.c_str());
            // A kept token RA no longer takes is forgotten, so it is not
            // tried at every start; the player logs in again.
            if (!self->password_login && (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN)) {
                self->credentials_ready = true;
                self->new_user.clear();
                self->new_token.clear();
            }
            self->say(Notice::Kind::LoginFailed, "LOGIN FAILED", self->login_error);
            return;
        }
        self->login_error.clear();
        const rc_client_user_t* user = rc_client_get_user_info(c);
        if (user && self->password_login) {
            self->credentials_ready = true;
            self->new_user = user->username ? user->username : "";
            self->new_token = user->token ? user->token : "";
        }
        if (user)
            self->say(Notice::Kind::Login, std::string("LOGGED IN AS ") + (user->display_name ? user->display_name : ""),
                      std::to_string(user->score_softcore) + " casual points");
        self->load_game();
    }

    static void RC_CCONV game_loaded(int result, const char* error, rc_client_t* c, void* userdata) {
        Impl* self = static_cast<Impl*>(userdata);
        self->loading = false;
        if (result != RC_OK) {
            if (result == RC_ABORTED) return;
            self->game_error = error && *error ? error : rc_error_str(result);
            LOGW("ra", "game not loaded: %s", self->game_error.c_str());
            self->say(Notice::Kind::GameFailed, "NO ACHIEVEMENTS", self->game_error);
            return;
        }
        const rc_client_game_t* game = rc_client_get_game_info(c);
        rc_client_user_game_summary_t sum{};
        rc_client_get_user_game_summary(c, &sum);
        LOGI("ra", "game %u: %u achievements, %u unlocked, %u unsupported", game ? game->id : 0u,
             sum.num_core_achievements, sum.num_unlocked_achievements, sum.num_unsupported_achievements);
        if (sum.num_unsupported_achievements)
            LOGW("ra", "%u achievement(s) read memory outside the 32X map", sum.num_unsupported_achievements);
        std::string line = sum.num_core_achievements
                               ? std::to_string(sum.num_unlocked_achievements) + " of " +
                                     std::to_string(sum.num_core_achievements) + " unlocked (casual)"
                               : std::string("This game has no achievements.");
        self->say(Notice::Kind::Game, game && game->title ? game->title : "RETROACHIEVEMENTS", line);
    }

    static void RC_CCONV event(const rc_client_event_t* e, rc_client_t* c) {
        Impl* self = of(c);
        if (!self) return;
        switch (e->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
            if (e->achievement)
                self->say(Notice::Kind::Unlock, e->achievement->title ? e->achievement->title : "",
                          e->achievement->description ? e->achievement->description : "", int(e->achievement->points));
            break;
        case RC_CLIENT_EVENT_GAME_COMPLETED: {
            const rc_client_game_t* game = rc_client_get_game_info(c);
            // Casual mode completes a game; mastering it is hardcore's.
            self->say(Notice::Kind::Mastery, std::string("COMPLETED ") + (game && game->title ? game->title : ""),
                      "Every achievement unlocked (casual)");
            break;
        }
        case RC_CLIENT_EVENT_SUBSET_COMPLETED:
            if (e->subset)
                self->say(Notice::Kind::Mastery, std::string("COMPLETED ") + (e->subset->title ? e->subset->title : ""),
                          "Every achievement unlocked (casual)");
            break;
        case RC_CLIENT_EVENT_SERVER_ERROR:
            if (e->server_error)
                self->say(Notice::Kind::ServerError, "SERVER ERROR",
                          std::string(e->server_error->api ? e->server_error->api : "") + ": " +
                              (e->server_error->error_message ? e->server_error->error_message : ""));
            break;
        case RC_CLIENT_EVENT_DISCONNECTED:
            self->say(Notice::Kind::Disconnected, "OFFLINE", "Unlocks will be sent when the connection is back.");
            break;
        case RC_CLIENT_EVENT_RECONNECTED:
            self->say(Notice::Kind::Reconnected, "BACK ONLINE", "Waiting unlocks were sent.");
            break;
        default:
            // Leaderboards are hardcore's (rcheevos submits none in casual
            // mode); challenge and progress indicators are not drawn.
            break;
        }
    }
};

Client::Client(Send send, std::string agent) : impl_(std::make_shared<Impl>()) {
    impl_->send = std::move(send);
    impl_->agent = std::move(agent);
    impl_->client = rc_client_create(&Impl::read, &Impl::server_call);
    rc_client_set_userdata(impl_->client, impl_.get());
    rc_client_enable_logging(impl_->client, RC_CLIENT_LOG_LEVEL_INFO, &Impl::log_message);
    rc_client_set_event_handler(impl_->client, &Impl::event);
    // Casual mode only (docs/RETROACHIEVEMENTS.md): RA takes no hardcore
    // unlocks from recompilations. Never turned on anywhere.
    rc_client_set_hardcore_enabled(impl_->client, 0);
    rc_client_set_encore_mode_enabled(impl_->client, 0);
    rc_client_set_unofficial_enabled(impl_->client, 0);
}

Client::~Client() {
    // Answers still on their way find nothing to call: their requests are
    // dropped with the client.
    if (impl_->client) rc_client_destroy(impl_->client);
    impl_->client = nullptr;
}

void Client::attach(const Machine* m) { impl_->machine = m; }

void Client::login_password(const std::string& user, const std::string& password) {
    if (rc_client_get_user_info(impl_->client)) rc_client_logout(impl_->client);
    impl_->password_login = true;
    impl_->logging_in = true;
    impl_->login_error.clear();
    rc_client_begin_login_with_password(impl_->client, user.c_str(), password.c_str(), &Impl::logged_in, impl_.get());
}

void Client::login_token(const std::string& user, const std::string& token) {
    if (user.empty() || token.empty()) return;
    if (rc_client_get_user_info(impl_->client)) rc_client_logout(impl_->client);
    impl_->password_login = false;
    impl_->logging_in = true;
    impl_->login_error.clear();
    rc_client_begin_login_with_token(impl_->client, user.c_str(), token.c_str(), &Impl::logged_in, impl_.get());
}

void Client::logout() {
    rc_client_logout(impl_->client);  // unloads the game as well
    impl_->logging_in = false;
    impl_->loading = false;
    impl_->login_error.clear();
    impl_->game_error.clear();
}

bool Client::logged_in() const { return rc_client_get_user_info(impl_->client) != nullptr; }

bool Client::take_credentials(std::string* user, std::string* token) {
    if (!impl_->credentials_ready) return false;
    impl_->credentials_ready = false;
    *user = impl_->new_user;
    *token = impl_->new_token;
    impl_->new_token.clear();
    return true;
}

void Client::set_game(const std::string& hash) {
    if (hash == impl_->hash) return;
    impl_->hash = hash;
    if (rc_client_is_game_loaded(impl_->client)) rc_client_unload_game(impl_->client);
    impl_->load_game();
}

bool Client::game_loaded() const { return rc_client_is_game_loaded(impl_->client) != 0; }

void Client::frame(const std::string& paused) {
    impl_->frame_since_pump = true;
    impl_->paused = paused;
    if (!paused.empty()) {
        impl_->was_paused = true;
        rc_client_idle(impl_->client);
        return;
    }
    if (impl_->was_paused) {
        impl_->was_paused = false;
        if (rc_client_is_game_loaded(impl_->client)) rc_client_deserialize_progress(impl_->client, nullptr);
    }
    rc_client_do_frame(impl_->client);
}

void Client::pump() {
    std::vector<std::pair<uint64_t, Response>> got;
    {
        const std::lock_guard<std::mutex> hold(impl_->answers_lock);
        got.swap(impl_->answers);
    }
    for (auto& [id, response] : got) {
        auto it = impl_->pending.find(id);
        if (it == impl_->pending.end()) continue;
        const Impl::Pending p = it->second;
        impl_->pending.erase(it);
        rc_api_server_response_t r{};
        static const char kNoAnswer[] = "No answer from the server";
        if (response.status <= 0) {
            // No answer (no network, a timeout): rcheevos may try again.
            r.body = kNoAnswer;
            r.body_length = sizeof kNoAnswer - 1;
            r.http_status_code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        } else {
            r.body = response.body.c_str();
            r.body_length = response.body.size();
            r.http_status_code = response.status;
        }
        p.callback(&r, p.data);
    }
    if (!impl_->frame_since_pump) rc_client_idle(impl_->client);
    impl_->frame_since_pump = false;
}

void Client::reset() {
    if (rc_client_is_game_loaded(impl_->client)) rc_client_reset(impl_->client);
}

void Client::time_jump() {
    if (rc_client_is_game_loaded(impl_->client)) rc_client_deserialize_progress(impl_->client, nullptr);
}

void Client::respond(uint64_t id, Response response) {
    const std::lock_guard<std::mutex> hold(impl_->answers_lock);
    impl_->answers.emplace_back(id, std::move(response));
}

std::vector<Notice> Client::take_notices() {
    std::vector<Notice> out;
    out.swap(impl_->notices);
    return out;
}

std::string Client::status() const {
    const Impl& s = *impl_;
    if (s.logging_in) return "LOGGING IN";
    const rc_client_user_t* user = rc_client_get_user_info(s.client);
    if (!user) return s.login_error.empty() ? "NOT LOGGED IN" : "LOGIN FAILED";
    if (s.loading) return "LOADING ACHIEVEMENTS";
    if (!rc_client_is_game_loaded(s.client)) return s.game_error.empty() ? "LOGGED IN" : "NO ACHIEVEMENTS";
    if (!s.paused.empty()) return "PAUSED: " + s.paused;
    rc_client_user_game_summary_t sum{};
    rc_client_get_user_game_summary(s.client, &sum);
    return std::to_string(sum.num_unlocked_achievements) + "/" + std::to_string(sum.num_core_achievements) +
           " UNLOCKED";
}

int Client::achievement_count() const {
    rc_client_user_game_summary_t sum{};
    rc_client_get_user_game_summary(impl_->client, &sum);
    return int(sum.num_core_achievements);
}

int Client::unsupported_count() const {
    rc_client_user_game_summary_t sum{};
    rc_client_get_user_game_summary(impl_->client, &sum);
    return int(sum.num_unsupported_achievements);
}

#else  // built without rcheevos: nothing to do

bool available() { return false; }
std::string hash_bytes(const uint8_t*, size_t) { return ""; }
std::string user_agent(const std::string& version) {
    return "ChaotixRecompiled/" + version + " (" + os_name() + ")";
}

struct Client::Impl {};
Client::Client(Send, std::string) : impl_(std::make_shared<Impl>()) {}
Client::~Client() = default;
void Client::attach(const Machine*) {}
void Client::login_password(const std::string&, const std::string&) {}
void Client::login_token(const std::string&, const std::string&) {}
void Client::logout() {}
bool Client::logged_in() const { return false; }
bool Client::take_credentials(std::string*, std::string*) { return false; }
void Client::set_game(const std::string&) {}
bool Client::game_loaded() const { return false; }
void Client::frame(const std::string&) {}
void Client::pump() {}
void Client::reset() {}
void Client::time_jump() {}
void Client::respond(uint64_t, Response) {}
std::vector<Notice> Client::take_notices() { return {}; }
std::string Client::status() const { return "NOT IN THIS BUILD"; }
int Client::achievement_count() const { return 0; }
int Client::unsupported_count() const { return 0; }

#endif

}  // namespace chaotix::retro
