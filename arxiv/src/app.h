#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "arxiv.h"

enum class Pane { Results, Detail };

class App {
public:
    App(std::string initialQuery, std::string downloadDir);

    void run();

private:
    static constexpr int kPageSize = 25;

    void draw();
    void drawResults(int h, int w);
    void drawDetail(int top, int x, int width, int bottom);
    void drawHelp(int h, int w);
    void drawStatus(int h, int w);
    void addWrapped(std::vector<std::string>& lines, const std::string& text, int width) const;
    void handleKey(int ch);
    void handleResultsKey(int ch);
    void handleDetailKey(int ch);
    void doSearch(int page);
    void downloadCurrent();
    void openInBrowser(const std::string& url);
    const Paper* current() const;
    bool prompt(const char* label, std::string& out);
    int pair(short slot) const;
    int leftWidth(int w) const;
    std::string localPath(const Paper& p) const;
    bool isDownloaded(const Paper& p) const;
    const char* sortLabel() const;

    std::string query_;
    std::string downloadDir_;
    std::vector<Paper> papers_;
    int page_ = 0;
    SortBy sortBy_ = SortBy::Relevance;
    Pane pane_ = Pane::Results;
    size_t selected_ = 0;
    size_t offset_ = 0;
    size_t detailOffset_ = 0;
    size_t detailMaxOffset_ = 0;
    int leftPct_ = 40;
    bool help_ = false;
    bool running_ = true;
    bool color_ = false;
    bool statusError_ = false;
    std::string status_;
};
