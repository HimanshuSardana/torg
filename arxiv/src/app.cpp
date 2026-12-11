#include "app.h"

#include <ncurses.h>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <filesystem>
#include <sstream>
#include <stdexcept>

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

const char kHelpResults[] =
    " / search  j/k move  l detail  d download  o open  n/N page  t sort  ? help  q quit ";
const char kHelpDetail[] =
    " j/k scroll  h results  d download  o open  g/G top/bottom  q quit ";

std::string trim(const std::string& s) {
    auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
    auto b = std::find_if_not(s.begin(), s.end(), ws);
    auto e = b < s.end() ? std::find_if_not(s.rbegin(), s.rend(), ws).base() : b;
    return b < e ? std::string(b, e) : std::string();
}

std::string join(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (const auto& p : parts) {
        if (!out.empty())
            out += sep;
        out += p;
    }
    return out;
}

int codepointLen(unsigned char c) {
    if (c < 0x80)
        return 1;
    if ((c & 0xE0) == 0xC0)
        return 2;
    if ((c & 0xF0) == 0xE0)
        return 3;
    if ((c & 0xF8) == 0xF0)
        return 4;
    return 1;
}

int displayWidth(const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        i += static_cast<size_t>(codepointLen(static_cast<unsigned char>(s[i])));
        ++w;
    }
    return w;
}

struct Panel {
    int top = 0, left = 0, height = 0, width = 0;
    int innerTop() const { return top + 1; }
    int innerLeft() const { return left + 1; }
    int innerRows() const { return height - 2; }
    int innerWidth() const { return width - 2; }
};

void drawPanel(const Panel& p, const std::string& title, bool focused, bool color) {
    if (p.height < 2 || p.width < 4)
        return;
    const int right = p.left + p.width - 1;
    const int bottom = p.top + p.height - 1;
    int border = focused ? A_BOLD : A_DIM;
    if (color)
        border |= COLOR_PAIR(kPairTitle);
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
    if (title.empty() || p.width <= 8)
        return;
    std::string label = " " + title + " ";
    const int room = p.width - 4;
    if (static_cast<int>(label.size()) > room)
        label.resize(static_cast<size_t>(room));
    int titleAttr = focused ? A_BOLD : A_DIM;
    if (color)
        titleAttr |= COLOR_PAIR(focused ? kPairAccent : kPairMeta);
    attron(titleAttr);
    mvaddnstr(p.top, p.left + 2, label.c_str(), room);
    attroff(titleAttr);
}

bool launchOpener(const std::string& url) {
    static const bool reaping = [] {
        std::signal(SIGCHLD, SIG_IGN);
        return true;
    }();
    (void)reaping;
    const char* override = std::getenv("TORG_OPENER");
    std::vector<std::string> commands;
    if (override && *override)
        commands.emplace_back(override);
    commands.emplace_back("xdg-open");
    commands.emplace_back("open");
    commands.emplace_back("sensible-browser");
    const pid_t pid = fork();
    if (pid < 0)
        return false;
    if (pid == 0) {
        setsid();
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
        }
        for (const auto& cmd : commands)
            execlp(cmd.c_str(), cmd.c_str(), url.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    return true;
}

}  // namespace

App::App(std::string initialQuery, std::string downloadDir)
    : query_(std::move(initialQuery)), downloadDir_(std::move(downloadDir)) {}

int App::pair(short slot) const { return color_ ? COLOR_PAIR(slot) : A_NORMAL; }

const char* App::sortLabel() const {
    switch (sortBy_) {
        case SortBy::Relevance: return "relevance";
        case SortBy::LastUpdated: return "last updated";
        case SortBy::SubmittedDate: return "submitted";
    }
    return "relevance";
}

int App::leftWidth(int w) const {
    return std::max(12, std::min(w - 12, w * leftPct_ / 100));
}

std::string App::localPath(const Paper& p) const {
    return (std::filesystem::path(downloadDir_) / arxiv::fileNameFor(p)).string();
}

bool App::isDownloaded(const Paper& p) const {
    std::error_code ec;
    return std::filesystem::exists(localPath(p), ec);
}

const Paper* App::current() const {
    if (papers_.empty() || selected_ >= papers_.size())
        return nullptr;
    return &papers_[selected_];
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

    if (!query_.empty()) {
        draw();
        doSearch(0);
    }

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
    drawResults(h, w);
    if (help_)
        drawHelp(h, w);
    else
        curs_set(0);
    refresh();
}

