// Issue #157: the player's progress as one file, to keep a copy of it, move
// it to another device or give it to a friend (OPTIONS > SAVE DATA).
//
// The file is an ordinary ZIP archive (stored, not compressed: saves are
// small, and that needs no compression library), so it can also be opened
// on a computer. It holds the folders of the user data directory that are
// progress rather than settings:
//
//   SaveData/  the cartridge's DATA slots (.srm), awards earned, last run
//   States/    save states
//   Ghosts/    TIME ATTACK ghosts
//   Splits/    speedrun best splits
//
// Config/ and ControllerMappings/ belong to the device and stay out of it.
// Importing writes the archive's files over the ones of the same name and
// keeps every file it replaces under Backups/<date and time>/ first.
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace chaotix::save_transfer {

// The folders an archive holds, in the order they are written.
const std::vector<std::string>& folders();

// Archives bigger than this are not a save: they are refused on import, and
// a user data directory holding more is not exported.
inline constexpr uint64_t kMaxBytes = 256ull * 1024 * 1024;
inline constexpr size_t kMaxFiles = 10000;

struct Entry {
    std::string path;  // "SaveData/chaotix_1234abcd.srm": '/' separated
    std::vector<uint8_t> data;
};

struct Summary {
    int files = 0;
    uint64_t bytes = 0;
    int replaced = 0;  // import: files that existed and were backed up first
    // import: the archive's DATA save was for another ROM image and was
    // installed under the name the one being played uses.
    bool renamed_save = false;
};

// "ChaotixRecompiled-saves-2026-11-29.zip".
std::string default_file_name(std::time_t now);

// Reads the progress folders under root (the user data directory, ending in
// '/') into entries. False only when something could not be read.
bool collect(const std::string& root, std::vector<Entry>& entries, std::string* error);

// The ZIP archive for entries.
std::vector<uint8_t> write_zip(const std::vector<Entry>& entries, std::time_t now);

// The files of a ZIP archive written by write_zip, or any other stored
// (uncompressed) ZIP. Files outside the progress folders are left out;
// a path that tries to leave its folder makes the whole archive refused.
bool read_zip(const std::vector<uint8_t>& zip, std::vector<Entry>& entries, std::string* error);

// Writes entries under root. srm_name is the DATA save's name for the ROM
// being played ("chaotix_1234abcd.srm"): when the archive has no save of
// that name but exactly one other, that one is installed under it as well,
// so a friend's save from another dump of the game still loads. Each file
// replaced is moved to backup_dir (ending in '/') first; on any failure
// everything is put back.
bool install(const std::vector<Entry>& entries, const std::string& root, const std::string& srm_name,
             const std::string& backup_dir, Summary* summary, std::string* error);

} // namespace chaotix::save_transfer
