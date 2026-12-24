# Galah

Galah is the shared audio platform for Koalatee Audio: a modular graph of
sound transformations plus a reusable iPlug2 UI toolkit.

| Library | Purpose |
|---|---|
| `libs/galah` | Headless transformation graph: processors, ports, wires, mixers, latency compensation, graph state, product descriptor |
| `libs/galahiplug` | Reusable iPlug2 controls, the product document's UI spec and the shared element-to-control factory |
| `libs/galahhost` | Generic product wrapper: host parameters, runtime graph, state, `ProductPlugin` base, `galah_add_product()` |
| `src/GalahLab` | The graph and product designer tool (standalone + Wasm) |
| `examples/std-effects/BinChicken` | The first product built from a document (APP, VST3, CLAP) |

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
