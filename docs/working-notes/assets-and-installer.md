# Assets, archives and installer

- Assets: the `.galahstudio.zip` archive carries them under `resources/`
  (GalahStudio imports the `resources/` folder next to an imported lab file).
  `galah_add_product()` (`libs/galahhost/cmake/Galahhost.cmake`) embeds the
  whole archive as `kProductArchiveData`/`kProductArchiveSize`; the wrapper
  loads archive fonts under their file stem and images by file name. Nothing
  needs to be listed in `main.rc` or deployed next to the binary.
- Every image/font a product UI references must be packaged under `resources/`
  in its `.galahstudio.zip`. A missing image fails silently in the product
  (invalid bitmap, nothing drawn) while GalahStudio still shows it from disk -
  when the product looks different from Studio, check the archive's
  `resources/` first.
- Fonts used by the fixed product chrome are part of the archive too:
  `resources/fonts/remixicon.ttf` and `resources/fonts/fontaudio.ttf`.
- The example lab copy in `src/GalahLab/copy-example.cmake` is optional by
  design: removing `examples/GalahLab` must never break the build.
- `.galahstudio.zip` must be store-only: `StudioProject::SaveArchive()` writes
  it, or a script can write entries with Python `zipfile.ZIP_STORED`. .NET
  `ZipArchive` with `CompressionLevel.NoCompression` still writes deflate
  entries, which `StudioProject` rejects ("unsupported compression") and the
  host then shows as an empty product UI.
- Installer: `installer/Galah.iss` (Inno Setup, per-user) packages both
  `GalahLab.exe` and `GalahStudio.exe` as selectable components plus the
  notices/licenses. `scripts/build-installer.ps1` builds the app targets and
  writes `build/installer/Galah-Setup-<version>.exe` using ISCC from Inno Setup
  7/6; the version defaults to the root `CMakeLists.txt` project version.
- Font/asset license locations are tracked in `THIRD_PARTY_NOTICES.md` with
  full texts in `LICENSES/`; keep it updated when adding a bundled font or
  asset.
