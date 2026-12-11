#include "app.h"

#include <ncurses.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "editor.h"

namespace {

constexpr short kPairTitle = 1;
constexpr short kPairMeta = 2;
constexpr short kPairLink = 3;
constexpr short kPairAccent = 4;
constexpr short kPairOk = 5;
constexpr short kPairErr = 6;

constexpr int ctrlKey(char c) { return c & 0x1f; }
constexpr int kCtlLeft = KEY_MAX + 1;
constexpr int kCtlRight = KEY_MAX + 2;

const char kHelpFolders[] =
    " j/k move  a new folder  d delete  r rename  l open  ? help  q quit ";
const char kHelpNotes[] =
    " j/k move  a new note  d delete  r rename  e edit(nvim)  x export  h back  q quit ";
const char kHelpPreview[] =
    " j/k scroll  e edit  x export  h notes  ? help  q quit ";

std::string trim(const std::string& s) {
    auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
    auto b = std::find_if_not(s.begin(), s.end(), ws);
    auto e = b < s.end() ? std::find_if_not(s.rbegin(), s.rend(), ws).base() : b;
    return b < e ? std::string(b, e) : std::string();
}

std::string lowerCase(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string formatDate(const std::optional<long long>& ts) {
    if (!ts || *ts == 0) return {};
    const std::time_t t = static_cast<std::time_t>(*ts);
    std::tm tm{};
    if (!localtime_r(&t, &tm)) return {};
    char buf[16] = {};
    if (strftime(buf, sizeof(buf), "%Y-%m-%d", &tm) == 0) return {};
    return buf;
}

struct Panel {
    int top = 0, left = 0, height = 0, width = 0;
    int innerTop() const { return top + 1; }
    int innerLeft() const { return left + 1; }
    int innerRows() const { return height - 2; }
    int innerWidth() const { return width - 2; }
};

void drawPanel(const Panel& p, const std::string& title, bool focused, bool color) {
    if (p.height < 2 || p.width < 4) return;
    const int right = p.left + p.width - 1;
    const int bottom = p.top + p.height - 1;
    int border = focused ? A_BOLD : A_DIM;
    if (color) border |= COLOR_PAIR(kPairTitle);
    attron(border);
    mvhline(p.top, p.left + 1, ACS_HLINE, p.width - 2);
    mvhline(bottom, p.left + 1, ACS_HLINE, p.width - 2);
    mvvline(p.top + 1, p.left, ACS_VLINE, p.height - 2);
    mvvline(p.top + 1, right, ACS_VLINE, p.height - 2);
    mvaddch(p.top, p.left, ACS_ULCORNER);
    mvaddch(p.top, right, ACS_URCORNER);
    mvaddch(bottom, p.left, ACS_LLCORNER);
    mvaddch(bottom, right, ACS_LRCORNER);
    attroff(border);
    if (title.empty() || p.width <= 8) return;
    std::string label = " " + title + " ";
    const int room = p.width - 4;
    if (static_cast<int>(label.size()) > room) label.resize(static_cast<size_t>(room));
    int titleAttr = focused ? A_BOLD : A_DIM;
    if (color) titleAttr |= COLOR_PAIR(focused ? kPairAccent : kPairMeta);
    attron(titleAttr);
    mvaddnstr(p.top, p.left + 2, label.c_str(), room);
    attroff(titleAttr);
}

std::vector<std::string> splitLines(const std::string& body) {
    std::vector<std::string> lines;
    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    if (lines.empty()) lines.push_back("");
    return lines;
}

}  // namespace

App::App(std::string root) : store_(std::move(root)) {}

int App::pair(short slot) const { return color_ ? COLOR_PAIR(slot) : A_NORMAL; }

int App::leftWidth(int w) const {
    int left = std::max(18, w * leftPct_ / 100);
    if (left > w - 12) left = std::max(10, w / 2);
    return std::min(left, w - 4);
}

const Folder* App::currentFolder() const {
    if (folders_.empty() || folderSelected_ >= folders_.size()) return nullptr;
    return &folders_[folderSelected_];
}

const Note* App::currentNote() const {
    if (notes_.empty() || noteSelected_ >= notes_.size()) return nullptr;
    return &notes_[noteSelected_];
}

void App::run() {
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    set_escdelay(25);
    if (has_colors() && use_default_colors() == OK) {
        start_color();
        color_ = true;
        init_pair(kPairTitle, COLOR_CYAN, -1);
        init_pair(kPairMeta, COLOR_YELLOW, -1);
        init_pair(kPairLink, COLOR_BLUE, -1);
        init_pair(kPairAccent, COLOR_MAGENTA, -1);
        init_pair(kPairOk, COLOR_GREEN, -1);
        init_pair(kPairErr, COLOR_RED, -1);
    }
    define_key("\033[1;5D", kCtlLeft);
    define_key("\033[1;5C", kCtlRight);
    define_key("\033[5D", kCtlLeft);
    define_key("\033[5C", kCtlRight);

    reloadFolders();

    while (running_) {
        draw();
        const int ch = getch();
        status_.clear();
        statusError_ = false;
        handleKey(ch);
    }
    endwin();
}

void App::draw() {
    erase();
    int h = 0, w = 0;
    getmaxyx(stdscr, h, w);
    if (h < 4 || w < 30) {
        mvaddnstr(0, 0, "terminal too small", std::max(1, w - 1));
        refresh();
        return;
    }
    if (view_ == View::Folders) drawFolders(h, w);
    else drawNotes(h, w);

    if (mode_ == Mode::ExportPalette) drawExportPalette(h, w);
    else if (help_) drawHelp(h, w);
    else curs_set(0);
    refresh();
}

void App::drawFolders(int h, int w) {
    pair(kPairTitle);  // (silence unused warnings in some builds)
    const Panel panel{0, 0, h - 1, w};
    drawPanel(panel, "folders (" + std::to_string(folders_.size()) + ")", true, color_);

    const int rows = panel.innerRows();
    const int innerX = panel.innerLeft();
    const int innerW = panel.innerWidth();
    if (rows < 1 || innerW < 4) { drawStatus(h, w); return; }

    if (folders_.empty()) {
        attron(pair(kPairMeta));
        mvaddnstr(panel.innerTop(), innerX + 1, "No folders yet. Press 'a' to add one.", innerW - 2);
        attroff(pair(kPairMeta));
        drawStatus(h, w);
        return;
    }

    if (folderSelected_ < folderOffset_) folderOffset_ = folderSelected_;
    if (folderSelected_ >= folderOffset_ + static_cast<size_t>(rows))
        folderOffset_ = folderSelected_ - static_cast<size_t>(rows) + 1;

    for (int r = 0; r < rows; ++r) {
        const size_t i = folderOffset_ + static_cast<size_t>(r);
        if (i >= folders_.size()) break;
        const Folder& f = folders_[i];
        const std::string display = f.name.empty() ? std::string("(root)") : f.name;
        const std::string label = " " + display + "  (" + std::to_string(f.noteCount) + ")";
        const int y = panel.innerTop() + r;
        const bool sel = i == folderSelected_;
        const int attr = sel ? A_REVERSE : pair(kPairTitle);
        attron(attr);
        if (sel) mvhline(y, innerX, ' ', innerW);
        mvaddnstr(y, innerX, label.c_str(), innerW);
        attroff(attr);
    }
    drawStatus(h, w);
}

void App::drawNotes(int h, int w) {
    const int leftW = leftWidth(w);
    const Panel left{0, 0, h - 1, leftW};
    const Panel right{0, leftW, h - 1, w - leftW};

    const std::string folderTitle = currentFolderName_.empty() ? "(root)" : currentFolderName_;
    drawPanel(left, folderTitle + " (" + std::to_string(notes_.size()) + ")",
              pane_ == Pane::Notes, color_);
    const Note* n = currentNote();
    drawPanel(right, n ? n->title : " preview ", pane_ == Pane::Preview, color_);

    const int rows = left.innerRows();
    const int innerX = left.innerLeft();
    const int innerW = left.innerWidth();

    if (notes_.empty()) {
        if (rows >= 1 && innerW >= 4) {
            attron(pair(kPairMeta));
            mvaddnstr(left.innerTop(), innerX + 1,
                      "No notes yet. Press 'a' to create one.", innerW - 2);
            attroff(pair(kPairMeta));
        }
    } else if (rows >= 1 && innerW >= 4) {
        if (noteSelected_ < noteOffset_) noteOffset_ = noteSelected_;
        if (noteSelected_ >= noteOffset_ + static_cast<size_t>(rows))
            noteOffset_ = noteSelected_ - static_cast<size_t>(rows) + 1;

        const int selAttr = pane_ == Pane::Notes ? A_REVERSE : A_REVERSE | A_DIM;
        for (int r = 0; r < rows; ++r) {
            const size_t i = noteOffset_ + static_cast<size_t>(r);
            if (i >= notes_.size()) break;
            const Note& note = notes_[i];
            const std::string date = formatDate(note.updated);
            const int y = left.innerTop() + r;
            const bool sel = i == noteSelected_;
            if (sel) {
                attron(selAttr);
                mvhline(y, innerX, ' ', innerW);
                mvaddnstr(y, innerX, (" " + date + " " + note.title).c_str(), innerW);
                attroff(selAttr);
                continue;
            }
            mvaddnstr(y, innerX, " ", 1);
            attron(pair(kPairMeta));
            mvaddnstr(y, innerX + 1, date.c_str(), std::max(0, innerW - 2));
            attroff(pair(kPairMeta));
            const int titleX = innerX + 1 + static_cast<int>(date.size()) + 1;
            if (titleX < innerX + innerW) {
                attron(pair(kPairTitle));
                mvaddnstr(y, titleX, note.title.c_str(), innerX + innerW - titleX);
                attroff(pair(kPairTitle));
            }
        }
    }

    // Preview pane: raw markdown lines, headings dim-bold.
    const int top = right.innerTop();
    const int x = right.innerLeft();
    const int width = right.innerWidth();
    const int bottom = right.top + right.height - 1;
    if (width >= 2 && bottom - top >= 1) {
        if (!n) {
            attron(A_DIM);
            mvaddnstr(top, x, "Select a note.", width);
            attroff(A_DIM);
            previewMaxOffset_ = 0;
        } else {
            const std::string body = store_.readNote(n->path);
            const auto lines = splitLines(body);
            const int avail = bottom - top;
            previewMaxOffset_ = lines.size() > static_cast<size_t>(avail)
                                    ? lines.size() - static_cast<size_t>(avail)
                                    : 0;
            previewOffset_ = std::min(previewOffset_, previewMaxOffset_);
            int y = top;
            for (size_t i = previewOffset_; i < lines.size() && y < bottom; ++i, ++y) {
                const std::string& line = lines[i];
                int attr = A_NORMAL;
                if (line.rfind("# ", 0) == 0 || line == "#") attr = A_BOLD | pair(kPairAccent);
                else if (line.rfind("## ", 0) == 0 || line.rfind("### ", 0) == 0) attr = A_BOLD;
                else if (!line.empty() && line[0] == '-') attr = A_NORMAL;
                if (attr != A_NORMAL) attron(attr);
                mvaddnstr(y, x, line.c_str(), width);
                if (attr != A_NORMAL) attroff(attr);
            }
        }
    }

    drawStatus(h, w);
}

void App::drawStatus(int h, int w) {
    std::string line = status_;
    int attr = A_DIM;
    if (!status_.empty() && color_)
        attr = statusError_ ? A_BOLD | pair(kPairErr) : pair(kPairOk);
    if (line.empty()) {
        if (view_ == View::Folders) line = kHelpFolders;
        else line = pane_ == Pane::Notes ? kHelpNotes : kHelpPreview;
        attr = A_DIM;
    }
    attron(attr);
    mvaddnstr(h - 1, 0, line.c_str(), std::max(0, w - 1));
    attroff(attr);
}

void App::drawHelp(int h, int w) {
    const std::vector<std::string> lines = {
        "notes - folders, notes, nvim, export",
        "",
        "  j k g G        move / scroll the focused pane",
        "  h l Enter      folders <-> notes, notes <-> preview",
        "  a              new folder (folders) / new note (notes)",
        "  d              delete selected (confirm first)",
        "  D              delete folder with its notes",
        "  r              rename selected",
        "  e              edit note in nvim ($NOTES_EDITOR/$EDITOR)",
        "  x              export note: html / md / pdf (pandoc+typst)",
        "  C-Left/Right   resize the notes pane",
        "  /              search notes by title (in notes view)",
        "  ?              this help      q quit      Esc back",
    };
    const int boxW = std::min(w - 4, 72);
    const int boxH = static_cast<int>(lines.size()) + 2;
    const int x = std::max(0, (w - boxW) / 2);
    const int y = std::max(0, (h - boxH) / 2);
    drawPanel({y, x, boxH, boxW}, "help", true, color_);
    for (int r = 1; r < boxH - 1; ++r) mvhline(y + r, x + 1, ' ', boxW - 2);
    for (size_t i = 0; i < lines.size(); ++i)
        mvaddnstr(y + 1 + static_cast<int>(i), x + 2, lines[i].c_str(), std::max(0, boxW - 3));
}

void App::drawExportPalette(int h, int w) {
    static const ExportFormat kFormats[] = {ExportFormat::Html, ExportFormat::Markdown, ExportFormat::Pdf};
    const Note* n = currentNote();
    const int boxW = std::min(w - 4, 44);
    const int boxH = 3 + 3 + 2;
    const int x = std::max(0, (w - boxW) / 2);
    const int y = std::max(0, (h - boxH) / 2);
    const std::string title = n ? ("export " + n->name) : "export";
    drawPanel({y, x, boxH, boxW}, title, true, color_);
    for (int r = 1; r < boxH - 1; ++r) mvhline(y + r, x + 1, ' ', boxW - 2);

    int row = y + 1;
    attron(A_DIM);
    mvaddnstr(row++, x + 2, "Choose format (j/k, Enter):", std::max(0, boxW - 3));
    attroff(A_DIM);
    for (size_t i = 0; i < 3; ++i) {
        const ExportFormat f = kFormats[i];
        const bool sel = i == exportSelected_;
        const bool avail = exporter::available(f);
        std::string label = " ";
        label += exporter::label(f);
        if (!avail) label += "  (tool missing)";
        const int yy = y + 2 + static_cast<int>(i);
        if (sel) {
            attron(A_REVERSE);
            mvhline(yy, x + 1, ' ', boxW - 2);
            mvaddnstr(yy, x + 2, label.c_str(), std::max(0, boxW - 3));
            attroff(A_REVERSE);
        } else {
            mvaddnstr(yy, x + 2, label.c_str(), std::max(0, boxW - 3));
        }
    }
    attron(A_DIM);
    mvaddnstr(row + 3, x + 2, "Esc cancel", std::max(0, boxW - 3));
    attroff(A_DIM);
}

void App::handleKey(int ch) {
    if (mode_ == Mode::ExportPalette) { handleExportKey(ch); return; }
    if (help_) {
        if (ch == '?' || ch == 27 || ch == 'q') help_ = false;
        return;
    }
    if (ch == '?') { help_ = true; return; }
    if (ch == 'q') { running_ = false; return; }
    if (ch == kCtlLeft) { leftPct_ = std::max(15, leftPct_ - 5); return; }
    if (ch == kCtlRight) { leftPct_ = std::min(60, leftPct_ + 5); return; }

    if (view_ == View::Folders) handleFoldersKey(ch);
    else handleNotesKey(ch);
}

void App::handleFoldersKey(int ch) {
    const size_t n = folders_.size();
    switch (ch) {
        case 'j': case KEY_DOWN:
            if (n && folderSelected_ + 1 < n) ++folderSelected_;
            return;
        case 'k': case KEY_UP:
            if (n && folderSelected_ > 0) --folderSelected_;
            return;
        case 'g': case KEY_HOME:
            folderSelected_ = 0; return;
        case 'G': case KEY_END:
            if (n) folderSelected_ = n - 1;
            return;
        case ctrlKey('D'): case KEY_NPAGE:
            if (n) folderSelected_ = std::min(n - 1, folderSelected_ + 10);
            return;
        case ctrlKey('U'): case KEY_PPAGE:
            folderSelected_ = folderSelected_ >= 10 ? folderSelected_ - 10 : 0;
            return;
        case '/': {
            std::string q;
            if (prompt("Search folders: ", q)) {
                const std::string needle = lowerCase(q);
                for (size_t i = 0; i < folders_.size(); ++i) {
                    const std::string name = folders_[i].name.empty() ? "(root)" : folders_[i].name;
                    if (lowerCase(name).find(needle) != std::string::npos) {
                        folderSelected_ = i;
                        status_ = "Match: " + name;
                        return;
                    }
                }
                status_ = "No match: " + q;
                statusError_ = true;
            }
            return;
        }
        case 'a': newFolder(); return;
        case 'd': deleteFolder(); return;
        case 'D': {
            const Folder* f = currentFolder();
            if (!f || f->name.empty()) {
                status_ = "No folder selected.";
                statusError_ = true;
                return;
            }
            const std::string name = f->name;
            if (!confirm("Delete folder \"" + name + "\" and all its notes?")) {
                status_ = "Delete cancelled.";
                return;
            }
            std::string err;
            if (store_.removeFolder(name, true, err)) {
                reloadFolders();
                status_ = "Deleted folder: " + name;
            } else {
                status_ = "Delete failed: " + err;
                statusError_ = true;
            }
            return;
        }
        case 'r': renameFolderAction(); return;
        case 'l': case KEY_RIGHT: case '\n': case '\r': case KEY_ENTER:
            if (currentFolder()) openFolder(currentFolder()->name);
            return;
        case 27:
            running_ = false;
            return;
        default: return;
    }
}

void App::handleNotesKey(int ch) {
    // Preview pane gets scroll keys; Notes pane gets list keys. Shared keys below.
    if (pane_ == Pane::Preview) {
        switch (ch) {
            case 'j': case KEY_DOWN:
                if (previewOffset_ < previewMaxOffset_) ++previewOffset_;
                return;
            case 'k': case KEY_UP:
                if (previewOffset_ > 0) --previewOffset_;
                return;
            case 'g': case KEY_HOME:
                previewOffset_ = 0; return;
            case 'G': case KEY_END:
                previewOffset_ = previewMaxOffset_;
                return;
            case ctrlKey('D'): case KEY_NPAGE:
                previewOffset_ = std::min(previewMaxOffset_, previewOffset_ + 10);
                return;
            case ctrlKey('U'): case KEY_PPAGE:
                previewOffset_ = previewOffset_ >= 10 ? previewOffset_ - 10 : 0;
                return;
            case 'h': case KEY_LEFT: case 27:
                pane_ = Pane::Notes;
                return;
            case 'e': openInEditorKey(); return;
            case 'x': mode_ = Mode::ExportPalette; exportSelected_ = 0; return;
            case 'q': running_ = false; return;
            default: return;
        }
    }

    switch (ch) {
        case 'j': case KEY_DOWN:
            if (!notes_.empty() && noteSelected_ + 1 < notes_.size()) {
                ++noteSelected_; previewOffset_ = 0;
            }
            return;
        case 'k': case KEY_UP:
            if (noteSelected_ > 0) { --noteSelected_; previewOffset_ = 0; }
            return;
        case 'g': case KEY_HOME:
            noteSelected_ = 0; previewOffset_ = 0; return;
        case 'G': case KEY_END:
            if (!notes_.empty()) noteSelected_ = notes_.size() - 1;
            previewOffset_ = 0;
            return;
        case ctrlKey('D'): case KEY_NPAGE:
            if (!notes_.empty())
                noteSelected_ = std::min(notes_.size() - 1, noteSelected_ + 10);
            previewOffset_ = 0;
            return;
        case ctrlKey('U'): case KEY_PPAGE:
            noteSelected_ = noteSelected_ >= 10 ? noteSelected_ - 10 : 0;
            previewOffset_ = 0;
            return;
        case '/': {
            std::string q;
            if (prompt("Search notes: ", q)) {
                const std::string needle = lowerCase(q);
                for (size_t i = 0; i < notes_.size(); ++i) {
                    if (lowerCase(notes_[i].title).find(needle) != std::string::npos ||
                        lowerCase(notes_[i].name).find(needle) != std::string::npos) {
                        noteSelected_ = i;
                        previewOffset_ = 0;
                        status_ = "Match: " + notes_[i].title;
                        return;
                    }
                }
                status_ = "No match: " + q;
                statusError_ = true;
            }
            return;
        }
        case 'a': newNote(); return;
        case 'd': deleteNote(); return;
        case 'r': renameNoteAction(); return;
        case 'e': openInEditorKey(); return;
        case 'x': mode_ = Mode::ExportPalette; exportSelected_ = 0; return;
        case 'l': case KEY_RIGHT: case '\n': case '\r': case KEY_ENTER:
            if (currentNote()) pane_ = Pane::Preview;
            return;
        case 'h': case KEY_LEFT: case 27:
            backToFolders();
            return;
        default: return;
    }
}

void App::handleExportKey(int ch) {
    switch (ch) {
        case 27:
            mode_ = Mode::Normal;
            status_ = "Export cancelled.";
            return;
        case 'j': case KEY_DOWN:
            if (exportSelected_ + 1 < 3) ++exportSelected_;
            return;
        case 'k': case KEY_UP:
            if (exportSelected_ > 0) --exportSelected_;
            return;
        case '\n': case '\r': case KEY_ENTER: {
            static const ExportFormat kFormats[] = {ExportFormat::Html, ExportFormat::Markdown, ExportFormat::Pdf};
            mode_ = Mode::Normal;
            exportCurrent(kFormats[exportSelected_]);
            return;
        }
        default: return;
    }
}

void App::reloadFolders() {
    const std::string keep = currentFolder() ? currentFolder()->name : std::string("\x01none");
    folders_ = store_.folders();
    if (folders_.empty()) { folderSelected_ = 0; return; }
    for (size_t i = 0; i < folders_.size(); ++i) {
        if (folders_[i].name == keep) { folderSelected_ = i; return; }
    }
    folderSelected_ = std::min(folderSelected_, folders_.size() - 1);
}

void App::reloadNotes() {
    // Cheap refresh: re-read directory. Keep selection by stem if possible.
    const std::string keepStem = currentNote() ? currentNote()->name : std::string();
    const size_t oldSel = noteSelected_;
    notes_ = store_.notes(currentFolderName_);
    if (notes_.empty()) { noteSelected_ = 0; previewOffset_ = 0; return; }
    for (size_t i = 0; i < notes_.size(); ++i) {
        if (notes_[i].name == keepStem) { noteSelected_ = i; return; }
    }
    noteSelected_ = std::min(oldSel, notes_.size() - 1);
}

void App::openFolder(const std::string& folder) {
    currentFolderName_ = folder;
    view_ = View::Notes;
    pane_ = Pane::Notes;
    noteSelected_ = 0;
    noteOffset_ = 0;
    previewOffset_ = 0;
    reloadNotes();
}

void App::backToFolders() {
    view_ = View::Folders;
    pane_ = Pane::Notes;
    reloadFolders();
    // Re-select the folder we came from.
    for (size_t i = 0; i < folders_.size(); ++i) {
        if (folders_[i].name == currentFolderName_) { folderSelected_ = i; break; }
    }
}

void App::newFolder() {
    std::string name;
    if (!prompt("New folder: ", name)) { status_ = "Cancelled."; return; }
    std::string err;
    if (!store::Store::validName(name, err)) {
        status_ = "Invalid folder name: " + err;
        statusError_ = true;
        return;
    }
    if (!store_.createFolder(name)) {
        status_ = "Could not create folder (exists?): " + name;
        statusError_ = true;
        return;
    }
    reloadFolders();
    for (size_t i = 0; i < folders_.size(); ++i)
        if (folders_[i].name == name) folderSelected_ = i;
    status_ = "Created folder: " + name;
}

void App::deleteFolder() {
    const Folder* f = currentFolder();
    if (!f) { status_ = "No folder selected."; statusError_ = true; return; }
    if (f->name.empty()) {
        status_ = "Cannot delete the root folder.";
        statusError_ = true;
        return;
    }
    const std::string name = f->name;
    if (!confirm("Delete folder \"" + name + "\"?")) { status_ = "Delete cancelled."; return; }
    std::string err;
    if (store_.removeFolder(name, false, err)) {
        reloadFolders();
        status_ = "Deleted folder: " + name;
    } else {
        status_ = "Delete failed: " + err + " (D deletes with contents)";
        statusError_ = true;
    }
}

void App::renameFolderAction() {
    const Folder* f = currentFolder();
    if (!f || f->name.empty()) {
        status_ = "No folder to rename.";
        statusError_ = true;
        return;
    }
    const std::string oldName = f->name;
    std::string neu;
    if (!promptPrefilled("Rename folder to: ", oldName, neu)) { status_ = "Cancelled."; return; }
    std::string err;
    if (store_.renameFolder(oldName, neu, err)) {
        reloadFolders();
        for (size_t i = 0; i < folders_.size(); ++i)
            if (folders_[i].name == neu) folderSelected_ = i;
        status_ = "Renamed folder: " + oldName + " -> " + neu;
    } else {
        status_ = "Rename failed: " + err;
        statusError_ = true;
    }
}

void App::newNote() {
    std::string title;
    if (!prompt("New note title: ", title)) { status_ = "Cancelled."; return; }
    const std::string stem = store::Store::slugify(title);
    const std::string path = store_.createNote(currentFolderName_, stem);
    if (path.empty()) {
        status_ = "Could not create note (exists?): " + stem;
        statusError_ = true;
        return;
    }
    reloadNotes();
    for (size_t i = 0; i < notes_.size(); ++i)
        if (notes_[i].name == stem) noteSelected_ = i;
    status_ = "Created note: " + stem + " (press e to edit)";
    reloadFolders();
}

void App::deleteNote() {
    const Note* n = currentNote();
    if (!n) { status_ = "No note selected."; statusError_ = true; return; }
    const std::string path = n->path;
    const std::string label = n->title;
    if (!confirm("Delete note \"" + label + "\"?")) { status_ = "Delete cancelled."; return; }
    std::string err;
    if (store_.removeNote(path, err)) {
        reloadNotes();
        reloadFolders();
        status_ = "Deleted note: " + label;
    } else {
        status_ = "Delete failed: " + err;
        statusError_ = true;
    }
}

void App::renameNoteAction() {
    const Note* n = currentNote();
    if (!n) { status_ = "No note selected."; statusError_ = true; return; }
    const std::string oldStem = n->name;
    std::string neu;
    if (!promptPrefilled("Rename note to: ", oldStem, neu)) { status_ = "Cancelled."; return; }
    const std::string newStem = store::Store::slugify(neu);
    std::string err;
    if (store_.renameNote(currentFolderName_, oldStem, newStem, err)) {
        reloadNotes();
        for (size_t i = 0; i < notes_.size(); ++i)
            if (notes_[i].name == newStem) noteSelected_ = i;
        status_ = "Renamed note: " + oldStem + " -> " + newStem;
    } else {
        status_ = "Rename failed: " + err;
        statusError_ = true;
    }
}

void App::openInEditorKey() {
    const Note* n = currentNote();
    if (!n) { status_ = "No note selected."; statusError_ = true; return; }
    const std::string path = n->path;
    const std::string ed = editor::preferred();

    // Hand the terminal to the editor.
    endwin();
    const bool ok = editor::openInEditor(path, ed);
    // Re-enter curses.
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    set_escdelay(25);
    if (color_) {
        // pairs survive endwin/initscr in most terminfo impls; re-init to be safe
        start_color();
        init_pair(kPairTitle, COLOR_CYAN, -1);
        init_pair(kPairMeta, COLOR_YELLOW, -1);
        init_pair(kPairLink, COLOR_BLUE, -1);
        init_pair(kPairAccent, COLOR_MAGENTA, -1);
        init_pair(kPairOk, COLOR_GREEN, -1);
        init_pair(kPairErr, COLOR_RED, -1);
    }
    define_key("\033[1;5D", kCtlLeft);
    define_key("\033[1;5C", kCtlRight);
    define_key("\033[5D", kCtlLeft);
    define_key("\033[5C", kCtlRight);
    clearok(stdscr, TRUE);

    reloadNotes();
    reloadFolders();
    status_ = ok ? ("Edited: " + path) : ("Editor exited with error: " + ed);
    statusError_ = !ok;
}

void App::exportCurrent(ExportFormat fmt) {
    const Note* n = currentNote();
    if (!n) { status_ = "No note selected."; statusError_ = true; return; }
    const std::string src = n->path;
    const std::string destBase = store_.exportPath(currentFolderName_, n->name);
    const std::string dest = destBase + "." + exporter::extension(fmt);

    if (!exporter::available(fmt)) {
        status_ = std::string("Export to ") + exporter::label(fmt) + " unavailable (missing pandoc/typst).";
        statusError_ = true;
        return;
    }

    status_ = "Exporting to " + dest + " ...";
    draw();
    try {
        exporter::exportNote(src, dest, fmt);
        status_ = "Exported: " + dest;
    } catch (const std::exception& e) {
        status_ = std::string("Export failed: ") + e.what();
        statusError_ = true;
    }
}

bool App::prompt(const char* label, std::string& out) {
    return promptPrefilled(label, "", out);
}

bool App::promptPrefilled(const char* label, const std::string& initial, std::string& out) {
    int h = 0, w = 0;
    getmaxyx(stdscr, h, w);
    move(h - 1, 0);
    clrtoeol();
    attron(A_BOLD);
    addnstr(label, w - 1);
    attroff(A_BOLD);
    if (!initial.empty()) addnstr(initial.c_str(), std::max(0, w - getcurx(stdscr) - 1));
    refresh();

    char buf[1024] = {};
    // Seed the buffer via getnstr fallback: ncurses getnstr doesn't prefill,
    // so we emulate by reading with echo and starting from initial on empty.
    const int room = std::max(1, w - getcurx(stdscr) - 1);
    const int limit = std::min<int>(static_cast<int>(sizeof(buf)) - 1, room);
    curs_set(1);
    echo();
    const int rc = getnstr(buf, limit);
    noecho();
    curs_set(0);
    std::string got = rc == OK ? trim(buf) : "";
    if (got.empty() && !initial.empty() && rc == OK) got = initial;
    out = got;
    return !out.empty();
}

bool App::confirm(const std::string& question) {
    int h = 0, w = 0;
    getmaxyx(stdscr, h, w);
    move(h - 1, 0);
    clrtoeol();
    attron(A_BOLD);
    addnstr((question + " (y/N) ").c_str(), w - 1);
    attroff(A_BOLD);
    refresh();
    const int ch = getch();
    return ch == 'y' || ch == 'Y';
}
