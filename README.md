# torg

A collection of small terminal UI utilities. Each one is a self-contained C++20/ncurses program in its own subdirectory — build, test, and run them individually, or build them all from here.

## Utilities

- [arxiv](arxiv/) — search arXiv from the terminal, read abstracts, and download PDFs in place. See [arxiv/README.md](arxiv/README.md).
- [sift](sift/) — terminal RSS reader and page reader: feeds in local SQLite, articles rendered as styled terminal text, any URL readable on its own. See [sift/README.md](sift/README.md).
- [notes](notes/) — folders of plain-markdown notes in `~/notes`: browse, edit in nvim, export to html/md/pdf. See [notes/README.md](notes/README.md).

## Usage

```sh
make            # build every utility
make test       # run every utility's tests
make install    # install every binary to ~/.local/bin
```

Each utility also builds on its own:

```sh
make -C arxiv
./arxiv/arxiv quantum error correction

make -C sift
./sift/sift https://example.com/post

make -C notes
./notes/notes
```

Environment variables are namespaced per utility (`TORG_*` for arxiv, `SIFT_*` for sift, `NOTES_*` for notes; see each README). Utilities are independent: no daemon, no shared state, no runtime dependencies between them.
