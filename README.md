<p align="center">
  <img src="assets/karta-banner.jpg" alt="Karta — Spatial JSON Canvas for Humans &amp; AI Agents" width="100%">
</p>

# Karta

A lightweight, keyboard-first [JSON Canvas 1.0](https://jsoncanvas.org/) (`.canvas`) graphical editor and token-efficient CLI (`karta` / `karta-cli`) built natively for Omarchy with C++ / Qt Quick and stdlib-only Python.

<p align="center">
  <img src="assets/karta-screenshot.png" alt="Karta showing demo-showcase.canvas with live checklists, groups, edge-to-edge media, live web card, and outlined minimap" width="100%">
</p>

## Features

- **Dual-Mode Binary (`karta` + `karta-cli`)**: `karta board.canvas` launches the native Qt Quick editor; `karta read|get|add|update|link|unlink|group|tidy|move|remove|undo` and `karta --skill` transparently pass through to `karta-cli` with zero GUI startup overhead.
- **JSON Canvas 1.0 & Obsidian Vault Interop**: Reads and writes Obsidian `.canvas` files (`text`, `file`, `link`, and `group` nodes with optional background images, plus labeled/colored edges with arrowheads), resolves `.obsidian/` vault roots and `attachmentFolderPath` automatically, preserves unknown extension fields, and offers one-click **Collect External Assets** (`ext` pill / top-bar indicator) to copy external media beside your canvas or into your vault.
- **Obsidian-Style Live Preview & Block Drag Handles**: Inline and Focus/Fullscreen Markdown editing with cursor-aware syntax hiding/revealing, clickable checklists, smart list continuation (`Enter`/`Tab`/`Shift+Tab`), right-click Cut/Copy/Paste, and Logseq-style `⋮⋮` block drag handles.
- **Edge-to-Edge Media, Unified Paste & Lazy Video**: Drag-and-drop or `Ctrl+V` paste file URLs, local paths, or raw clipboard screenshots; renders GitHub-flavored Markdown (`md4c`: tables, clickable checklists, codeblocks, `[[wikilinks]]`, `![[embeds]]`), `#Heading` / `#^block` file subpath slicing, live linked-file watching, animated GIFs, and lazy on-click `QtMultimedia` video/audio playback.
- **Safe Live Web, Iframes & HTML Codeblocks**: Renders `<iframe>`s, ```` ```html ```` / ```` ```svg ```` codeblocks, live `link` cards, and `.html` / `.pdf` file cards directly on-canvas via lazy, viewport-culled `QtWebEngine` gated behind a persistent per-canvas **Trust Always** / **Keep Safe (Click to Interact)** banner (`Esc` to exit).
- **Spatial Ergonomics**: 20px snap-to-grid with alignment guides (`Alt` for freehand), 8-way resize handles, double-click port orb directional branching, `Ctrl+Drag` ghost-outline duplicate, `Ctrl+Shift+T` native one-click Tidy Canvas, fuzzy quick search (`Ctrl+F`), and minimap (`M`).
- **Live File Watching & Auto-Save**: Watches the open `.canvas` file for external edits (such as from `karta-cli`) and reloads in place while preserving selection and camera pan/zoom; 400ms debounced atomic auto-save (`QSaveFile`).
- **Live Omarchy Integration**: Follows Omarchy's full light/dark theme palette, accent color, Hyprland window rounding via event socket, and desktop language live.

## Build, Test & Install

```sh
./bin/build                                          # builds build/karta
./bin/test                                           # runs Qt Test suite offscreen
python3 -m unittest discover -s cli/tests -v         # runs karta-cli tests
./bin/install                                        # builds and installs split Arch packages (karta + karta-cli)
```

## CLI

```sh
karta [open] [file.canvas]                           # open GUI editor
karta --skill                                        # print self-contained agent SKILL.md
karta read|get|add|update|link|unlink|group|tidy|move|remove|undo ...
karta check <file.canvas> [--json]                   # validate JSON Canvas 1.0
karta stats <file.canvas> [--json]                   # node & edge counts
karta create <file.canvas> [--json]                  # create empty valid .canvas
```
