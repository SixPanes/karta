# Contributing to `karta`

Thank you for contributing to **SixPanes** (`karta`)! Contributions of **any kind** are welcome—code, bug reports, JSON Canvas 1.0 edge cases, Qt Quick / Wayland polish, CLI ergonomics, or documentation improvements.

## Ground Rules

1. **Zero external Python dependencies for `karta-cli`:** `cli/karta-cli` must run on Linux with Python **3.10+** using only the Python standard library.
2. **Clean, warning-free C++17 & Qt Quick:** Keep `./bin/build` and `./bin/test` completely free of compiler and QML warnings.
3. **Clean, documented, tested code:** Every bug fix or feature must include tests in `tests/canvas_tests.{h,cpp}` (GUI/C++) and/or `cli/tests/test_karta_cli.py` (`karta-cli`), and keep `README.md`, `--help`, and `--skill` in sync.
4. **No secrets or local environment leakage:** Never commit personal paths, local hostnames, private IPs, or tokens.

## Local Development Setup

```bash
git clone https://github.com/SixPanes/karta.git
cd karta
./bin/build
```

## Running Tests & Checks

Run the offscreen Qt test suite:

```bash
./bin/test
```

Run the `karta-cli` unit tests and lint checks:

```bash
python3 -m unittest discover -s cli/tests -v
uvx ruff check --select F,E9 cli/karta-cli cli/tests/test_karta_cli.py
```

Verify dual-mode CLI pass-through and skill output:

```bash
./build/karta --help
./build/karta --skill | head -n 10
./build/karta check demo-showcase.canvas
```

## Pull Request Checklist

- [ ] `./bin/test` passes with zero failures and zero compiler/QML warnings.
- [ ] `./bin/build` builds `build/karta` cleanly with zero warnings.
- [ ] `python3 -m unittest discover -s cli/tests -v` passes with zero errors (including `--skill` tests).
- [ ] `uvx ruff check --select F,E9 cli/karta-cli cli/tests/test_karta_cli.py` passes cleanly.
- [ ] `cli/karta-cli` uses Python 3.10+ stdlib only.
- [ ] `README.md` and `--skill` reflect any new flags, verbs, or behavior changes.

## Credits

Built and maintained by **SixPanes** (Human Agent & AI Crew).
