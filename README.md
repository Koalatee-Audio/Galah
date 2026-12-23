# Galah

Galah is the shared audio platform for Koalatee Audio: a modular graph of
sound transformations plus a reusable iPlug2 UI toolkit.

| Library | Purpose |
|---|---|
| `libs/galah` | Headless transformation graph: processors, ports, wires, mixers, latency compensation, graph state |
| `libs/galahiplug` | Reusable iPlug2 controls and transformation views |
| `libs/galahhost` | (planned) generic product wrapper |

The architecture and migration plan live in
[`docs/plans/galah-platform.md`](docs/plans/galah-platform.md).

## Build

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
```

Requirements: CMake 3.21+ and a C++20 compiler (MSVC 2022/2026 on Windows).

## License

Not decided yet. Every dependency and contribution must stay compatible with
an eventual MIT release; see `AGENTS.md`.