void App::drawResults(int h, int w) {
    const int leftW = leftWidth(w);
    const Panel left{0, 0, h - 1, leftW};
    const Panel right{0, leftW, h - 1, w - leftW};

    std::string leftTitle = query_.empty() ? "results" : "results: " + query_;
    leftTitle += std::string(" (") + sortLabel() + ", page " + std::to_string(page_ + 1) + ")";
    drawPanel(left, leftTitle, pane_ == Pane::Results, color_);
    const Paper* p = current();
    drawPanel(right, p ? p->title : "detail", pane_ == Pane::Detail, color_);

    const int rows = left.innerRows();
    const int innerX = left.innerLeft();
    const int innerW = left.innerWidth();
    if (papers_.empty()) {
        attron(pair(kPairMeta));
        mvaddnstr(left.innerTop(), innerX + 1,
                  query_.empty() ? "Press / to search arXiv." : "No results on this page.",
                  std::max(0, innerW - 2));
        attroff(pair(kPairMeta));
    } else if (rows >= 1 && innerW >= 4) {
        if (selected_ < offset_)
            offset_ = selected_;
        if (selected_ >= offset_ + static_cast<size_t>(rows))
            offset_ = selected_ - static_cast<size_t>(rows) + 1;
        const int selAttr = pane_ == Pane::Results ? A_REVERSE : A_REVERSE | A_DIM;
        for (int r = 0; r < rows; ++r) {
            const size_t i = offset_ + static_cast<size_t>(r);
            if (i >= papers_.size())
                break;
            const Paper& paper = papers_[i];
            const bool sel = i == selected_;
            const int y = left.innerTop() + r;
            if (sel) {
                attron(selAttr);
                mvhline(y, innerX, ' ', innerW);
                mvaddnstr(y, innerX, (std::string(" ") + (isDownloaded(paper) ? "✓ " : "  ") + paper.published + " " + paper.title).c_str(), innerW);
                attroff(selAttr);
                continue;
            }
            const std::string mark = isDownloaded(paper) ? "✓ " : "  ";
            mvaddnstr(y, innerX, (" " + mark).c_str(), 3);
            attron(pair(kPairMeta));
            mvaddnstr(y, innerX + 3, paper.published.c_str(), std::max(0, innerW - 4));
            attroff(pair(kPairMeta));
            const int titleX = innerX + 3 + static_cast<int>(paper.published.size()) + 1;
            if (titleX < innerX + innerW) {
                attron(pair(kPairTitle));
                mvaddnstr(y, titleX, paper.title.c_str(), innerX + innerW - titleX);
                attroff(pair(kPairTitle));
            }
        }
    }

    drawDetail(right.innerTop(), right.innerLeft(), right.innerWidth(), right.top + right.height - 1);
    drawStatus(h, w);
}

void App::addWrapped(std::vector<std::string>& lines, const std::string& text, int width) const {
    if (width < 4)
        return;
    std::istringstream in(text);
    std::string word, line;
    auto flush = [&] {
        if (!line.empty()) {
            lines.push_back(line);
            line.clear();
        }
    };
    while (in >> word) {
        while (displayWidth(word) > width) {
            flush();
            size_t bytes = 0;
            int cols = 0;
            while (bytes < word.size()) {
                const size_t len = static_cast<size_t>(codepointLen(static_cast<unsigned char>(word[bytes])));
                if (cols + 1 > width)
                    break;
                bytes += len;
                ++cols;
            }
            lines.push_back(word.substr(0, bytes));
            word = word.substr(bytes);
        }
        if (line.empty()) {
            line = word;
        } else if (displayWidth(line) + 1 + displayWidth(word) <= width) {
            line += ' ';
            line += word;
        } else {
            flush();
            line = word;
        }
    }
    flush();
}

void App::drawDetail(int top, int x, int width, int bottom) {
    const Paper* p = current();
    if (!p) {
        attron(A_DIM);
        mvaddnstr(top, x, "Nothing selected.", std::max(0, width));
        attroff(A_DIM);
        detailMaxOffset_ = 0;
        return;
    }
    if (width < 4 || bottom - top < 1)
        return;

    struct StyledLine {
        std::string text;
        int attr;
    };
    std::vector<StyledLine> lines;
    std::vector<std::string> wrapped;
    auto add = [&](const std::string& text, int attr) {
        wrapped.clear();
        addWrapped(wrapped, text, width);
        for (auto& l : wrapped)
            lines.push_back({l, attr});
    };

    add(p->title, A_BOLD | pair(kPairAccent));
    lines.push_back({"", A_NORMAL});
    if (!p->authors.empty())
        add(join(p->authors, ", "), pair(kPairMeta));
    std::string meta = p->published;
    if (!p->updated.empty() && p->updated != p->published)
        meta += "  updated " + p->updated;
    if (!p->categories.empty())
        meta += (meta.empty() ? "" : "  ") + join(p->categories, " ");
    add(meta, pair(kPairMeta));
    add("arXiv:" + p->id + "  " + p->absUrl, A_DIM | pair(kPairLink));
    if (!p->doi.empty())
        add("doi: " + p->doi, A_DIM);
    if (!p->comment.empty())
        add(p->comment, A_DIM);
    if (isDownloaded(*p)) {
        add("saved: " + localPath(*p), pair(kPairOk));
    } else {
        add("not downloaded - press d", A_DIM);
    }
    lines.push_back({"", A_NORMAL});
    add(p->abstract, A_NORMAL);

    const int avail = bottom - top;
    detailMaxOffset_ = lines.size() > static_cast<size_t>(avail)
                           ? lines.size() - static_cast<size_t>(avail)
                           : 0;
    detailOffset_ = std::min(detailOffset_, detailMaxOffset_);
    int y = top;
    for (size_t i = detailOffset_; i < lines.size() && y < bottom; ++i, ++y) {
        if (lines[i].text.empty())
            continue;
        attron(lines[i].attr);
        mvaddnstr(y, x, lines[i].text.c_str(), width);
        attroff(lines[i].attr);
    }
}

