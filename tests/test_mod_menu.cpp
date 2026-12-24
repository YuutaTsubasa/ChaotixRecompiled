// Mod packs in the settings and on OPTIONS > EXTRAS > MODS (issue #42).
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "frontend/config.h"
#include "platform/menu.h"
#include "runtime/mod_packs.h"
#include "test_framework.h"

using namespace chaotix;
namespace fs = std::filesystem;

namespace {

bool select_label(Menu& m, const std::string& label) {
    const SDL_Keycode step = m.page_name() == "main" ? SDLK_RIGHT : SDLK_DOWN;
    for (int i = 0; i < 64 && m.selected_label() != label; ++i) m.on_key(step);
    return m.selected_label() == label;
}

struct Fixture {
    Config cfg;
    Menu menu;
    std::vector<mod_packs::Pack> packs;
    int reloads = 0, changes = 0;

    Fixture() {
        cfg.set_defaults();
        std::vector<mod_packs::Pack> found(3);
        found[0].loose = true;
        found[0].textures = true;
        found[1].id = "Alpha";
        found[1].info.name = "Alpha Pack";
        found[1].info.version = "1.0";
        found[1].info.description = "Does a thing.";
        found[1].textures = true;
        found[2].id = "Beta";
        found[2].info.name = "Beta";
        found[2].patches = true;
        packs = mod_packs::arrange(found, cfg.mod_order);
        menu.bind(cfg);
        Menu::Hooks h;
        h.mod_packs = [this] { return &packs; };
        h.mods_changed = [this] { ++changes; };
        h.reload_mods = [this] { ++reloads; };
        h.mods_need_restart = [] { return false; };
        menu.set_hooks(std::move(h));
    }
};

} // namespace

TEST(mod_menu, the_order_is_kept_in_the_settings) {
    const std::string path = (fs::temp_directory_path() / "chaotix_mod_menu_config.ini").u8string();
    Config a;
    a.set_defaults();
    a.mod_order.order = {"Zh TW", "Alpha"};
    a.mod_order.disabled = {"Beta"};
    a.mod_order.loose = false;
    CHECK(a.save(path));
    Config b;
    CHECK(b.load(path));
    CHECK_STR(mod_packs::join_list(b.mod_order.order), "Zh TW, Alpha");
    CHECK_EQ(b.mod_order.disabled.size(), size_t(1));
    CHECK(b.mod_order.disabled.count("Beta") == 1);
    CHECK(!b.mod_order.loose);

    // A config from before packs: every pack on, the loose files too.
    std::ofstream(path, std::ios::trunc) << "[Mods]\nDumpGraphics = true\n";
    Config c;
    CHECK(c.load(path));
    CHECK(c.dump_graphics);
    CHECK(c.mod_order.order.empty() && c.mod_order.disabled.empty() && c.mod_order.loose);
}

TEST(mod_menu, extras_leads_to_the_mods_page) {
    Fixture f;
    CHECK(f.menu.show_page("extras"));
    CHECK(select_label(f.menu, "MODS"));
    CHECK_STR(f.menu.selected_value(), "3 ON");
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.menu.page_name(), "mods");
    CHECK_STR(f.menu.selected_label(), "LOOSE FILES");
    f.menu.on_key(SDLK_DOWN);
    CHECK_STR(f.menu.selected_label(), "ALPHA PACK");
    CHECK_STR(f.menu.selected_note(), "1.0");
}

TEST(mod_menu, left_right_switches_a_pack_and_leaving_applies_it) {
    Fixture f;
    CHECK(f.menu.show_page("mods"));
    CHECK(select_label(f.menu, "BETA"));
    CHECK_STR(f.menu.selected_value(), "ON");
    f.menu.on_key(SDLK_LEFT);
    CHECK_STR(f.menu.selected_value(), "OFF");
    CHECK(!f.packs[2].enabled);
    CHECK(f.cfg.mod_order.disabled.count("Beta") == 1);
    CHECK_EQ(f.changes, 1);
    CHECK_EQ(f.reloads, 0);  // not until the page is left
    f.menu.on_key(SDLK_ESCAPE);
    CHECK_STR(f.menu.page_name(), "extras");
    CHECK_EQ(f.reloads, 1);
    // Nothing changed since: leaving again reloads nothing.
    f.menu.on_key(SDLK_ESCAPE);
    CHECK_EQ(f.reloads, 1);
}

TEST(mod_menu, a_pack_page_moves_it_and_switches_it) {
    Fixture f;
    CHECK(f.menu.show_page("mods"));
    CHECK(select_label(f.menu, "BETA"));
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.menu.page_name(), "modinfo");
    CHECK(select_label(f.menu, "MOVE UP"));
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.packs[1].id, "Beta");
    CHECK_STR(mod_packs::join_list(f.cfg.mod_order.order), "Beta, Alpha");
    f.menu.on_key(SDLK_RETURN);  // already just under the loose files
    CHECK_STR(f.packs[1].id, "Beta");
    CHECK(select_label(f.menu, "ENABLED"));
    f.menu.on_key(SDLK_RIGHT);
    CHECK(!f.packs[1].enabled);
    CHECK(select_label(f.menu, "BACK"));
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.menu.page_name(), "mods");
    CHECK_STR(f.menu.selected_label(), "BETA");  // back on the pack it showed
    CHECK_EQ(f.reloads, 0);
    f.menu.close();
    CHECK_EQ(f.reloads, 1);
}

