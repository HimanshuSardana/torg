#include "store.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {

bool isHidden(const fs::path& p) {
    const std::string name = p.filename().string();
    return !name.empty() && name[0] == '.' && name != "." && name != "..";
}

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

long long mtimeOf(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return 0;
    // file_time_type's epoch is implementation-defined (not unix time), so
    // convert via its offset from the system clock epoch.
    const auto unixEpoch = fs::file_time_type::clock::now();
    const auto sysEpoch = std::chrono::system_clock::now();
    const auto offset = unixEpoch.time_since_epoch() - sysEpoch.time_since_epoch();
    const auto asSystem = t - offset;
    return static_cast<long long>(
        std::chrono::duration_cast<std::chrono::seconds>(asSystem.time_since_epoch()).count());
}

}  // namespace

namespace store {

std::string defaultRoot() {
    if (const char* env = std::getenv("NOTES_DIR"); env && *env) return env;
    if (const char* home = std::getenv("HOME"); home && *home)
        return (fs::path(home) / "notes").string();
    return "notes";
}

Store::Store(std::string root) : root_(std::move(root)) { ensureRoot(); }

void Store::ensureRoot() const {
    std::error_code ec;
    fs::create_directories(root_, ec);
    if (ec) throw std::runtime_error("cannot create notes dir " + root_ + ": " + ec.message());
}

std::string Store::folderPath(const std::string& folder) const {
    if (folder.empty()) return root_;
    return (fs::path(root_) / folder).string();
}

std::string Store::notePath(const std::string& folder, const std::string& stem) const {
    return (fs::path(folderPath(folder)) / (stem + ".md")).string();
}

std::string Store::exportPath(const std::string& folder, const std::string& stem) const {
    fs::path base = fs::path(root_) / "exports";
    if (!folder.empty()) base /= folder;
    return (base / stem).string();  // caller appends extension
}

bool Store::validName(const std::string& name, std::string& err) {
    if (trim(name).empty()) { err = "name is empty"; return false; }
    if (name == "." || name == "..") { err = "name cannot be . or .."; return false; }
    if (name == "exports") { err = "exports is reserved"; return false; }
    if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        err = "name cannot contain /";
        return false;
    }
    if (name.front() == '.') { err = "name cannot start with ."; return false; }
    for (unsigned char c : name) {
        if (c < 0x20) { err = "name has control characters"; return false; }
    }
    return true;
}

std::string Store::slugify(const std::string& title) {
    std::string out;
    bool lastDash = false;
    for (unsigned char c : title) {
        if (std::isalnum(c)) {
            out += static_cast<char>(std::tolower(c));
            lastDash = false;
        } else if ((c == ' ' || c == '-' || c == '_') && !out.empty() && !lastDash) {
            out += '-';
            lastDash = true;
        }
        // everything else dropped
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.empty()) out = "untitled";
    if (out.size() > 60) {
        out.resize(60);
        while (!out.empty() && out.back() == '-') out.pop_back();
    }
    return out;
}

std::vector<Folder> Store::folders() const {
    ensureRoot();
    std::vector<Folder> out;
    auto countNotes = [&](const fs::path& dir) {
        size_t n = 0;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!e.is_regular_file()) continue;
            if (e.path().extension() == ".md" && e.path().stem().string() != ".gitkeep")
                ++n;
        }
        return n;
    };
    out.push_back({"", root_, countNotes(root_)});
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root_, ec)) {
        if (ec) break;
        if (!e.is_directory() || isHidden(e.path())) continue;
        const std::string name = e.path().filename().string();
        if (name == "exports") continue;
        out.push_back({name, e.path().string(), countNotes(e.path())});
    }
    std::sort(out.begin() + 1, out.end(),
              [](const Folder& a, const Folder& b) { return lower(a.name) < lower(b.name); });
    return out;
}

