# Build and tests

- Build one target at a time (`cmake --build --preset release --target
  GalahLab-app`). The first build of an iPlug2 target compiles the framework
  and can take many minutes: start it in the background instead of blocking.
  Targets: `GalahLab-app`, `GalahStudio-app`, `BinChicken-app`,
  `BinChicken-vst3`, `BinChicken-clap`, `ControlGallery-app`, `galah_tests`;
  executables land in `build/out/`. Presets: `windows-x64`, `release`, `debug`,
  `asan`, `wasm`. `asan` is a build/test preset only; configure with
  `windows-x64-asan` (or let `cmake --build --preset asan` configure it).
  The `windows-x64-asan` preset carries the normal MSVC
  Windows/exception flags (`/DWIN32 /D_WINDOWS /EHsc`) alongside
  `/fsanitize=address`; replacing CMAKE_CXX_FLAGS with only the sanitizer flag
  disables C++ exception unwinding and turns any caught loader exception into
  a `0xC0000409` crash.
- Never run two MSBuild/`cmake --build` invocations against the same build
  tree at once: `BinChicken-vst3` and `BinChicken-clap` (and other formats)
  share the same intermediate `.lib`/`.exp` and one fails with `LNK1104`.
  Run targets sequentially, or one full `cmake --build --preset release`.
- Never deploy local builds into the user's plugin library:
  `IPLUG_DEPLOY_PLUGINS` stays OFF so plugins remain in `build/out/`, and the
  host is pointed at that folder for development. Only a deliberate release
  installs into the common VST3/CLAP folders. A local build can be copied into
  a development host path manually when testing a specific bundle (check
  `LastWriteTime`/hash before claiming the host is using it).
- The unit tests use the first-party harness in `tests/test_harness.h`
  (`CHECK`, `CHECK_EQ`, `CHECK_NEAR`): a new test file goes into
  `tests/CMakeLists.txt` and its `Run*Checks` into `tests/test_main.cpp`.
- `galah_tests` links only `Galah::galah`. To test product-side code, compile
  the specific sources into the test target (see the `if(TARGET galahhost)`
  block in `tests/CMakeLists.txt`): `GraphDocument`, `UiSpec`,
  `ProductRuntime`, `ProductPresets`, `ProductState` and `StandardRegistry`
  are headless and need no iPlug2.
- `galahiplug` is an INTERFACE library: iPlug2 sources compile inside each
  consuming plugin target, so a change there is verified by building the app.
- Headless plugin checks: `./scripts/vst3-validator.ps1 -Plugin
  build/out/<Product>.vst3` runs the VST3 SDK validator, and
  `clap_state_check build/out/<Product>.clap` (built with the tests) checks the
  CLAP state round-trip. Ask before driving the user's DAW; prefer the headless
  validators and treat a DAW check as the manual last step.
