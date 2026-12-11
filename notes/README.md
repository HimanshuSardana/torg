# notes

One of the [torg](../README.md) utilities: a terminal notes browser over plain markdown files. Folders on the left, notes inside them; selecting a note opens it in nvim, and any note exports to html, md, or pdf (via pandoc + typst).

```sh
make
./notes                     # browse $NOTES_DIR (default ~/notes)
./notes --dir ~/work-notes  # use a different root
```

C++20 and ncurses only. Notes are just files — no database, no daemon. `git init` your notes dir if you want version history.

## Layout

```
~/notes/
  exports/            reserved: exports land here, never mixed with sources
  <folder>/
    <note>.md
  <note>.md           root notes live here too
```

A note's title is its first `# heading`; if there is none, the filename stem is shown. New notes are slugified from the title you type (`My Idea!` → `my-idea.md`) and created with that heading stubbed in.

## Keys

| Key | Action |
| --- | --- |
| `j` `k` `g` `G` | Move / scroll the focused pane |
| `h` `l` `Enter` | Folders ↔ notes, notes → preview |
| `a` | New folder (folders view) / new note (notes view) |
| `d` | Delete selected (confirm first) |
| `D` | Delete folder with all its notes |
| `r` | Rename selected |
| `e` | Edit note in nvim (`$NOTES_EDITOR`, else `$EDITOR`, else `nvim`) |
| `x` | Export palette: html / md / pdf → `exports/<folder>/<note>.<ext>` |
| `/` | Search folders / notes by name or title |
| `Ctrl-Left` `Ctrl-Right` | Resize the notes pane |
| `?` | Help overlay |
| `q`, `Esc` | Quit / back a pane |

Arrows work everywhere the vim keys do.

Exports: `md` is a plain copy; `html` runs `pandoc -f markdown -t html5 --standalone`; `pdf` runs `pandoc -f markdown -t typst` then `typst compile` (the intermediate `.typ` is deleted). If pandoc/typst aren't installed, the palette marks the format unavailable rather than failing mid-export.

## Environment

- `NOTES_DIR` — notes root (same as `--dir`); default `~/notes`
- `NOTES_EDITOR` — editor command for `e` (may contain flags, e.g. `nvim -p`); falls back to `$EDITOR`, then `nvim`, then `vi`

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

Two unit binaries cover the store (folder/note CRUD, slugify, validation, counts, ordering) and the exporter (md copy, html/pdf when pandoc+typst are present, shell quoting, editor command splitting). The ncurses interface is checked by hand in tmux.

## Notes

- `exports/` is a reserved name inside the root — you can't create a folder called `exports`. Files outside `*.md` are ignored by the note lists.
- Deleting with `d` on a non-empty folder refuses; `D` asks once and removes the folder and every note in it. There is no trash.
- Editing hands the terminal to your editor and returns with the list refreshed, so renames/deletes made inside nvim show up immediately.
