// Issue #157: the saves archive of OPTIONS > SAVE DATA (frontend/save_transfer.h).
// Synthetic files only, so it needs no ROM.
#include "frontend/save_transfer.h"
#include "test_framework.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace chaotix;
namespace fs = std::filesystem;

namespace {

std::string temp_root(const char* name) {
    fs::path p = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p.generic_u8string() + "/";
}

void write(const std::string& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(fs::u8path(path).parent_path(), ec);
    std::ofstream(fs::u8path(path), std::ios::binary) << text;
}

std::string read(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

save_transfer::Entry entry(const std::string& path, const std::string& text) {
    return {path, std::vector<uint8_t>(text.begin(), text.end())};
}

} // namespace

TEST(save_transfer, round_trips_the_progress_folders_only) {
    const std::string root = temp_root("chaotix_save_transfer_a");
    write(root + "SaveData/chaotix_1234abcd.srm", std::string(0x8000, '\x5A'));
    write(root + "SaveData/achievements.ini", "[earned]\nfirst=1\n");
    write(root + "SaveData/chaotix_1234abcd.srm.tmp", "half written");
    write(root + "States/chaotix_1234abcd_1.state", "state");
    write(root + "Ghosts/1234abcd/1_1.ghost", "ghost");
    write(root + "Splits/1234abcd.splits", "splits");
    write(root + "Config/chaotix.ini", "settings stay on the device");
    write(root + "Game/chaotix.32x", "the game is never in it");

    std::vector<save_transfer::Entry> entries;
    std::string err;
    CHECK(save_transfer::collect(root, entries, &err));
    CHECK_EQ(entries.size(), size_t(5));
    const std::vector<uint8_t> zip = save_transfer::write_zip(entries, 0);

    std::vector<save_transfer::Entry> back;
    CHECK(save_transfer::read_zip(zip, back, &err));
    CHECK_EQ(back.size(), entries.size());
    for (size_t i = 0; i < back.size() && i < entries.size(); ++i) {
        CHECK_STR(back[i].path, entries[i].path);
        CHECK(back[i].data == entries[i].data);
    }
    bool has_ghost = false;
    for (const auto& e : back) {
        CHECK(e.path.rfind("Config/", 0) != 0);
        CHECK(e.path.rfind("Game/", 0) != 0);
        CHECK(e.path.find(".tmp") == std::string::npos);
        has_ghost = has_ghost || e.path == "Ghosts/1234abcd/1_1.ghost";
    }
    CHECK(has_ghost);
}

TEST(save_transfer, import_backs_up_what_it_replaces) {
    const std::string root = temp_root("chaotix_save_transfer_b");
    write(root + "SaveData/chaotix_1234abcd.srm", "mine");
    write(root + "States/keep.state", "untouched");
    const std::vector<save_transfer::Entry> entries = {entry("SaveData/chaotix_1234abcd.srm", "friend's"),
                                                       entry("Splits/1234abcd.splits", "new")};
    save_transfer::Summary sum;
    std::string err;
    CHECK(save_transfer::install(entries, root, "chaotix_1234abcd.srm", root + "Backups/now/", &sum, &err));
    CHECK_EQ(sum.files, 2);
    CHECK_EQ(sum.replaced, 1);
    CHECK(!sum.renamed_save);
    CHECK_STR(read(root + "SaveData/chaotix_1234abcd.srm"), "friend's");
    CHECK_STR(read(root + "Backups/now/SaveData/chaotix_1234abcd.srm"), "mine");
    CHECK_STR(read(root + "Splits/1234abcd.splits"), "new");
    CHECK_STR(read(root + "States/keep.state"), "untouched");
    CHECK(!fs::exists(fs::u8path(root + "SaveData/chaotix_1234abcd.srm.import")));
}

TEST(save_transfer, a_save_from_another_dump_is_installed_for_this_one) {
    const std::string root = temp_root("chaotix_save_transfer_c");
    const std::vector<save_transfer::Entry> entries = {entry("SaveData/chaotix_99999999.srm", "theirs")};
    save_transfer::Summary sum;
    std::string err;
    CHECK(save_transfer::install(entries, root, "chaotix_1234abcd.srm", root + "Backups/now/", &sum, &err));
    CHECK(sum.renamed_save);
    CHECK_STR(read(root + "SaveData/chaotix_1234abcd.srm"), "theirs");
    CHECK_STR(read(root + "SaveData/chaotix_99999999.srm"), "theirs");
}

TEST(save_transfer, a_failed_import_puts_everything_back) {
    const std::string root = temp_root("chaotix_save_transfer_d");
    write(root + "SaveData/a.srm", "mine");
    // States is a file, so no folder of that name can be made for the state:
    // the import fails after SaveData/a.srm was already replaced.
    write(root + "States", "in the way");
    const std::vector<save_transfer::Entry> entries = {entry("SaveData/a.srm", "theirs"),
                                                       entry("SaveData/new.srm", "new"),
                                                       entry("States/s.state", "x")};
    std::string err;
    CHECK(!save_transfer::install(entries, root, "", root + "Backups/now/", nullptr, &err));
    CHECK(err.find("left as they were") != std::string::npos);
    CHECK_STR(read(root + "SaveData/a.srm"), "mine");
    CHECK(!fs::exists(fs::u8path(root + "SaveData/new.srm")));
}

TEST(save_transfer, refuses_to_replace_a_folder) {
    const std::string root = temp_root("chaotix_save_transfer_g");
    std::error_code ec;
    fs::create_directories(fs::u8path(root + "States/blocked"), ec);
    std::string err;
    CHECK(!save_transfer::install({entry("States/blocked", "x")}, root, "", root + "Backups/now/", nullptr, &err));
    CHECK(fs::is_directory(fs::u8path(root + "States/blocked")));
}

TEST(save_transfer, the_same_name_twice_keeps_the_real_backup) {
    const std::string root = temp_root("chaotix_save_transfer_e");
    write(root + "SaveData/a.srm", "mine");
    // The very same name twice.
    const std::vector<save_transfer::Entry> entries = {entry("SaveData/a.srm", "first"),
                                                       entry("SaveData/a.srm", "second")};
    save_transfer::Summary sum;
    std::string err;
    CHECK(save_transfer::install(entries, root, "", root + "Backups/now/", &sum, &err));
    CHECK_EQ(sum.files, 1);
    CHECK_STR(read(root + "SaveData/a.srm"), "second");
    CHECK_STR(read(root + "Backups/now/SaveData/a.srm"), "mine");
}

TEST(save_transfer, never_writes_through_a_link) {
    const std::string root = temp_root("chaotix_save_transfer_f");
    const std::string elsewhere = temp_root("chaotix_save_transfer_f_elsewhere");
    std::error_code ec;
    fs::create_directory_symlink(fs::u8path(elsewhere), fs::u8path(root + "States"), ec);
    if (ec) return;  // Windows without the right to make links: nothing to check
    std::string err;
    CHECK(!save_transfer::install({entry("States/x.state", "x")}, root, "", root + "Backups/now/", nullptr, &err));
    CHECK(!fs::exists(fs::u8path(elsewhere + "x.state")));
}

TEST(save_transfer, names_differing_in_case_stay_two_where_they_are_two) {
    const std::string root = temp_root("chaotix_save_transfer_h");
    write(root + "SaveData/a.srm", "mine");
    const std::vector<save_transfer::Entry> entries = {entry("SaveData/a.srm", "small"),
                                                       entry("SaveData/A.srm", "big")};
    std::string err;
    CHECK(save_transfer::install(entries, root, "", root + "Backups/now/", nullptr, &err));
    // Either one file (Windows, macOS: the later wins) or two (Linux), and
    // the backup is the save from before the import either way.
    CHECK_STR(read(root + "Backups/now/SaveData/a.srm"), "mine");
    CHECK_STR(read(root + "SaveData/A.srm"), "big");
}

TEST(save_transfer, never_takes_names_an_import_writes_itself) {
    const std::vector<uint8_t> zip = save_transfer::write_zip(
        {entry("SaveData/a.srm", "x"), entry("SaveData/a.srm.import", "y"), entry("SaveData/b.tmp", "z")}, 0);
    std::vector<save_transfer::Entry> out;
    std::string err;
    CHECK(save_transfer::read_zip(zip, out, &err));
    CHECK_EQ(out.size(), size_t(1));
}

TEST(save_transfer, refuses_a_backup_folder_already_in_use) {
    const std::string root = temp_root("chaotix_save_transfer_i");
    write(root + "Backups/now/SaveData/a.srm", "an earlier import's backup");
    std::string err;
    CHECK(!save_transfer::install({entry("SaveData/a.srm", "x")}, root, "", root + "Backups/now/", nullptr, &err));
    CHECK_STR(read(root + "Backups/now/SaveData/a.srm"), "an earlier import's backup");
}

TEST(save_transfer, refuses_paths_that_leave_their_folder) {
    for (const char* bad : {"SaveData/../Game/chaotix.32x", "SaveData/a\\..\\b", "/SaveData/x", "SaveData//x",
                            "SaveData/C:x", "States/./x"}) {
        const std::vector<uint8_t> zip = save_transfer::write_zip({entry(bad, "x")}, 0);
        std::vector<save_transfer::Entry> out;
        std::string err;
        CHECK(!save_transfer::read_zip(zip, out, &err));
        CHECK(!err.empty());
    }
}

TEST(save_transfer, leaves_out_files_outside_the_folders) {
    const std::vector<uint8_t> zip =
        save_transfer::write_zip({entry("README.txt", "hello"), entry("Config/chaotix.ini", "x"),
                                  entry("SaveData/achievements.ini", "y")},
                                 0);
    std::vector<save_transfer::Entry> out;
    std::string err;
    CHECK(save_transfer::read_zip(zip, out, &err));
    CHECK_EQ(out.size(), size_t(1));
    if (!out.empty()) CHECK_STR(out[0].path, "SaveData/achievements.ini");
}

TEST(save_transfer, refuses_damaged_and_foreign_files) {
    std::vector<save_transfer::Entry> out;
    std::string err;
    CHECK(!save_transfer::read_zip({}, out, &err));
    const std::string text = "this is not an archive at all, just some words";
    CHECK(!save_transfer::read_zip(std::vector<uint8_t>(text.begin(), text.end()), out, &err));

    std::vector<uint8_t> zip = save_transfer::write_zip({entry("SaveData/a.srm", "abcdef")}, 0);
    // The data starts after the 30-byte local header and the name.
    zip[30 + 14] ^= 0xFF;
    CHECK(!save_transfer::read_zip(zip, out, &err));
    CHECK(err.find("damaged") != std::string::npos);

    // An archive with nothing in the progress folders.
    CHECK(!save_transfer::read_zip(save_transfer::write_zip({entry("notes.txt", "x")}, 0), out, &err));
}

TEST(save_transfer, file_name_has_the_date) {
    const std::string name = save_transfer::default_file_name(0);
    CHECK(name.rfind("ChaotixRecompiled-saves-19", 0) == 0);
    CHECK(name.size() > 4 && name.compare(name.size() - 4, 4, ".zip") == 0);
}