void App::drawStatus(int h, int w) {
    std::string line = status_;
    int attr = color_ ? (statusError_ ? A_BOLD | pair(kPairErr) : pair(kPairOk)) : A_DIM;
    if (line.empty()) {
        line = pane_ == Pane::Results ? kHelpResults : kHelpDetail;
        attr = A_DIM;
    }
    attron(attr);
    mvaddnstr(h - 1, 0, line.c_str(), std::max(0, w - 1));
    attroff(attr);
}

void App::drawHelp(int h, int w) {
    const std::vector<std::string> lines = {
        "arxiv - arXiv search",
        "",
        "  /            search (ti:, au:, abs:, cat: prefixes pass through)",
        "  j k g G      move / scroll the focused pane",
        "  h l Enter    switch between results and detail",
        "  C-u C-d      half page up / down  (PgUp/PgDn too)",
        "  C-Left/Right resize the results pane",
        "  d            download the selected PDF (~/Downloads by default)",
        "  o            open the abstract page in a browser",
        "  n N          next / previous results page",
        "  t            cycle sort: relevance, last updated, submitted",
        "  r            repeat the last search",
        "  ?            this help      q quit      Esc back / close",
    };
    const int boxW = std::min(w - 4, 72);
    const int boxH = static_cast<int>(lines.size()) + 2;
    const int x = std::max(0, (w - boxW) / 2);
    const int y = std::max(0, (h - boxH) / 2);
    drawPanel({y, x, boxH, boxW}, "help", true, color_);
    for (int r = 1; r < boxH - 1; ++r)
        mvhline(y + r, x + 1, ' ', boxW - 2);
    for (size_t i = 0; i < lines.size(); ++i)
        mvaddnstr(y + 1 + static_cast<int>(i), x + 2, lines[i].c_str(), std::max(0, boxW - 3));
}

void App::doSearch(int page) {
    if (query_.empty()) {
        status_ = "Empty query.";
        statusError_ = true;
        return;
    }
    status_ = "Searching arXiv for \"" + query_ + "\" ...";
    statusError_ = false;
    draw();
    try {
        papers_ = arxiv::search(query_, page * kPageSize, kPageSize, sortBy_);
        page_ = page;
        selected_ = 0;
        offset_ = 0;
        detailOffset_ = 0;
        pane_ = Pane::Results;
        status_ = papers_.empty()
                      ? "No results on page " + std::to_string(page + 1) + "."
                      : std::to_string(papers_.size()) + " results, page " + std::to_string(page + 1) + ".";
    } catch (const std::exception& e) {
        status_ = std::string("Search failed: ") + e.what();
        statusError_ = true;
    }
}

void App::downloadCurrent() {
    const Paper* p = current();
    if (!p) {
        status_ = "No paper selected.";
        statusError_ = true;
        return;
    }
    const std::string dest = localPath(*p);
    if (isDownloaded(*p)) {
        status_ = "Already downloaded: " + dest;
        return;
    }
    status_ = "Downloading " + p->id + " ...";
    statusError_ = false;
    draw();
    try {
        arxiv::downloadPdf(p->pdfUrl, dest);
        status_ = "Downloaded: " + dest;
    } catch (const std::exception& e) {
        status_ = std::string("Download failed: ") + e.what();
        statusError_ = true;
    }
}

void App::openInBrowser(const std::string& url) {
    if (launchOpener(url))
        status_ = "Opened in browser: " + url;
    else {
        status_ = "Could not launch a browser opener.";
        statusError_ = true;
    }
}

void App::handleKey(int ch) {
    const bool inDetail = pane_ == Pane::Detail;
    switch (ch) {
        case 'q':
            if (!help_) {
                running_ = false;
                return;
            }
            break;
        case '?':
            help_ = !help_;
            return;
        case 27:
            if (help_) {
                help_ = false;
                return;
            }
            if (inDetail) {
                pane_ = Pane::Results;
                return;
            }
            running_ = false;
            return;
        case kCtlLeft:
            leftPct_ = std::max(20, leftPct_ - 5);
            return;
        case kCtlRight:
            leftPct_ = std::min(60, leftPct_ + 5);
            return;
        default:
            break;
    }
    if (help_)
        return;
    if (inDetail)
        handleDetailKey(ch);
    else
        handleResultsKey(ch);
}

