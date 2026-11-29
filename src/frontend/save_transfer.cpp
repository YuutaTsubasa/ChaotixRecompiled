#include "frontend/save_transfer.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

namespace chaotix::save_transfer {

namespace fs = std::filesystem;

namespace {

uint32_t crc32(const uint8_t* p, size_t n) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void put16(std::vector<uint8_t>& o, uint32_t v) {
    o.push_back(uint8_t(v));
    o.push_back(uint8_t(v >> 8));
}
void put32(std::vector<uint8_t>& o, uint32_t v) {
    put16(o, v & 0xFFFF);
    put16(o, v >> 16);
}
uint32_t get16(const std::vector<uint8_t>& z, size_t at) { return uint32_t(z[at]) | uint32_t(z[at + 1]) << 8; }
uint32_t get32(const std::vector<uint8_t>& z, size_t at) { return get16(z, at) | get16(z, at + 2) << 16; }

bool fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

std::string folded(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool is_progress_folder(const std::string& name) {
    const auto& f = folders();
    return std::find(f.begin(), f.end(), name) != f.end();
}

// Whether path names a file inside a progress folder ("SaveData/a.srm"),
// without any part that could leave it. *outside is set for a file that is
// simply elsewhere in the archive (a README), which is left out.
bool safe_path(const std::string& path, bool* outside) {
    *outside = false;
    if (path.empty() || path.size() > 512 || path.front() == '/') return false;
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        const size_t slash = path.find('/', start);
        parts.push_back(path.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    for (const std::string& p : parts) {
        if (p.empty() || p == "." || p == "..") return false;
        for (const char c : p)
            if (c == '\\' || c == ':' || uint8_t(c) < 0x20) return false;
    }
    // Half-written files have these endings; an import writes its own
    // ".import" beside each file, so such a name is never taken from outside.
    const std::string last = folded(parts.back());
    const auto ends = [&](const char* tail) {
        const size_t n = std::char_traits<char>::length(tail);
        return last.size() >= n && last.compare(last.size() - n, n, tail) == 0;
    };
    if (parts.size() == 1 || !is_progress_folder(parts.front()) || ends(".import") || ends(".tmp")) {
        *outside = true;
        return true;
    }
    return parts.size() <= 4;
}

bool is_srm(const std::string& path) {
    return path.rfind("SaveData/", 0) == 0 && path.find('/', 9) == std::string::npos && path.size() > 13 &&
           path.compare(path.size() - 4, 4, ".srm") == 0;
}

bool write_file(const fs::path& target, const std::vector<uint8_t>& data, std::string* error) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    fs::path tmp = target;
    tmp += ".import";
    // Left over from an import cut short, or a link: removing it removes the
    // link itself, never what it points to.
    fs::remove(tmp, ec);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail(error, "cannot write " + tmp.u8string());
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        out.close();
        if (!out) {
            fs::remove(tmp, ec);
            return fail(error, "cannot write " + tmp.u8string());
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return fail(error, "cannot replace " + target.u8string() + ": " + ec.message());
    }
    return true;
}

} // namespace

const std::vector<std::string>& folders() {
    static const std::vector<std::string> f = {"SaveData", "States", "Ghosts", "Splits"};
    return f;
}

std::string default_file_name(std::time_t now) {
    char date[16] = "";
    if (const std::tm* t = std::localtime(&now)) std::strftime(date, sizeof date, "%Y-%m-%d", t);
    return std::string("ChaotixRecompiled-saves-") + date + ".zip";
}

bool collect(const std::string& root, std::vector<Entry>& entries, std::string* error) {
    entries.clear();
    uint64_t total = 0;
    for (const std::string& folder : folders()) {
        const fs::path dir = fs::u8path(root + folder);
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        std::vector<fs::path> files;
        for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_symlink(ec)) {
                if (it->is_directory(ec)) it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(ec)) continue;
            const std::string ext = it->path().extension().u8string();
            if (ext == ".tmp" || ext == ".import") continue;  // half-written files
            files.push_back(it->path());
        }
        if (ec) return fail(error, "cannot read " + dir.u8string() + ": " + ec.message());
        std::sort(files.begin(), files.end());
        for (const fs::path& file : files) {
            Entry e;
            e.path = folder + "/" + fs::relative(file, dir, ec).generic_u8string();
            bool outside = false;
            if (ec || !safe_path(e.path, &outside) || outside) continue;  // a name no archive can carry
            std::ifstream in(file, std::ios::binary);
            if (!in) return fail(error, "cannot read " + file.u8string());
            e.data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            // The archive as import will measure it: each file's two headers
            // (30 and 46 bytes, each with the name) and the 22-byte end.
            total += e.data.size() + 30 + 46 + 2 * e.path.size();
            if (total + 22 > kMaxBytes || entries.size() >= kMaxFiles)
                return fail(error, "the saves are too big to export (more than 256 MB)");
            entries.push_back(std::move(e));
        }
    }
    return true;
}

