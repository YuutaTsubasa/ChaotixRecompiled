// See vs_race.h.
#include "frontend/vs_race.h"

#include "runtime/patches.h"
#include "runtime/system.h"

#include <algorithm>
#include <cctype>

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

// ---- following one game -----------------------------------------------------

void Follower::begin(const stage_select::Request& r) {
    active_ = true;
    started_ = goal_ = timed_ = out_ = false;
    frames_ = goal_frame_ = 0;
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
    if (goal_ && !timed_ && run_.finished && run_.settling <= 0) timed_ = true;
    if (over) {
        if (!goal_) out_ = true;
        else timed_ = true;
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
    if (!pl.goal) {
        pl.goal = true;
        pl.goal_frame = frame;
    }
    pl.frames = std::max(pl.frames, frame);
    decide();
}

void Race::time(int p, int t) {
    Player& pl = p_[p & 1];
    pl.timed = true;
    pl.time = t;
}

void Race::out(int p) {
    p_[p & 1].out = true;
    decide();
}

void Race::left(int p) {
    p_[p & 1].left = true;
    decide();
}

void Race::decide() {
    if (end_ != End::Racing) return;
    const Player& a = p_[0];
    const Player& b = p_[1];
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
    return (pl.goal && pl.timed) || pl.out || pl.left;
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
    }
    return "";
}

std::string Race::time_text(int p) const {
    const Player& pl = p_[p & 1];
    if (pl.goal) return pl.timed ? stage_select::format_time(pl.time) : std::string("GOAL");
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
    std::string k;
    for (char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) k += char(std::tolower(static_cast<unsigned char>(c)));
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
