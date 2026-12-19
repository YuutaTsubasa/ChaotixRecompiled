// See vs_race.h.
#include "frontend/vs_race.h"

#include "runtime/patches.h"
#include "runtime/system.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace chaotix::vs_race {

stage_select::Request request(const stage_select::Request& stage, const Team& team) {
    stage_select::Request r;
    r.place = stage.place;
    r.level = stage.level;
    r.attime = stage.attime;
    r.player = uint16_t(team.player);
    r.combi = uint16_t(team.combi);
    r.two_players = false;
    return r;
}

bool raceable(const stage_select::Request& stage) {
    // INTRODUCTION (6) keeps no clock: a run there has no time to race for.
    return stage.place < stage_select::kPlayablePlaces && stage.place != 6 &&
           stage_select::has_level(stage.place, stage.level);
}

std::string team_name(const Team& t, const std::vector<std::string>& names) {
    auto name = [&](int id) -> std::string {
        if (id >= 0 && id < int(names.size()) && !names[size_t(id)].empty()) return names[size_t(id)];
        if (id >= 0 && id < stage_select::kCharacterCount) return stage_select::kCharacters[id];
        return "?";
    };
    return name(t.player) + " & " + name(t.combi);
}

// ---- the rules --------------------------------------------------------------

namespace {

std::string key_of(const std::string& s) {
    std::string k;
    for (char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) k += char(std::tolower(static_cast<unsigned char>(c)));
    return k;
}

} // namespace

const char* end_rule_name(EndRule r) {
    switch (r) {
    case EndRule::FirstFinishes: return "THE FIRST FINISHES";
    case EndRule::BothFinish: return "BOTH FINISH";
    default: return "10 S AFTER THE FIRST";
    }
}

const char* end_rule_key(EndRule r) {
    switch (r) {
    case EndRule::FirstFinishes: return "FirstFinishes";
    case EndRule::BothFinish: return "BothFinish";
    default: return "AfterFirst";
    }
}

EndRule parse_end_rule(const std::string& s, EndRule fallback) {
    const std::string k = key_of(s);
    for (int i = 0; i < kEndRules; ++i)
        if (k == key_of(end_rule_key(EndRule(i)))) return EndRule(i);
    return fallback;
}

std::string rules_text(const Rules& r) {
    std::string s;
    auto add = [&](const char* t) { s += (s.empty() ? "" : ", ") + std::string(t); };
    if (!r.pause) add("NO PAUSING");
    if (r.end == EndRule::FirstFinishes) add("ENDS WITH THE FIRST");
    if (r.end == EndRule::BothFinish) add("BOTH FINISH");
    if (!r.bosses) add("NO BOSSES");
    if (r.ringless_loses) add("A HIT WITH NO RINGS LOSES");
    return s.empty() ? "THE USUAL ONES" : s;
}

// ---- names -------------------------------------------------------------------

const char* const kNameCharacters = "abcdefghijklmnopqrstuvwxyz0123456789 -.!?";

