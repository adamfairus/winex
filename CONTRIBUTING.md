# Contributing

Thanks for considering a contribution.

## Before opening a PR

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-release -j"$(nproc)"
ctest --test-dir build-release --output-on-failure
cmake --build build-release --target winex_qmllint
QT_QPA_PLATFORM=offscreen ./build-release/winex --screenshot /tmp/winex-smoke.png
```

## Guidelines

- Keep changes focused and include a regression test for bug fixes in `tests/`.
- Preserve data-safety guarantees: file operations must stay atomic or use the FreeDesktop Trash; validate paths and never follow symlinks unsafely.
- Keep external process arguments passed as `argv` arrays (`--` before user paths); never interpolate user paths into shell command strings.
- Use conventional commit messages (`feat:`, `fix:`, `test:`, `docs:`, `chore:`).
- Do not commit build artifacts, generated caches, secrets, cookies, or personal paths.

## Reporting bugs

Open an issue with your distro/Qt version, steps to reproduce, expected/actual behavior, and relevant log output.