std::vector<uint8_t> write_zip(const std::vector<Entry>& entries, std::time_t now) {
    uint16_t dos_time = 0, dos_date = (1 << 5) | 1;  // 1980-01-01
    if (const std::tm* t = std::localtime(&now)) {
        dos_time = uint16_t(t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2);
        dos_date = uint16_t(std::max(0, t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday);
    }
    std::vector<uint8_t> out, central;
    for (const Entry& e : entries) {
        const uint32_t crc = crc32(e.data.data(), e.data.size());
        const uint32_t offset = uint32_t(out.size());
        auto header = [&](std::vector<uint8_t>& o, bool is_central) {
            put32(o, is_central ? 0x02014b50 : 0x04034b50);
            if (is_central) put16(o, 20);  // made by: MS-DOS / ZIP 2.0
            put16(o, 20);                   // needed to extract
            put16(o, 0x0800);               // names are UTF-8
            put16(o, 0);                    // stored
            put16(o, dos_time);
            put16(o, dos_date);
            put32(o, crc);
            put32(o, uint32_t(e.data.size()));
            put32(o, uint32_t(e.data.size()));
            put16(o, uint32_t(e.path.size()));
            put16(o, 0);  // extra field
            if (is_central) {
                put16(o, 0);  // comment
                put16(o, 0);  // disk
                put16(o, 0);  // internal attributes
                put32(o, 0);  // external attributes
                put32(o, offset);
            }
            o.insert(o.end(), e.path.begin(), e.path.end());
        };
        header(out, false);
        out.insert(out.end(), e.data.begin(), e.data.end());
        header(central, true);
    }
    const uint32_t central_at = uint32_t(out.size());
    out.insert(out.end(), central.begin(), central.end());
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, uint32_t(entries.size()));
    put16(out, uint32_t(entries.size()));
    put32(out, uint32_t(central.size()));
    put32(out, central_at);
    put16(out, 0);
    return out;
}

bool read_zip(const std::vector<uint8_t>& zip, std::vector<Entry>& entries, std::string* error) {
    entries.clear();
    const std::string not_saves = "This file is not a saves archive.";
    if (zip.size() < 22) return fail(error, not_saves);
    if (zip.size() > kMaxBytes) return fail(error, "This file is too big to be a saves archive.");
    // The end record is last, after a comment of up to 64 KiB.
    size_t end = std::string::npos;
    const size_t lowest = zip.size() > 22 + 0xFFFF ? zip.size() - 22 - 0xFFFF : 0;
    for (size_t at = zip.size() - 22 + 1; at-- > lowest;) {
        if (get32(zip, at) == 0x06054b50) { end = at; break; }
    }
    if (end == std::string::npos) return fail(error, not_saves);
    const uint32_t count = get16(zip, end + 10);
    const uint32_t central_size = get32(zip, end + 12);
    size_t at = get32(zip, end + 16);
    if (count == 0xFFFF || at == 0xFFFFFFFFu || uint64_t(at) + central_size > end)
        return fail(error, not_saves);
    if (count > kMaxFiles) return fail(error, "This archive holds too many files.");
    uint64_t total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (at + 46 > end || get32(zip, at) != 0x02014b50) return fail(error, not_saves);
        const uint32_t flags = get16(zip, at + 8), method = get16(zip, at + 10);
        const uint32_t crc = get32(zip, at + 16), packed = get32(zip, at + 20), size = get32(zip, at + 24);
        const uint32_t name_len = get16(zip, at + 28), extra_len = get16(zip, at + 30),
                       comment_len = get16(zip, at + 32);
        const uint32_t local = get32(zip, at + 42);
        if (at + 46 + name_len > end) return fail(error, not_saves);
        std::string name(zip.begin() + std::ptrdiff_t(at + 46), zip.begin() + std::ptrdiff_t(at + 46 + name_len));
        at += 46 + size_t(name_len) + extra_len + comment_len;
        if (!name.empty() && name.back() == '/') continue;  // a folder
        bool outside = false;
        if (!safe_path(name, &outside)) return fail(error, "This archive has a file named \"" + name + "\", which cannot be a save.");
        if (outside) continue;
        if (flags & 1) return fail(error, "This archive is encrypted.");
        if (method != 0 || packed != size)
            return fail(error, "This archive is compressed. Use a file made with EXPORT SAVES.");
        if (uint64_t(local) + 30 > zip.size() || get32(zip, local) != 0x04034b50) return fail(error, not_saves);
        const size_t data_at = size_t(local) + 30 + get16(zip, local + 26) + get16(zip, local + 28);
        if (uint64_t(data_at) + size > zip.size()) return fail(error, not_saves);
        total += size;
        if (total > kMaxBytes) return fail(error, "This archive is too big to be saves.");
        Entry e;
        e.path = std::move(name);
        e.data.assign(zip.begin() + std::ptrdiff_t(data_at), zip.begin() + std::ptrdiff_t(data_at + size));
        if (crc32(e.data.data(), e.data.size()) != crc) return fail(error, "This archive is damaged (" + e.path + ").");
        entries.push_back(std::move(e));
    }
    if (entries.empty()) return fail(error, "This archive has no saves in it.");
    return true;
}

