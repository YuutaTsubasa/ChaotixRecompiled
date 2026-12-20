// See vs_race.h.
#include "frontend/vs_race.h"

#include "runtime/patches.h"
#include "runtime/system.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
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
    case EndRule::BothFinish: return "ALL FINISH";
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
    if (r.end == EndRule::BothFinish) add("ALL FINISH");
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

void Pause::begin() {
    std::fill(std::begin(held_), std::end(held_), false);
    by_ = -1;
}

void Pause::hold(int p, bool on, const Rules& r) {
    if (p < 0 || p >= kVsMaxPlayers) return;
    on = on && r.pause;
    held_[p] = on;
    if (on && by_ < 0) by_ = p;
    if (by_ >= 0 && !held_[by_]) {
        by_ = -1;
        for (int i = 0; i < kVsMaxPlayers && by_ < 0; ++i)
            if (held_[i]) by_ = i;
    }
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

void Race::begin(int players) {
    n_ = std::clamp(players, 2, kVsMaxPlayers);
    for (Player& p : p_) p = Player{};
    end_ = End::Racing;
    winner_ = -1;
}

void Race::ran(int p, uint32_t frames) {
    Player* pl = at(p);
    if (!pl) return;
    pl->frames = std::max(pl->frames, frames);
    decide();
}

void Race::goal(int p, uint32_t frame) {
    if (!at(p)) return;
    Player& pl = p_[p];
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
    if (!at(p)) return;
    Player& pl = p_[p];
    if (!pl.goal && pl.loss != Loss::None) return;
    pl.timed = true;
    pl.time = t;
}

void Race::out(int p, uint32_t frame) {
    if (!at(p)) return;
    Player& pl = p_[p];
    if (pl.out || pl.goal) return;
    pl.out = true;
    pl.out_frame = frame;
    decide();
}

void Race::left(int p) {
    Player* pl = at(p);
    if (!pl || pl->left) return;
    pl->left = true;
    pl->left_frame = pl->frames;
    decide();
}

void Race::lost(int p, Loss how, uint32_t frame) {
    if (!at(p)) return;
    Player& pl = p_[p];
    if (how == Loss::None || pl.loss != Loss::None || (pl.goal && pl.goal_frame <= frame)) return;
    pl.loss = how;
    pl.loss_frame = frame;
    decide();
}

bool Race::dropped(int p) const {
    const Player& pl = player(p);
    return !pl.goal && (pl.loss != Loss::None || pl.out || pl.left);
}

uint32_t Race::dropped_at(int p) const {
    const Player& pl = player(p);
    if (pl.loss == Loss::None) return pl.out ? pl.out_frame : pl.left_frame;
    return pl.out ? std::min(pl.out_frame, pl.loss_frame) : pl.loss_frame;
}

int Race::still_in() const {
    int n = 0;
    for (int p = 0; p < n_; ++p) n += in_it(p) ? 1 : 0;
    return n;
}

bool Race::settled(int p) const {
    const Player& me = player(p);
    if (!me.goal) return false;
    for (int o = 0; o < n_; ++o)
        if (in_it(o) && p_[o].frames < me.goal_frame) return false;
    return true;
}

std::vector<Race::Standing> Race::ranking() const {
    std::vector<Standing> r;
    if (n_ == 2 && decided()) {
        // As the race was decided (the first decision stands, decide_two).
        const int first = winner_ < 0 ? 0 : winner_;
        const int even = end_ == End::Tie ? 1 : 0;
        r.push_back({first, winner_ < 0 ? even : 1});
        r.push_back({1 - first, winner_ < 0 ? even : 2});
        return r;
    }
    // At the goal, on the way, out of it, gone; then by frame.
    auto key = [this](int p) -> std::pair<int, int64_t> {
        const Player& pl = p_[p];
        if (pl.goal) return {0, int64_t(pl.goal_frame)};
        if (in_it(p)) return {1, 0};
        return {pl.loss != Loss::None || pl.out ? 2 : 3, -int64_t(dropped_at(p))};
    };
    for (int p = 0; p < n_; ++p) r.push_back({p, 0});
    std::stable_sort(r.begin(), r.end(), [&](const Standing& a, const Standing& b) { return key(a.player) < key(b.player); });
    for (size_t i = 0; i < r.size(); ++i)
        r[i].place = i && key(r[i].player) == key(r[i - 1].player) ? r[i - 1].place : int(i) + 1;
    if (end_ == End::NoWinner)
        for (Standing& s : r)
            if (s.place == 1) s.place = 0;
    return r;
}

int Race::place(int p) const {
    for (const Standing& s : ranking())
        if (s.player == p) return s.place;
    return 0;
}

void Race::take(const std::vector<Player>& players, End end, int winner) {
    begin(int(players.size()));
    for (int p = 0; p < n_ && p < int(players.size()); ++p) p_[p] = players[size_t(p)];
    end_ = end;
    winner_ = winner >= 0 && winner < n_ ? winner : -1;
}

void Race::decide() {
    if (n_ == 2) decide_two();
    else decide_many();
}

// More than two: from what is known now, every time, so the order it became
// known in does not matter.
void Race::decide_many() {
    end_ = End::Racing;
    winner_ = -1;
    int first = -1, level = 0;
    for (int p = 0; p < n_; ++p) {
        if (!p_[p].goal) continue;
        if (first < 0 || p_[p].goal_frame < p_[first].goal_frame) first = p, level = 1;
        else if (p_[p].goal_frame == p_[first].goal_frame) ++level;
    }
    if (first >= 0) {
        if (!settled(first)) return;
        end_ = level > 1 ? End::Tie : End::Goal;
        winner_ = level > 1 ? -1 : first;
        return;
    }
    const int in = still_in();
    if (in >= 2) return;
    if (in == 1) {
        end_ = End::LastIn;
        for (int p = 0; p < n_; ++p)
            if (in_it(p)) winner_ = p;
        return;
    }
    // Nobody is left: the last one out was the last one in the race, unless
    // they just went away.
    const std::vector<Standing> r = ranking();
    const Player& top = p_[r[0].player];
    const bool alone = r[1].place != r[0].place;
    end_ = alone && (top.loss != Loss::None || top.out) ? End::LastIn : End::NoWinner;
    winner_ = end_ == End::LastIn ? r[0].player : -1;
}

void Race::decide_two() {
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
    const Player& pl = player(p);
    return (pl.goal && pl.timed) || pl.out || pl.left || pl.loss != Loss::None;
}

bool Race::winner_done() const {
    if (winner_ >= 0) return done(winner_);
    if (n_ == 2 || end_ != End::Tie) return true;
    uint32_t first = UINT32_MAX;
    for (int p = 0; p < n_; ++p)
        if (p_[p].goal) first = std::min(first, p_[p].goal_frame);
    for (int p = 0; p < n_; ++p)
        if (p_[p].goal && p_[p].goal_frame == first && !done(p)) return false;
    return true;
}

bool Race::finished(const Rules& r, uint64_t since_ms) const {
    if (!decided()) return false;
    constexpr uint64_t kToRead = 3000, kAfterFirst = 10000;
    bool lost = false;
    for (int p = 0; p < n_; ++p) lost |= p_[p].loss != Loss::None;
    if (n_ == 2 && lost) return since_ms > kToRead;
    if (over()) return !lost || since_ms > kToRead;
    if (end_ == End::LastIn) {
        // One left, still on the way: after a surrender or a loss to a hit
        // that is the end of it; when the last of the others left or ran out
        // of level they go on to the goal, for their time.
        int last = -1;
        for (int p = 0; p < n_; ++p)
            if (dropped(p) && (last < 0 || dropped_at(p) >= dropped_at(last))) last = p;
        return last >= 0 && p_[last].loss != Loss::None && since_ms > kToRead;
    }
    switch (r.end) {
    case EndRule::FirstFinishes: return (winner_ >= 0 || n_ > 2) && winner_done();
    case EndRule::BothFinish: return false;
    default: return winner_done() && since_ms > kAfterFirst;
    }
}

bool Race::over() const {
    for (int p = 0; p < n_; ++p)
        if (!done(p)) return false;
    return true;
}

std::string Race::headline(const char* const* names) const {
    auto name = [names](int p) { return names ? std::string(names[p]) : "PLAYER " + std::to_string(p + 1); };
    const std::string w = winner_ >= 0 ? name(winner_) : std::string();
    const std::string l = n_ == 2 && winner_ >= 0 ? name(1 - winner_) : std::string();
    switch (end_) {
    case End::Racing: return "RACING";
    case End::Goal: return w + " WINS";
    case End::Tie: return "A DEAD HEAT";
    case End::OtherLeft: return w + " WINS - " + l + " LEFT";
    case End::OtherOut: return w + " WINS - " + l + " DID NOT FINISH";
    case End::NoWinner: return "NO WINNER";
    case End::Surrender: return w + " WINS - " + l + " SURRENDERED";
    case End::NoRings: return w + " WINS - " + l + " WAS HIT WITH NO RINGS";
    case End::LastIn: return w + " WINS - THE LAST ONE IN THE RACE";
    }
    return "";
}

std::string Race::time_text(int p) const {
    const Player& pl = player(p);
    if (pl.goal) return pl.timed ? stage_select::format_time(pl.time) : std::string("GOAL");
    if (pl.loss == Loss::Surrender) return "SURRENDERED";
    if (pl.loss == Loss::NoRings) return "NO RINGS";
    if (pl.left) return "LEFT";
    if (pl.out) return "DID NOT FINISH";
    return "--'--\"--";
}

int16_t mix(int own, int others) {
    if (!others) return int16_t(std::clamp(own, -32768, 32767));
    constexpr int kKnee = 24000, kRest = 32767 - kKnee;
    const int s = own + others, a = std::abs(s);
    if (a <= kKnee) return int16_t(s);
    const int over = a - kKnee;
    const int y = kKnee + int(int64_t(over) * kRest / (over + kRest));
    return int16_t(s < 0 ? -y : y);
}

std::string place_name(int place) {
    if (place <= 0) return "-";
    const int ten = place % 100 / 10, one = place % 10;
    const char* end = ten == 1 ? "TH" : one == 1 ? "ST" : one == 2 ? "ND" : one == 3 ? "RD" : "TH";
    return std::to_string(place) + end;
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

namespace {
// A grid for this many pictures: as many columns as rows, or one more.
void grid(int n, int& cols, int& rows) {
    cols = 1;
    while (cols * cols < n) ++cols;
    rows = (n + cols - 1) / cols;
}
} // namespace

Layout cells(Layout l, int players, float w, float h, float aspect, float gap, std::vector<Rect>& out) {
    if (players <= 1) {
        out.assign(1, Rect{0, 0, w, h});
        return l;
    }
    if (players == 2) {
        out.resize(2);
        return split(l, w, h, aspect, gap, out.data());
    }
    int cols = 0, rows = 0;
    grid(players, cols, rows);
    const float cw = std::max(0.0f, (w - gap * float(cols - 1)) / float(cols));
    const float ch = std::max(0.0f, (h - gap * float(rows - 1)) / float(rows));
    out.clear();
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) out.push_back({float(c) * (cw + gap), float(r) * (ch + gap), cw, ch});
    return l;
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
                        int cam_y, const std::string& name, const GameFont& font, const ghost::Placed* avoid,
                        size_t avoid_count) {
    ghost::Placed r;
    if (!f.visible || name.empty() || font.empty()) return r;
    constexpr int kPad = 2, kAbove = 3;
    const int w = font.width_of(name) + kPad * 2 - 1, h = GameFont::kSmallGlyphH + kPad * 2 - 1;
    // Over the middle of the leading character, above its head.
    const int cx = f.head_x + (f.cam_x - cam_x) + extra, top = f.head_y + (f.cam_y - cam_y);
    if (cx < 0 || cx >= width || top >= height || top + f.head_h <= 0 || w > width) return r;
    const int x0 = std::clamp(cx - w / 2, 0, width - w);
    int y0 = std::max(0, top - kAbove - h);
    // Side by side the names would hide each other: above the ones there, or
    // below them at the top edge.
    auto hides = [&](int y) {
        for (size_t i = 0; avoid && i < avoid_count; ++i) {
            const ghost::Placed& a = avoid[i];
            if (a.w > 0 && x0 < a.x + a.w && a.x < x0 + w && y < a.y + a.h + 1 && a.y < y + h + 1) return true;
        }
        return false;
    };
    if (hides(y0)) {
        int above = -1, below = INT_MAX;
        for (size_t i = 0; i < avoid_count; ++i) {
            const int up = avoid[i].y - h - 1, down = avoid[i].y + avoid[i].h + 1;
            if (avoid[i].w <= 0) continue;
            if (up >= 0 && up <= y0 && !hides(up)) above = std::max(above, up);
            if (down + h <= height && !hides(down)) below = std::min(below, down);
        }
        if (above < 0 && below == INT_MAX) return r;
        y0 = above >= 0 ? above : below;
    }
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

void compose(const Machine& own, const Characters& own_characters, const std::vector<const ghost::Frame*>& others,
             std::vector<uint32_t>& out) {
    out.assign(own.framebuffer, own.framebuffer + size_t(kScreenWidth) * size_t(kScreenHeight));
    int cx = 0, cy = 0;
    own_characters.camera(cx, cy);
    for (const ghost::Frame* f : others)
        if (f) ghost::compose(out.data(), kScreenWidth, own.fb_width, own.fb_height, own.fb_extra, *f, cx, cy);
}

void join(const std::vector<const uint32_t*>& pictures, const std::vector<int>& widths,
          const std::vector<int>& heights, int gap, std::vector<uint32_t>& out, int& out_w, int& out_h) {
    int cols = 0, rows = 0;
    grid(int(pictures.size()), cols, rows);
    int cw = 0, ch = 0;
    for (size_t i = 0; i < pictures.size(); ++i) cw = std::max(cw, widths[i]), ch = std::max(ch, heights[i]);
    out_w = cols * cw + (cols - 1) * gap;
    out_h = rows * ch + (rows - 1) * gap;
    out.assign(size_t(out_w) * size_t(out_h), 0xFF000000u);
    for (size_t i = 0; i < pictures.size(); ++i) {
        const int x0 = int(i) % cols * (cw + gap) + (cw - widths[i]) / 2;
        const int y0 = int(i) / cols * (ch + gap) + (ch - heights[i]) / 2;
        for (int y = 0; y < heights[i]; ++y)
            for (int x = 0; x < widths[i]; ++x)
                out[size_t(y0 + y) * size_t(out_w) + size_t(x0 + x)] =
                    0xFF000000u | pictures[i][size_t(y) * size_t(kScreenWidth) + size_t(x)];
    }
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