std::string clean_name(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (out.size() >= kMaxName) break;
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        if (!ch || !std::strchr(kNameCharacters, ch)) continue;
        if (ch == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += ch >= 'a' && ch <= 'z' ? char(ch - 'a' + 'A') : ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// ---- pausing ------------------------------------------------------------------

void Pause::hold(int p, bool on, const Rules& r) {
    p &= 1;
    on = on && r.pause;
    if (on && !frozen()) by_ = p;
    held_[p] = on;
    if (!frozen()) by_ = -1;
    else if (!held_[by_]) by_ = 1 - by_;
}

// ---- following one game -----------------------------------------------------

void Follower::begin(const stage_select::Request& r) {
    active_ = true;
    started_ = goal_ = timed_ = out_ = false;
    ringless_ = false;
    frames_ = goal_frame_ = out_frame_ = ringless_frame_ = 0;
    hits_before_ = 0;
    // A bonus ring is part of the race: the run goes on through the bonus
    // stage and back (time_attack::Run::through_bonus).
    run_.begin(r, true);
}

void Follower::after_frame(const Machine& m) {
    if (!active_) return;
    if (!started_) {
        if (m.stage_pending) return;
        // The frame the game took the stage on has just ended: the race
        // starts here. The tracker sees this frame too, as a ghost's does
        // (ghost::Player::start), so the two calibrate the clock alike.
        started_ = true;
        frames_ = 0;
        hits_before_ = m.hits_without_rings;
        run_.update(m);
        return;
    }
    if (!run_.running) return;  // its level is over
    ++frames_;
    const bool over = run_.update(m);
    if (!goal_ && run_.finished) {
        goal_ = true;
        goal_frame_ = frames_;
    }
    if (m.hits_without_rings != hits_before_) {
        hits_before_ = m.hits_without_rings;
        // Not in the bonus stage (its rings are not the level's).
        if (!goal_ && !ringless_ && !run_.away) {
            ringless_ = true;
            ringless_frame_ = frames_;
        }
    }
    if (goal_ && !timed_ && run_.finished && run_.settling <= 0) timed_ = true;
    if (over) {
        if (!goal_) {
            out_ = true;
            out_frame_ = frames_;
        } else {
            timed_ = true;
        }
    }
}

// ---- the race ----------------------------------------------------------------

void Race::begin() {
    p_[0] = p_[1] = Player{};
    end_ = End::Racing;
    winner_ = -1;
}

void Race::ran(int p, uint32_t frames) {
    Player& pl = p_[p & 1];
    pl.frames = std::max(pl.frames, frames);
    decide();
}

void Race::goal(int p, uint32_t frame) {
    Player& pl = p_[p & 1];
    // A player who has lost may play on to the goal: it no longer counts.
    if (pl.loss != Loss::None && frame > pl.loss_frame) return;
    if (!pl.goal) {
        pl.goal = true;
        pl.goal_frame = frame;
    }
    pl.frames = std::max(pl.frames, frame);
    decide();
}

void Race::time(int p, int t) {
    Player& pl = p_[p & 1];
    if (!pl.goal && pl.loss != Loss::None) return;
    pl.timed = true;
    pl.time = t;
}

void Race::out(int p, uint32_t frame) {
    Player& pl = p_[p & 1];
    if (pl.out || pl.goal) return;
    pl.out = true;
    pl.out_frame = frame;
    decide();
}

void Race::left(int p) {
    p_[p & 1].left = true;
    decide();
}

void Race::lost(int p, Loss how, uint32_t frame) {
    Player& pl = p_[p & 1];
    if (how == Loss::None || pl.loss != Loss::None || (pl.goal && pl.goal_frame <= frame)) return;
    pl.loss = how;
    pl.loss_frame = frame;
    decide();
}

void Race::decide() {
    const Player& a = p_[0];
    const Player& b = p_[1];
    // Out of the race on a frame of one's own: gave up, hit with no rings, or
    // out of level. Online a side may hear of its own first: it can be put
    // right when the other's, on an earlier frame, comes in, so both sides end
    // with the same result.
    const bool open = end_ == End::Racing || end_ == End::Surrender || end_ == End::NoRings || end_ == End::OtherOut;
    const bool failed[2] = {a.loss != Loss::None || a.out, b.loss != Loss::None || b.out};
    if (open && (failed[0] || failed[1])) {
        auto when = [](const Player& pl) {
            if (pl.loss == Loss::None) return pl.out_frame;
            return pl.out ? std::min(pl.out_frame, pl.loss_frame) : pl.loss_frame;
        };
        if (failed[0] && failed[1] && when(a) == when(b)) {
            end_ = End::NoWinner;
            winner_ = -1;
            return;
        }
        const int loser = !failed[0] ? 1 : !failed[1] ? 0 : when(a) < when(b) ? 0 : 1;
        const Player& l = p_[loser];
        const Player& w = p_[1 - loser];
        if (end_ == End::Racing && w.left) {   // the other was gone already
            end_ = End::NoWinner;
            winner_ = -1;
            return;
        }
        if (w.goal && w.goal_frame <= when(l)) end_ = End::Goal;   // at the goal before that
        else if (l.loss == Loss::None || l.loss_frame > when(l)) end_ = End::OtherOut;
        else end_ = l.loss == Loss::Surrender ? End::Surrender : End::NoRings;
        winner_ = 1 - loser;
        return;
    }
    if (end_ != End::Racing) return;
    if (a.goal && b.goal) {
        if (a.goal_frame == b.goal_frame) {
            end_ = End::Tie;
            winner_ = -1;
        } else {
            end_ = End::Goal;
            winner_ = a.goal_frame < b.goal_frame ? 0 : 1;
        }
        return;
    }
    for (int p = 0; p < 2; ++p) {
        const Player& me = p_[p];
        const Player& them = p_[1 - p];
        // Reached the goal, and the other is known to have run that frame
        // without reaching it (or will not reach it at all).
        if (me.goal && !them.goal && (them.frames >= me.goal_frame || them.out || them.left)) {
            end_ = End::Goal;
            winner_ = p;
            return;
        }
    }
    const bool gone[2] = {a.out || a.left, b.out || b.left};
    if (gone[0] && gone[1]) {
        end_ = End::NoWinner;
        winner_ = -1;
        return;
    }
    for (int p = 0; p < 2; ++p) {
        const Player& them = p_[1 - p];
        if (!gone[p] && !p_[p].goal && gone[1 - p]) {
            // The other cannot win any more: they left, or their level ended
            // without the goal (its ten-minute limit).
            end_ = them.left ? End::OtherLeft : End::OtherOut;
            winner_ = p;
            return;
        }
    }
}

bool Race::done(int p) const {
    const Player& pl = p_[p & 1];
    return (pl.goal && pl.timed) || pl.out || pl.left || pl.loss != Loss::None;
}

bool Race::finished(const Rules& r, uint64_t since_ms) const {
    if (!decided()) return false;
    constexpr uint64_t kToRead = 3000, kAfterFirst = 10000;
    if (p_[0].loss != Loss::None || p_[1].loss != Loss::None) return since_ms > kToRead;
    if (over()) return true;
    switch (r.end) {
    case EndRule::FirstFinishes: return winner_ >= 0 && winner_done();
    case EndRule::BothFinish: return false;
    default: return winner_done() && since_ms > kAfterFirst;
    }
}

bool Race::over() const { return done(0) && done(1); }

std::string Race::headline(const char* names[2]) const {
    const char* deflt[2] = {"PLAYER 1", "PLAYER 2"};
    const char** n = names ? names : deflt;
    switch (end_) {
    case End::Racing: return "RACING";
    case End::Goal: return std::string(n[winner_]) + " WINS";
    case End::Tie: return "A DEAD HEAT";
    case End::OtherLeft: return std::string(n[winner_]) + " WINS - " + n[1 - winner_] + " LEFT";
    case End::OtherOut: return std::string(n[winner_]) + " WINS - " + n[1 - winner_] + " DID NOT FINISH";
    case End::NoWinner: return "NO WINNER";
    case End::Surrender: return std::string(n[winner_]) + " WINS - " + n[1 - winner_] + " SURRENDERED";
    case End::NoRings: return std::string(n[winner_]) + " WINS - " + n[1 - winner_] + " WAS HIT WITH NO RINGS";
    }
    return "";
}

std::string Race::time_text(int p) const {
    const Player& pl = p_[p & 1];
    if (pl.goal) return pl.timed ? stage_select::format_time(pl.time) : std::string("GOAL");
    if (pl.loss == Loss::Surrender) return "SURRENDERED";
    if (pl.loss == Loss::NoRings) return "NO RINGS";
    if (pl.left) return "LEFT";
    if (pl.out) return "DID NOT FINISH";
    return "--'--\"--";
}

// ---- the split screen --------------------------------------------------------

const char* layout_name(Layout l) {
    switch (l) {
    case Layout::Stacked: return "TOP / BOTTOM";
    case Layout::SideBySide: return "SIDE BY SIDE";
    default: return "AUTO";
    }
}

const char* layout_key(Layout l) {
    switch (l) {
    case Layout::Stacked: return "Stacked";
    case Layout::SideBySide: return "SideBySide";
    default: return "Auto";
    }
}

Layout parse_layout(const std::string& s, Layout fallback) {
    const std::string k = key_of(s);
    if (k == "auto") return Layout::Auto;
    if (k == "stacked" || k == "topbottom") return Layout::Stacked;
    if (k == "sidebyside" || k == "side") return Layout::SideBySide;
    return fallback;
}

namespace {

// The picture's size once fitted into a box (same aspect, as large as fits).
float fitted_area(float bw, float bh, float aspect) {
    if (bw <= 0 || bh <= 0 || aspect <= 0) return 0;
    const float w = std::min(bw, bh * aspect);
    return w * (w / aspect);
}

Layout resolve(Layout l, float w, float h, float aspect, float gap) {
    if (l != Layout::Auto) return l;
    const float stacked = fitted_area(w, (h - gap) * 0.5f, aspect);
    const float side = fitted_area((w - gap) * 0.5f, h, aspect);
    // One over the other unless side by side is clearly larger: the wide
    // view ahead is what a race is run by (Sonic 2's choice too).
    return side > stacked * 1.15f ? Layout::SideBySide : Layout::Stacked;
}

} // namespace

Layout split(Layout l, float w, float h, float aspect, float gap, Rect out[2]) {
    const Layout use = resolve(l, w, h, aspect, gap);
    if (use == Layout::SideBySide) {
        const float hw = std::max(0.0f, (w - gap) * 0.5f);
        out[0] = {0, 0, hw, h};
        out[1] = {hw + gap, 0, hw, h};
    } else {
        const float hh = std::max(0.0f, (h - gap) * 0.5f);
        out[0] = {0, 0, w, hh};
        out[1] = {0, hh + gap, w, hh};
    }
    return use;
}

float half_aspect(Layout l, float w, float h, float aspect, float gap) {
    Rect r[2];
    split(l, w, h, aspect, gap, r);
    return r[0].h > 0 ? r[0].w / r[0].h : aspect;
}

// ---- the other player, drawn ---------------------------------------------------

void Characters::reset() {
    held_ = ghost::Frame{};
    shown_ = ghost::Frame{};
    trail_.reset();
}

void Characters::after_frame(const Machine& m, bool in_play) {
    // The picture the next frame shows is the list made at the end of this
    // one (ghost::CameraTrail): what was captured after the frame before is
    // what goes with the picture this frame made.
    shown_ = std::move(held_);
    held_ = ghost::Frame{};
    if (in_play) {
        ghost::capture(m, held_);
        held_.cam_x = patches::camera_x(m);
        held_.cam_y = patches::camera_y(m);
    }
    trail_.push(patches::camera_x(m), patches::camera_y(m));
}

ghost::Placed draw_name(uint32_t* picture, int width, int height, int extra, const ghost::Frame& f, int cam_x,
                        int cam_y, const std::string& name, const GameFont& font, const ghost::Placed* avoid) {
    ghost::Placed r;
    if (!f.visible || name.empty() || font.empty()) return r;
    constexpr int kPad = 2, kAbove = 3;
    const int w = font.width_of(name) + kPad * 2 - 1, h = GameFont::kSmallGlyphH + kPad * 2 - 1;
    // Over the middle of the leading character, above its head.
    const int cx = f.head_x + (f.cam_x - cam_x) + extra, top = f.head_y + (f.cam_y - cam_y);
    if (cx < 0 || cx >= width || top >= height || top + f.head_h <= 0 || w > width) return r;
    const int x0 = std::clamp(cx - w / 2, 0, width - w);
    int y0 = std::max(0, top - kAbove - h);
    if (avoid && avoid->w > 0 && x0 < avoid->x + avoid->w && avoid->x < x0 + w && y0 < avoid->y + avoid->h + 1 &&
        avoid->y < y0 + h + 1)   // side by side they would hide each other: above it, or below at the top edge
        y0 = avoid->y - h - 1 >= 0 ? avoid->y - h - 1 : avoid->y + avoid->h + 1;
    if (y0 + h > height) return r;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) {
            uint32_t& p = picture[size_t(y) * size_t(kScreenWidth) + size_t(x)];
            p = (p & 0xFF000000u) | ((p >> 2) & 0x3F3F3Fu);   // three quarters black
        }
    for (size_t i = 0; i < name.size(); ++i) {
        const int g = font.glyph_for(static_cast<unsigned char>(name[i]));
        if (g < 0) continue;
        for (int y = 0; y < GameFont::kSmallGlyphH; ++y)
            for (int x = 0; x < GameFont::kGlyphW; ++x) {
                const uint32_t s = font.pixels[size_t(GameFont::kGlyphH + y) * size_t(font.width) +
                                               size_t(g * GameFont::kGlyphW + x)];
                const int px = x0 + kPad + int(i) * GameFont::kGlyphW + x, py = y0 + kPad + y;
                if (!(s >> 24) || px >= x0 + w || py >= y0 + h) continue;
                uint32_t& p = picture[size_t(py) * size_t(kScreenWidth) + size_t(px)];
                // The font's digits are white: yellow here, as its letters.
                uint32_t c = s & 0xFFFFFFu;
                if (const uint32_t v = c & 0xFF; (c >> 16) == v && ((c >> 8) & 0xFF) == v)
                    c = v << 16 | (v * 220 / 255) << 8;
                p = (p & 0xFF000000u) | c;
                ++r.pixels;
            }
    }
    r.x = x0, r.y = y0, r.w = w, r.h = h;
    return r;
}

ghost::Placed compose(const Machine& own, const Characters& own_characters, const ghost::Frame& other,
                      std::vector<uint32_t>& out) {
    out.assign(own.framebuffer, own.framebuffer + size_t(kScreenWidth) * size_t(kScreenHeight));
    int cx = 0, cy = 0;
    own_characters.camera(cx, cy);
    return ghost::compose(out.data(), kScreenWidth, own.fb_width, own.fb_height, own.fb_extra, other, cx, cy);
}

void join(Layout l, const uint32_t* pictures[2], const int widths[2], const int heights[2], int gap,
          std::vector<uint32_t>& out, int& out_w, int& out_h) {
    const bool side = l == Layout::SideBySide;
    out_w = side ? widths[0] + gap + widths[1] : std::max(widths[0], widths[1]);
    out_h = side ? std::max(heights[0], heights[1]) : heights[0] + gap + heights[1];
    out.assign(size_t(out_w) * size_t(out_h), 0xFF000000u);
    for (int p = 0; p < 2; ++p) {
        const int x0 = side ? (p ? widths[0] + gap : 0) : (out_w - widths[p]) / 2;
        const int y0 = side ? (out_h - heights[p]) / 2 : (p ? heights[0] + gap : 0);
        for (int y = 0; y < heights[p]; ++y)
            for (int x = 0; x < widths[p]; ++x)
                out[size_t(y0 + y) * size_t(out_w) + size_t(x0 + x)] =
                    0xFF000000u | pictures[p][size_t(y) * size_t(kScreenWidth) + size_t(x)];
    }
}

} // namespace chaotix::vs_race
