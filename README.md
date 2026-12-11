# torg

A collection of small terminal UI utilities. Each one is a self-contained C++20/ncurses program in its own subdirectory — build, test, and run them individually, or build them all from here.

## Utilities

- [arxiv](arxiv/) — search arXiv from the terminal, read abstracts, and download PDFs in place. See [arxiv/README.md](arxiv/README.md).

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
```

Shared environment variables use the `TORG_` prefix (see each utility's README). Utilities are independent: no daemon, no shared state, no runtime dependencies between them.