std::vector<Note> Store::notes(const std::string& folder) const {
    const fs::path dir = folderPath(folder);
    std::vector<Note> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!e.is_regular_file()) continue;
        const fs::path p = e.path();
        if (p.extension() != ".md") continue;
        Note n;
        n.name = p.stem().string();
        n.folder = folder;
        n.path = p.string();
        n.updated = mtimeOf(p);
        n.title = titleOf(n);
        out.push_back(std::move(n));
    }
    std::sort(out.begin(), out.end(), [](const Note& a, const Note& b) {
        const std::string ta = lower(a.title), tb = lower(b.title);
        if (ta != tb) return ta < tb;
        return lower(a.name) < lower(b.name);
    });
    return out;
}

std::string Store::titleOf(const Note& note) const {
    std::ifstream in(note.path);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim(line);
        if (!t.empty() && t.rfind("# ", 0) == 0) return trim(t.substr(2));
        if (!t.empty() && t != "---") break;  // first content wins
    }
    return note.name;
}

std::string Store::readNote(const std::string& path) const {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool Store::createFolder(const std::string& name) {
    std::string err;
    if (!validName(name, err)) return false;
    const fs::path dir = fs::path(root_) / name;
    std::error_code ec;
    if (fs::exists(dir, ec)) return false;
    fs::create_directories(dir, ec);
    return !ec;
}

bool Store::removeFolder(const std::string& folder, bool recursive, std::string& err) {
    if (folder.empty()) { err = "cannot delete the root folder"; return false; }
    const fs::path dir = folderPath(folder);
    std::error_code ec;
    if (!fs::exists(dir, ec)) { err = "folder not found: " + folder; return false; }
    if (!recursive && !fs::is_empty(dir, ec)) {
        err = "folder not empty (use D to delete with contents)";
        return false;
    }
    fs::remove_all(dir, ec);
    if (ec) { err = ec.message(); return false; }
    return true;
}

bool Store::renameFolder(const std::string& folder, const std::string& newName, std::string& err) {
    if (folder.empty()) { err = "cannot rename the root folder"; return false; }
    if (!validName(newName, err)) return false;
    const fs::path src = folderPath(folder);
    const fs::path dst = fs::path(root_) / newName;
    std::error_code ec;
    if (!fs::exists(src, ec)) { err = "folder not found: " + folder; return false; }
    if (fs::exists(dst, ec)) { err = "folder exists: " + newName; return false; }
    fs::rename(src, dst, ec);
    if (ec) { err = ec.message(); return false; }
    return true;
}

std::string Store::createNote(const std::string& folder, const std::string& stem) {
    std::string err;
    if (!validName(stem, err)) return "";
    const std::string path = notePath(folder, stem);
    std::error_code ec;
    if (fs::exists(path, ec)) return "";
    std::ofstream out(path);
    if (!out) return "";
    // Stub a heading so the note never looks empty in the list.
    out << "# " << stem << "\n\n";
    return path;
}

bool Store::removeNote(const std::string& path, std::string& err) {
    std::error_code ec;
    if (!fs::remove(path, ec) || ec) { err = ec ? ec.message() : "note not found"; return false; }
    return true;
}

bool Store::renameNote(const std::string& folder, const std::string& oldStem,
                       const std::string& newStem, std::string& err) {
    if (!validName(newStem, err)) return false;
    const fs::path src = notePath(folder, oldStem);
    const fs::path dst = notePath(folder, newStem);
    std::error_code ec;
    if (!fs::exists(src, ec)) { err = "note not found: " + oldStem; return false; }
    if (fs::exists(dst, ec)) { err = "note exists: " + newStem; return false; }
    fs::rename(src, dst, ec);
    if (ec) { err = ec.message(); return false; }
    return true;
}

bool Store::writeNote(const std::string& folder, const std::string& stem,
                      const std::string& body, std::string& err) {
    const std::string path = notePath(folder, stem);
    std::ofstream out(path, std::ios::trunc);
    if (!out) { err = "cannot write " + path; return false; }
    out << body;
    if (!out) { err = "write failed: " + path; return false; }
    return true;
}

}  // namespace store