bool install(const std::vector<Entry>& entries, const std::string& root, const std::string& srm_name,
             const std::string& backup_dir, Summary* summary, std::string* error) {
    Summary s;
    std::vector<const Entry*> todo;
    for (const Entry& e : entries) {
        bool outside = false;
        if (!safe_path(e.path, &outside)) return fail(error, "cannot import " + e.path);
        if (!outside) todo.push_back(&e);
    }
    if (todo.empty()) return fail(error, "This archive has no saves in it.");

    // A friend's DATA save from another dump of the game is named for that
    // dump's hash; install it under this one's too.
    Entry renamed;
    if (!srm_name.empty()) {
        const std::string wanted = "SaveData/" + srm_name;
        const Entry* only = nullptr;
        int srms = 0;
        bool has_wanted = false;
        for (const Entry* e : todo) {
            if (!is_srm(e->path)) continue;
            ++srms;
            only = e;
            has_wanted = has_wanted || e->path == wanted;
        }
        if (!has_wanted && srms == 1) {
            renamed.path = wanted;
            renamed.data = only->data;
            todo.push_back(&renamed);
            s.renamed_save = true;
        }
    }

    // The same name twice in an archive: the later one wins, written once, so
    // that the backup is of the file as it was before the import.
    std::vector<const Entry*> unique;
    for (const Entry* e : todo) {
        auto same = std::find_if(unique.begin(), unique.end(), [&](const Entry* u) { return u->path == e->path; });
        if (same != unique.end()) *same = e;
        else unique.push_back(e);
    }
    // Names that differ only in case are one file on Windows and macOS and
    // two on Linux and Android, so no import of them can be right on both.
    // The game never makes such names: an archive with them is refused.
    std::map<std::string, const Entry*> by_folded;
    for (const Entry* e : unique) {
        auto [at, fresh] = by_folded.emplace(folded(e->path), e);
        if (!fresh)
            return fail(error, "This archive has both " + at->second->path + " and " + e->path +
                                   ", which differ only in case.");
    }

    // Nothing is written through a link: a symbolic link or junction inside
    // the progress folders could point anywhere.
    std::error_code ec;
    // A fresh folder: anything in it was put there by this import.
    if (!fs::is_empty(fs::u8path(backup_dir), ec) && !ec)
        return fail(error, "the backup folder " + backup_dir + " is already in use");
    const fs::path base = fs::weakly_canonical(fs::u8path(root), ec);
    for (const Entry* e : unique) {
        fs::path at = fs::u8path(root);
        for (const fs::path& part : fs::u8path(e->path)) {
            at /= part;
            if (fs::is_symlink(fs::symlink_status(at, ec)))
                return fail(error, "cannot import " + e->path + ": " + at.u8string() + " is a link");
        }
        const fs::file_status st = fs::symlink_status(at, ec);
        if (fs::exists(st) && !fs::is_regular_file(st))
            return fail(error, "cannot import " + e->path + ": " + at.u8string() + " is not a file");
        const fs::path real = fs::weakly_canonical(fs::u8path(root + e->path), ec);
        const std::string inside = base.generic_u8string() + "/";
        if (!ec && !base.empty() && real.generic_u8string().rfind(inside, 0) != 0)
            return fail(error, "cannot import " + e->path + ": it leads outside " + base.u8string());
    }

    // An import is all or nothing. Each file it replaces is moved, not
    // copied, into the backup (the same disk, so it needs no room even when
    // the disk is full), and a file that cannot be written (a full disk, say)
    // has every file before it moved back.
    struct Written { fs::path target, keep; bool replaced; };
    std::vector<Written> written;
    auto undo = [&](const std::string& why) {
        bool clean = true;
        for (auto w = written.rbegin(); w != written.rend(); ++w) {
            std::error_code e1;
            fs::remove(w->target, e1);
            if (w->replaced) {
                fs::rename(w->keep, w->target, e1);
                clean = clean && !e1;
            }
        }
        return fail(error, why + (clean ? std::string("\n\nYour saves were left as they were.")
                                        : "\n\nSome saves could not be put back; the ones from before the import are in " +
                                              backup_dir));
    };
    for (const Entry* e : unique) {
        const fs::path target = fs::u8path(root + e->path);
        const fs::path keep = fs::u8path(backup_dir + e->path);
        const bool replaced = fs::exists(target, ec);
        if (replaced) {
            fs::create_directories(keep.parent_path(), ec);
            fs::rename(target, keep, ec);
            if (ec) return undo("cannot back up " + target.u8string() + ": " + ec.message());
            ++s.replaced;
        }
        written.push_back({target, keep, replaced});
        std::string why;
        if (!write_file(target, e->data, &why)) return undo(why);
        ++s.files;
        s.bytes += e->data.size();
    }
    if (summary) *summary = s;
    return true;
}

} // namespace chaotix::save_transfer
