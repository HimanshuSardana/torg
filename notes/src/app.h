#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "exporter.h"
#include "store.h"

enum class View { Folders, Notes };
enum class Pane { Notes, Preview };
enum class Mode { Normal, ExportPalette };

class App {
public:
    explicit App(std::string root);
    void run();

private:
    void draw();
    void drawFolders(int h, int w);
    void drawNotes(int h, int w);
    void drawHelp(int h, int w);
    void drawStatus(int h, int w);
    void drawExportPalette(int h, int w);

    void handleKey(int ch);
    void handleFoldersKey(int ch);
    void handleNotesKey(int ch);
    void handleExportKey(int ch);

    void reloadFolders();
    void reloadNotes();
    void openFolder(const std::string& folder);
    void backToFolders();

    const Folder* currentFolder() const;
    const Note* currentNote() const;

    void newFolder();
    void deleteFolder();
    void renameFolderAction();
    void newNote();
    void deleteNote();
    void renameNoteAction();
    void openInEditorKey();
    void exportCurrent(ExportFormat fmt);

    bool prompt(const char* label, std::string& out);
    bool promptPrefilled(const char* label, const std::string& initial, std::string& out);
    bool confirm(const std::string& question);
    int pair(short slot) const;
    int leftWidth(int w) const;

    store::Store store_;
    std::vector<Folder> folders_;
    std::vector<Note> notes_;
    std::string currentFolderName_;

    View view_ = View::Folders;
    Pane pane_ = Pane::Notes;
    Mode mode_ = Mode::Normal;

    size_t folderSelected_ = 0;
    size_t folderOffset_ = 0;
    size_t noteSelected_ = 0;
    size_t noteOffset_ = 0;
    size_t previewOffset_ = 0;
    size_t previewMaxOffset_ = 0;

    int leftPct_ = 25;
    size_t exportSelected_ = 0;
    bool help_ = false;
    bool running_ = true;
    bool color_ = false;
    bool statusError_ = false;
    std::string status_;
};