TEST(mod_menu, the_loose_files_stay_on_top) {
    Fixture f;
    CHECK(f.menu.show_page("mods"));
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.menu.page_name(), "modinfo");
    CHECK(!select_label(f.menu, "MOVE UP"));
    CHECK(select_label(f.menu, "ENABLED"));
    f.menu.on_key(SDLK_LEFT);
    CHECK(!f.cfg.mod_order.loose);
}

TEST(mod_menu, reload_mods_reads_the_folder_at_once) {
    Fixture f;
    CHECK(f.menu.show_page("mods"));
    CHECK(select_label(f.menu, "RELOAD MODS"));
    f.menu.on_key(SDLK_RETURN);
    CHECK_EQ(f.reloads, 1);
    CHECK_STR(f.menu.selected_label(), "RELOAD MODS");
}

TEST(mod_menu, built_in_mods_are_listed_with_their_author_and_kept) {
    // Issue #146: after the packs, under their own heading, off by default.
    Fixture f;
    f.packs = mod_packs::with_builtins(f.packs, f.cfg.mod_order);
    CHECK(f.menu.show_page("mods"));
    CHECK(select_label(f.menu, "CHAOS FORMS"));
    CHECK_STR(f.menu.selected_value(), "OFF");
    CHECK_STR(f.menu.selected_note(), "by mechasalesman");
    f.menu.on_key(SDLK_RIGHT);
    CHECK_STR(f.menu.selected_value(), "ON");
    CHECK(mod_packs::builtin_enabled(f.cfg.mod_order, mod_packs::kChaosForms));
    f.menu.on_key(SDLK_RETURN);
    CHECK_STR(f.menu.page_name(), "modinfo");
    CHECK(!select_label(f.menu, "MOVE UP"));  // built in: it has no place to move to

    const std::string path = (fs::temp_directory_path() / "chaotix_mod_menu_builtin.ini").u8string();
    CHECK(f.cfg.save(path));
    Config b;
    CHECK(b.load(path));
    CHECK(mod_packs::builtin_enabled(b.mod_order, mod_packs::kChaosForms));
    // A config from before built-in mods: all of them off.
    std::ofstream(path, std::ios::trunc) << "[Mods]\nLooseFiles = true\n";
    Config c;
    CHECK(c.load(path));
    CHECK(!mod_packs::builtin_enabled(c.mod_order, mod_packs::kChaosForms));
}

TEST(mod_menu, with_only_built_in_mods_the_page_starts_on_one) {
    // Issue #146: with no packs the page starts with the BUILT-IN MODS
    // heading, which is never the selection; back from a built-in mod's page
    // the selection is on that mod again, below the heading.
    Config cfg;
    cfg.set_defaults();
    std::vector<mod_packs::Pack> packs = mod_packs::with_builtins({}, cfg.mod_order);
    Menu m;
    m.bind(cfg);
    Menu::Hooks h;
    h.mod_packs = [&packs] { return &packs; };
    m.set_hooks(std::move(h));
    CHECK(m.show_page("mods"));
    CHECK_STR(m.selected_label(), "CHAOS FORMS");
    m.on_key(SDLK_RIGHT);
    CHECK_STR(m.selected_value(), "ON");
    m.on_key(SDLK_RETURN);
    CHECK_STR(m.page_name(), "modinfo");
    CHECK(select_label(m, "BACK"));
    m.on_key(SDLK_RETURN);
    CHECK_STR(m.page_name(), "mods");
    CHECK_STR(m.selected_label(), "CHAOS FORMS");
}

TEST(mod_menu, no_packs_says_so) {
    Config cfg;
    cfg.set_defaults();
    Menu m;
    m.bind(cfg);
    CHECK(m.show_page("mods"));
    CHECK_STR(m.selected_label(), "RELOAD MODS");
    m.on_key(SDLK_DOWN);
    CHECK_STR(m.selected_label(), "DUMP LEVELS");  // the note row is stepped over
    m.on_key(SDLK_DOWN);
    CHECK_STR(m.selected_label(), "BACK");
}

TEST(mod_menu, dump_levels_is_switched_on_the_mods_page) {
    // Issue #229: each level as it loads, written to Mods/Levels/Dump.
    Config cfg;
    cfg.set_defaults();
    CHECK(!cfg.dump_levels);
    Menu m;
    m.bind(cfg);
    CHECK(m.show_page("mods"));
    CHECK(select_label(m, "DUMP LEVELS"));
    m.on_key(SDLK_RIGHT);
    CHECK(cfg.dump_levels);
    m.on_key(SDLK_LEFT);
    CHECK(!cfg.dump_levels);
}
