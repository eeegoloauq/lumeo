# Lumeo

Go core (`core/`, SQLite, `127.0.0.1:7666`) + Qt Quick client (`desktop/`, embedded libmpv) talking over HTTP.

## Docs (read relevant sections on demand)

- `CONTRIBUTING.md`: commands, checks, release steps.
- `docs/architecture.md`, `docs/roadmap.md`, `docs/decisions/` (read area file before reopening a choice: `testing.md`, `performance.md`, `interface.md`).

## Checks & CI

- Core gate (`CONTRIBUTING.md`) before merging core changes.
- Client: `ctest --preset dev` on client changes (use `--repeat until-fail` only when debugging a flaky test); `desktop/tool/player-test.sh` (headless Weston) when touching player, `Main.qml`, or `tests/player/`. Kill Weston by pid (`pkill -f weston` kills your shell).
- libmpv: Ubuntu 0.37 / Fedora 0.41. `desktop/tool/build-mpv.sh` puts 0.41.0 in `~/.cache/lumeo` (`player-test.sh` prefers it); CI tests 0.37.
- Test layers: QtTest units (`desktop/tests/*_test.cpp`), fake-core app (`desktop/tests/app/`), real libmpv (`desktop/tests/player/`). Lowest layer once; shorten timer properties instead of waiting them out.
- Sanitize preset (ASan/UBSan/LSan) for ownership/lifetime changes (~3 GiB build — check disk first).
- No local Windows build; GitHub CI runs units/app tests on Windows. `lumeo.iss`, `build-windows.sh`, and desktop behavior need a real Windows machine.
- Forgejo (`origin`) gates core PRs (`.forgejo/`, ignores `.github/`). Client CI and releases run on GitHub push mirror.

## Gotchas

- Never make blocking mpv calls on the GUI thread (`mpv_get_property`, waiting on reply); observe on mpv's event loop and post over.
- mpv owns input/behaviour: keys/mouse go as `keydown`/`keyup`; add mpv property/command before C++/QML.
- Render API uses an FBO on Qt Quick's render thread in desktop OpenGL (not GLES on NVIDIA; see `src/main.cpp`).
- Fedora without freeworld uses openh264; desync reports are ignored (`MpvFacts::unreliable`).
- Every core request needs `<data>/api-token` (artwork uses an unguessable URL).
