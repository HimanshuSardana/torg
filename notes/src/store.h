#pragma once

#include <optional>
#include <string>
#include <vector>

struct Folder {
    std::string name;
    std::string path;
    size_t noteCount = 0;
};

struct Note {
    std::string name;  // file stem, e.g. "my-idea"
    std::string title;
    std::string path;
    std::string folder;  // folder name, "" for root notes
    std::optional<long long> updated;  // unix time
};

namespace store {

// Root for the note library: $NOTES_DIR, else ~/notes.
std::string defaultRoot();

class Store {
public:
    explicit Store(std::string root);

    const std::string& root() const { return root_; }

    std::vector<Folder> folders() const;  // sorted by name; always includes root (name "")
    std::vector<Note> notes(const std::string& folder) const;  // title asc, then name

    bool createFolder(const std::string& name);
    bool removeFolder(const std::string& folder, bool recursive, std::string& err);
    bool renameFolder(const std::string& folder, const std::string& newName, std::string& err);

    // Creates an empty note named stem in folder; returns its title-stem path, or "" if it exists.
    std::string createNote(const std::string& folder, const std::string& stem);
    bool removeNote(const std::string& path, std::string& err);
    bool renameNote(const std::string& folder, const std::string& oldStem,
                    const std::string& newStem, std::string& err);

    // Appends / replaces the whole file body. Title read back from first heading.
    bool writeNote(const std::string& folder, const std::string& stem,
                   const std::string& body, std::string& err);

    std::string readNote(const std::string& path) const;
    std::string titleOf(const Note& note) const;  // first "# " heading, else stem

    std::string folderPath(const std::string& folder) const;
    std::string notePath(const std::string& folder, const std::string& stem) const;
    std::string exportPath(const std::string& folder, const std::string& stem) const;

    // Validation / normalisation helpers (unit-tested).
    static bool validName(const std::string& name, std::string& err);
    static std::string slugify(const std::string& title);  // "My Idea!" -> "my-idea"

private:
    std::string root_;
    void ensureRoot() const;
};

}  // namespace store
