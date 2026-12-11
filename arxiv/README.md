# arxiv

One of the [torg](../README.md) utilities: a terminal arXiv search client, modeled on sift — results on the left, abstract on the right, downloads in place.

```sh
make
./arxiv                                  # open, then / to search
./arxiv quantum error correction         # search on startup
./arxiv ti:attention au:vaswani          # arXiv field prefixes pass through
./arxiv --download-dir ~/papers          # where PDFs land
```

C++20 and ncurses only, plus libcurl and libxml2 (found via `pkg-config`, like sift's Makefile).

## Keys

| Key | Action |
| --- | --- |
| `/` | Search (prompt on the status line) |
| `j` `k` `g` `G` | Move in results, scroll in detail |
| `h` `l` `Enter` | Results pane / detail pane |
| `Ctrl-U` `Ctrl-D`, `PgUp` `PgDn` | Half/full page |
| `Ctrl-Left` `Ctrl-Right` | Resize the results pane |
| `d` | Download the selected PDF |
| `o` | Open the abstract page in a browser |
| `n` `N` | Next / previous results page (25 per page) |
| `t` | Cycle sort: relevance, last updated, submitted |
| `r` | Repeat the last search |
| `?` | Help overlay |
| `q`, `Esc` | Quit / back a pane |

Arrows work everywhere the vim keys do.

## Search

A plain query is sent as an arXiv phrase (`all:"quantum error correction"`), which ranks exact-title matches first; if the phrase finds nothing, it retries with any-term `OR`. Prefixes (`ti:`, `au:`, `abs:`, `cat:`, `co:`, `jr:`, `all:`) and explicit `AND`/`OR`/`NOT` operators pass through unchanged.

## Downloads

`d` fetches the PDF to `~/Downloads/<id>_<title-slug>.pdf` by default. `--download-dir DIR`, else `$TORG_DOWNLOAD_DIR`, overrides it. The file is streamed to a `.part` sibling and only renamed into place after its `%PDF` header checks out, so a failed fetch never leaves a stub. Downloaded papers get a `✓` in the list and a `saved:` line in the detail pane; pressing `d` again just reports the existing path.

## Environment

- `TORG_DOWNLOAD_DIR` — download directory (same as `--download-dir`)
- `TORG_OPENER` — command for `o`; default tries `xdg-open`, `open`, then `sensible-browser`

## Install

```sh
make
make install          # ~/.local/bin
make install PREFIX=/usr/local
make uninstall
```

## Tests

```sh
make test
```

One unit binary covers Atom parsing (including legacy `cs/0501001` ids), query-URL construction for phrase, prefixed and operator queries, URL encoding, and PDF file naming. The ncurses interface is checked by hand in tmux.

## Notes

- Searches and downloads are synchronous: the UI waits for the network, like sift. A slow PDF means a frozen screen for a few seconds.
- Papers already on disk are detected by filename, so files renamed or moved by hand lose their `✓`.
- Only `export.arxiv.org` is queried, 25 results at a time; there is no local library or cache beyond the downloaded PDFs themselves.
