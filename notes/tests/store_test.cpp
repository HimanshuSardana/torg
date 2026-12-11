#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "store.h"

namespace fs = std::filesystem;

static std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::string s, line;
    while (std::getline(in, line)) s += line + "\n";
    return s;
}

int main() {
    auto root = (fs::temp_directory_path() / "notes-store-test").string();
    fs::remove_all(root);

    store::Store st(root);

    // Fresh root: one pseudo-folder for root notes, no notes.
    auto folders = st.folders();
    assert(folders.size() == 1);
    assert(folders[0].name.empty());
    assert(st.notes("").empty());

    // Create folder + notes, list sorted by title.
    assert(st.createFolder("work"));
    assert(st.createFolder("personal"));
    assert(!st.createFolder("work"));  // duplicate
    assert(!st.createFolder("exports"));  // reserved
    assert(!st.createFolder("a/b"));

    auto p1 = st.createNote("work", "standup");
    assert(!p1.empty());
    assert(fs::exists(p1));
    assert(st.createNote("work", "standup").empty());  // duplicate

    std::string err;
    assert(st.writeNote("work", "standup", "# Standup notes\n\nBody.\n", err));
    assert(st.writeNote("work", "retro", "# Retro\n\nBody.\n", err));
    assert(st.writeNote("", "scratch", "no heading here\n", err));

    auto work = st.notes("work");
    assert(work.size() == 2);
    assert(work[0].title == "Retro");   // title asc: Retro < Standup
    assert(work[1].title == "Standup notes");
    assert(work[0].name == "retro" && work[1].name == "standup");

    auto rootNotes = st.notes("");
    assert(rootNotes.size() == 1);
    assert(rootNotes[0].title == "scratch");  // falls back to stem

    // Folder counts.
    folders = st.folders();
    assert(folders.size() == 3);  // root, personal, work
    assert(folders[0].name.empty() && folders[0].noteCount == 1);
    // folders after root sorted case-insensitively by name
    assert(folders[1].name == "personal");
    assert(folders[2].name == "work" && folders[2].noteCount == 2);

    // Empty folder appears too.
    assert(st.createFolder("empty"));
    folders = st.folders();
    assert(folders.size() == 4);

    // Rename note + folder.
    assert(st.renameNote("work", "retro", "retrospective", err));
    assert(fs::exists(st.notePath("work", "retrospective")));
    assert(!st.renameNote("work", "nope", "x", err));
    assert(st.renameFolder("personal", "life", err));
    assert(fs::exists(st.folderPath("life")));

    // Delete: non-empty folder refused without recursive; note delete works.
    assert(!st.removeFolder("work", false, err));
    assert(st.removeNote(st.notePath("", "scratch"), err));
    assert(st.notes("").empty());
    assert(st.removeFolder("work", true, err));
    assert(!fs::exists(st.folderPath("work")));

    // readNote round-trip.
    auto p2 = st.createNote("life", "diary");
    assert(!p2.empty());
    assert(st.writeNote("life", "diary", "line1\nline2\n", err));
    assert(readFile(st.notePath("life", "diary")) == "line1\nline2\n");
    assert(st.readNote(st.notePath("life", "diary")) == "line1\nline2\n");

    // Slug + validation.
    assert(store::Store::slugify("My Idea!") == "my-idea");
    assert(store::Store::slugify("  Hello   World  ") == "hello-world");
    assert(store::Store::slugify("!!!") == "untitled");
    assert(store::Store::slugify("a_b-c d") == "a-b-c-d");
    assert(!store::Store::validName("", err));
    assert(!store::Store::validName("..", err));
    assert(!store::Store::validName(".hidden", err));
    assert(!store::Store::validName("a/b", err));
    assert(store::Store::validName("my-note", err));

    // Export path shape.
    assert(st.exportPath("", "diary").find("/exports/diary") != std::string::npos);
    assert(st.exportPath("life", "diary").find("/exports/life/diary") != std::string::npos);

    fs::remove_all(root);
    std::puts("store tests passed");
    return 0;
}