void App::handleResultsKey(int ch) {
    switch (ch) {
        case '/': {
            std::string q;
            if (prompt("Search arXiv: ", q)) {
                query_ = q;
                doSearch(0);
            }
            return;
        }
        case 'r':
            doSearch(page_);
            return;
        case 't': {
            sortBy_ = sortBy_ == SortBy::Relevance      ? SortBy::LastUpdated
                      : sortBy_ == SortBy::LastUpdated ? SortBy::SubmittedDate
                                                        : SortBy::Relevance;
            doSearch(0);
            return;
        }
        case 'n':
            if (!query_.empty() && static_cast<int>(papers_.size()) == kPageSize)
                doSearch(page_ + 1);
            else if (!query_.empty())
                status_ = "No next page.";
            return;
        case 'N':
            if (page_ > 0)
                doSearch(page_ - 1);
            return;
        case 'j':
        case KEY_DOWN:
            if (!papers_.empty() && selected_ + 1 < papers_.size()) {
                ++selected_;
                detailOffset_ = 0;
            }
            return;
        case 'k':
        case KEY_UP:
            if (selected_ > 0) {
                --selected_;
                detailOffset_ = 0;
            }
            return;
        case 'g':
        case KEY_HOME:
            selected_ = 0;
            detailOffset_ = 0;
            return;
        case 'G':
        case KEY_END:
            if (!papers_.empty())
                selected_ = papers_.size() - 1;
            detailOffset_ = 0;
            return;
        case ctrlKey('D'):
        case KEY_NPAGE: {
            const int step = ch == KEY_NPAGE ? kPageSize : kPageSize / 2;
            if (!papers_.empty())
                selected_ = std::min(papers_.size() - 1, selected_ + static_cast<size_t>(step));
            detailOffset_ = 0;
            return;
        }
        case ctrlKey('U'):
        case KEY_PPAGE: {
            const int step = ch == KEY_PPAGE ? kPageSize : kPageSize / 2;
            selected_ = selected_ >= static_cast<size_t>(step) ? selected_ - static_cast<size_t>(step) : 0;
            detailOffset_ = 0;
            return;
        }
        case 'l':
        case KEY_RIGHT:
        case '\n':
        case '\r':
        case KEY_ENTER:
            if (current())
                pane_ = Pane::Detail;
            return;
        case 'd':
            downloadCurrent();
            return;
        case 'o':
            if (const Paper* p = current())
                openInBrowser(p->absUrl);
            return;
        default:
            return;
    }
}

void App::handleDetailKey(int ch) {
    switch (ch) {
        case 'h':
        case KEY_LEFT:
            pane_ = Pane::Results;
            return;
        case 'j':
        case KEY_DOWN:
            if (detailOffset_ < detailMaxOffset_)
                ++detailOffset_;
            return;
        case 'k':
        case KEY_UP:
            if (detailOffset_ > 0)
                --detailOffset_;
            return;
        case 'g':
        case KEY_HOME:
            detailOffset_ = 0;
            return;
        case 'G':
        case KEY_END:
            detailOffset_ = detailMaxOffset_;
            return;
        case ctrlKey('D'):
        case KEY_NPAGE:
            detailOffset_ = std::min(detailMaxOffset_, detailOffset_ + 10);
            return;
        case ctrlKey('U'):
        case KEY_PPAGE:
            detailOffset_ = detailOffset_ >= 10 ? detailOffset_ - 10 : 0;
            return;
        case '/': {
            std::string q;
            if (prompt("Search arXiv: ", q)) {
                query_ = q;
                doSearch(0);
            }
            return;
        }
        case 'd':
            downloadCurrent();
            return;
        case 'o':
            if (const Paper* p = current())
                openInBrowser(p->absUrl);
            return;
        default:
            return;
    }
}

bool App::prompt(const char* label, std::string& out) {
    int h = 0, w = 0;
    getmaxyx(stdscr, h, w);
    move(h - 1, 0);
    clrtoeol();
    attron(A_BOLD);
    addnstr(label, w - 1);
    attroff(A_BOLD);
    const int room = std::max(1, w - getcurx(stdscr) - 1);
    char buf[1024] = {};
    const int limit = std::min<int>(static_cast<int>(sizeof(buf)) - 1, room);
    curs_set(1);
    echo();
    const int rc = getnstr(buf, limit);
    noecho();
    curs_set(0);
    out = rc == OK ? trim(buf) : "";
    return !out.empty();
}
