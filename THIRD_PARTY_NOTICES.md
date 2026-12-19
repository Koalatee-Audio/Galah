# Third-party notices

This project builds on the third-party software listed below. The full license
texts for bundled assets are in the `LICENSES` directory; the libraries under
`external/` carry their own license files in their source trees.

## iPlug 2

- Project: https://github.com/iPlug2/iPlug2
- Location: `external/iPlug2` (git submodule)
- License: zlib-like (see `external/iPlug2/LICENSE.txt`)
- Copyright (C) the iPlug 2 Developers. Based on WDL-OL/iPlug by Oli Larkin
  (2011-2018) and the original iPlug v1 (2008) by John Schwartz / Cockos.

iPlug 2 bundles further third-party libraries (Cockos WDL, NanoVG, NanoSVG,
Yoga, RTAudio, RTMidi, HIIR, STB, glad, zlib, libpng, giflib, ...). The ones
compiled into this project ship with iPlug 2's source tree and keep their own
notices there. The VST 3 SDK is dual-licensed (Steinberg VST 3 License or
GPLv3): this project does not grant a Steinberg license, so anyone
redistributing the VST3 build is responsible for complying with one of the two
options.

## Neural Amp Modeler Core

- Project: https://github.com/sdatkinson/NeuralAmpModelerCore
- Location: `external/NeuralAmpModelerCore` (git submodule)
- License: MIT (see `external/NeuralAmpModelerCore/LICENSE`)
- Copyright (c) 2023 Steven Atkinson

Its bundled dependencies used by this project are AudioDSPTools (MIT), Eigen
(MPL 2.0, with MPL2-compatible per-file licenses) and nlohmann/json (MIT); their
notices live in the NAM source tree.

## nlohmann/json

- Project: https://github.com/nlohmann/json
- Location: `external/json` (vendored headers)
- License: MIT
- Copyright (c) 2013-2025 Niels Lohmann

## Roboto

- Font: `src/GalahLab/resources/fonts/Roboto-Regular.ttf` and
  `examples/SimpleAmp/resources/fonts/Roboto-Regular.ttf` (Regular, static TTF)
- Designer: Christian Robertson
- Project: https://github.com/googlefonts/roboto
- Copyright 2011 Google Inc.
- License: Apache License, Version 2.0 (see `LICENSES/Roboto-Apache2.txt`)

## IBM Plex Sans

- Font: `examples/ControlGallery/resources/fonts/ibm-plex-sans-medium.ttf`
  (Medium, static TTF)
- Designer: Mike Abbink / IBM Design, with Bold Monday
- Project: https://github.com/IBM/plex
- Source: https://github.com/IBM/plex/tree/master/packages/plex-sans/fonts/complete/ttf
- Copyright 2017 IBM Corp. with Reserved Font Name "Plex"
- License: SIL Open Font License, Version 1.1 (see `LICENSES/IBMPlexSans-OFL.txt`)

The font file is bundled unmodified. It is the general UI font
(`Theme::fontBody`).

## Space Grotesk

- Font: `examples/ControlGallery/resources/fonts/space-grotesk-medium.ttf`
  (Medium, static TTF)
- Designer: Florian Karsten
- Project: https://github.com/floriankarsten/space-grotesk
- Source: https://github.com/google/fonts/tree/main/ofl/spacegrotesk
- Copyright 2020 The Space Grotesk Project Authors
  (https://github.com/floriankarsten/space-grotesk)
- License: SIL Open Font License, Version 1.1 (see `LICENSES/SpaceGrotesk-OFL.txt`)

The font file is bundled unmodified. It is the title/wordmark font
(`Theme::fontDisplay`).
