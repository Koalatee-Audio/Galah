#include "galahiplug/UiSpec.h"

#include <fstream>
#include <sstream>
#include <string>

#include "galah/GraphJson.h"
#include "galah/Product.h"
#include "galahiplug/GraphDocument.h"
#include "test_harness.h"

void RunUiSpecChecks()
{
  using galah::iplug::LoadUiJson;
  using galah::iplug::SaveUiJson;
  using galah::iplug::UiElement;
  using galah::iplug::UiElementType;
  using galah::iplug::UiSpec;
  using galah::iplug::UiStyleCount;
  using galah::iplug::UiStyleName;
  using galah::iplug::UiTheme;

  // The theme and the elements round-trip.
  {
    UiSpec spec;
    spec.width = 420;
    spec.height = 620;
    spec.theme.mode = UiTheme::Mode::Light;
    spec.theme.fontBody = "Roboto-Regular";
    spec.theme.fontDisplay = "SpaceGrotesk-Medium";

    UiElement element;
    element.id = "knob1";
    element.type = UiElementType::Knob;
    element.x = 10.f;
    element.y = 20.f;
    element.width = 100.f;
    element.height = 90.f;
    element.parameter = "drive";
    spec.elements.push_back(element);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(loaded.width, 420);
    CHECK_EQ(loaded.height, 620);
    CHECK(loaded.theme.mode == UiTheme::Mode::Light);
    CHECK_EQ(loaded.theme.fontBody, std::string("Roboto-Regular"));
    CHECK_EQ(loaded.theme.fontDisplay, std::string("SpaceGrotesk-Medium"));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 1);
    CHECK_EQ(loaded.elements[0].id, std::string("knob1"));
  }

  // A custom theme's palette and type scale round-trip; a theme without them
  // keeps the overrides unset.
  {
    UiSpec spec;
    spec.theme.mode = UiTheme::Mode::Custom;
    spec.theme.palette = galah::iplug::UiPalette{};
    spec.theme.palette->background = {1, 2, 3, 255};
    spec.theme.palette->accent = {10, 20, 30, 128};
    spec.theme.sizes = galah::iplug::UiTypeScale{};
    spec.theme.sizes->textSmall = 11.f;
    spec.theme.sizes->textTitle = 33.f;

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK(loaded.theme.mode == UiTheme::Mode::Custom);
    CHECK(loaded.theme.palette.has_value());
    CHECK(loaded.theme.sizes.has_value());

    if (loaded.theme.palette && loaded.theme.sizes)
    {
      CHECK_EQ(loaded.theme.palette->background.r, 1);
      CHECK_EQ(loaded.theme.palette->background.g, 2);
      CHECK_EQ(loaded.theme.palette->background.b, 3);
      CHECK_EQ(loaded.theme.palette->background.a, 255);
      CHECK_EQ(loaded.theme.palette->accent.a, 128);
      CHECK_NEAR(loaded.theme.sizes->textSmall, 11.f, 1e-6f);
      CHECK_NEAR(loaded.theme.sizes->textTitle, 33.f, 1e-6f);
    }
  }

  // A document without a theme gets the dark default and default fonts.
  {
    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson("{ \"width\": 100, \"height\": 80 }", loaded, error));
    CHECK(loaded.theme.mode == UiTheme::Mode::Dark);
    CHECK(loaded.theme.fontBody.empty());
    CHECK(loaded.theme.fontDisplay.empty());
    CHECK(!loaded.theme.palette.has_value());
    CHECK(!loaded.theme.sizes.has_value());
  }

  // An unknown mode is reported, not guessed.
  {
    UiSpec loaded;
    std::string error;
    CHECK(!LoadUiJson("{ \"theme\": { \"mode\": \"sepia\" } }", loaded, error));
    CHECK(!error.empty());
  }

  // A malformed color or an incomplete palette is an error.
  {
    UiSpec loaded;
    std::string error;
    CHECK(!LoadUiJson(
      "{ \"theme\": { \"colors\": { \"background\": \"red\", \"panel\": \"#000000\","
      " \"panelBorder\": \"#000000\", \"header\": \"#000000\", \"text\": \"#000000\","
      " \"dimText\": \"#000000\", \"accent\": \"#000000\", \"danger\": \"#000000\" } } }",
      loaded, error));
    CHECK(!error.empty());
    CHECK(!LoadUiJson("{ \"theme\": { \"colors\": { \"background\": \"#000000\" } } }", loaded,
                      error));
    CHECK(!error.empty());
  }

  // Image elements carry an asset and their fit style; meters carry a right
  // channel binding.
  {
    UiSpec spec;
    UiElement image;
    image.id = "logo";
    image.type = UiElementType::Image;
    image.width = 64.f;
    image.height = 32.f;
    image.asset = "logo.png";
    image.style = 2;
    spec.elements.push_back(image);

    UiElement meter;
    meter.id = "outMeter";
    meter.type = UiElementType::Meter;
    meter.width = 20.f;
    meter.height = 100.f;
    meter.parameter = "out.levelL";
    meter.parameterRight = "out.levelR";
    spec.elements.push_back(meter);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 2);

    if (loaded.elements.size() == 2)
    {
      CHECK(loaded.elements[0].type == UiElementType::Image);
      CHECK_EQ(loaded.elements[0].asset, std::string("logo.png"));
      CHECK_EQ(loaded.elements[0].style, 2);
      CHECK_EQ(loaded.elements[1].parameter, std::string("out.levelL"));
      CHECK_EQ(loaded.elements[1].parameterRight, std::string("out.levelR"));
    }
  }

  // Every type has at least one named style and the known ones are stable.
  {
    CHECK(UiStyleCount(UiElementType::Knob) == 4);
    CHECK_EQ(UiStyleName(UiElementType::Knob, 1), std::string("Ticks"));
    CHECK_EQ(UiStyleName(UiElementType::Knob, 2), std::string("Stepped"));
    CHECK_EQ(UiStyleName(UiElementType::Knob, 3), std::string("Bipolar"));
    CHECK(UiStyleCount(UiElementType::Slider) == 4);
    CHECK_EQ(UiStyleName(UiElementType::Slider, 1), std::string("Vertical"));
    CHECK_EQ(UiStyleName(UiElementType::Slider, 2), std::string("Bipolar"));
    CHECK_EQ(UiStyleName(UiElementType::Slider, 3), std::string("Bipolar Vertical"));
    CHECK(UiStyleCount(UiElementType::Toggle) == 3);
    CHECK_EQ(UiStyleName(UiElementType::Toggle, 0), std::string("Pill"));
    CHECK_EQ(UiStyleName(UiElementType::Toggle, 1), std::string("Checkbox"));
    CHECK_EQ(UiStyleName(UiElementType::Toggle, 2), std::string("Icon"));
    CHECK_EQ(UiStyleName(UiElementType::IconToggle, 0), std::string("Default"));
    CHECK_EQ(UiStyleName(UiElementType::Label, 1), std::string("Display"));
    CHECK_EQ(UiStyleName(UiElementType::Label, 7), std::string("Readout"));
    CHECK_EQ(UiStyleName(UiElementType::Footswitch, 1), std::string("Action"));
    CHECK(UiStyleCount(UiElementType::Meter) == 4);
    CHECK_EQ(UiStyleName(UiElementType::Meter, 1), std::string("Mono"));
    CHECK_EQ(UiStyleName(UiElementType::Meter, 2), std::string("Horizontal"));
    CHECK_EQ(UiStyleName(UiElementType::Meter, 3), std::string("Compact"));
    CHECK_EQ(UiStyleName(UiElementType::Image, 0), std::string("Fit"));
    CHECK(UiStyleName(UiElementType::Image, 9) == nullptr);

    UiElementType type;
    CHECK(!galah::iplug::UiElementTypeFromName("selector", type));
    CHECK(galah::iplug::UiElementTypeFromName("icon_toggle", type));
    CHECK(type == UiElementType::IconToggle);
  }

  // A fresh UI spec starts with the standard canvas size, and every control
  // type has a positive standard size for newly added elements.
  {
    UiSpec spec;
    CHECK_EQ(spec.width, 960);
    CHECK_EQ(spec.height, 640);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson("{}", loaded, error));
    CHECK_EQ(loaded.width, 960);
    CHECK_EQ(loaded.height, 640);

    UiElement fresh;
    CHECK_NEAR(fresh.width, 100.f, 1e-6f);
    CHECK_NEAR(fresh.height, 100.f, 1e-6f);

    const auto knob = galah::iplug::DefaultUiElementSize(UiElementType::Knob);
    CHECK_NEAR(knob.width, 100.f, 1e-6f);
    CHECK_NEAR(knob.height, 100.f, 1e-6f);

    const auto slider = galah::iplug::DefaultUiElementSize(UiElementType::Slider);
    CHECK_NEAR(slider.width, 200.f, 1e-6f);
    CHECK_NEAR(slider.height, 40.f, 1e-6f);

    for (const UiElementType type :
         {UiElementType::Knob, UiElementType::Slider, UiElementType::Button,
          UiElementType::IconButton, UiElementType::Toggle, UiElementType::IconToggle,
          UiElementType::Meter, UiElementType::Label, UiElementType::Panel, UiElementType::Tab,
          UiElementType::Footswitch, UiElementType::Led, UiElementType::Image,
          UiElementType::FileSelector, UiElementType::Tuner})
    {
      const auto size = galah::iplug::DefaultUiElementSize(type);
      CHECK(size.width > 0.f);
      CHECK(size.height > 0.f);
    }
  }

  // Validation: unknown parameter, bad style, an image without an asset.
  {
    std::vector<galah::ExposedParameter> exposed;
    galah::ExposedParameter parameter;
    parameter.id = "drive";
    parameter.path = "n0/gain";
    exposed.push_back(parameter);

    UiSpec spec;
    spec.width = 200;
    spec.height = 200;

    UiElement knob;
    knob.id = "knob";
    knob.type = UiElementType::Knob;
    knob.width = 10.f;
    knob.height = 10.f;
    knob.parameter = "missing";
    spec.elements.push_back(knob);

    UiElement image;
    image.id = "logo";
    image.type = UiElementType::Image;
    image.width = 10.f;
    image.height = 10.f;
    image.style = 7;
    spec.elements.push_back(image);

    std::vector<std::string> errors;
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
    CHECK(errors.size() >= 3);
  }

  // Button actions and LED polarity round-trip, and validation requires a
  // parameter for footswitch/led elements and a parameter or action for a
  // button.
  {
    UiSpec spec;
    spec.width = 100;
    spec.height = 100;
    UiElement button;
    button.id = "normalize";
    button.type = UiElementType::Button;
    button.width = 40.f;
    button.height = 20.f;
    button.text = "NORMALIZE";
    button.action = "normalize-output";
    spec.elements.push_back(button);

    UiElement led;
    led.id = "led";
    led.type = UiElementType::Led;
    led.width = 10.f;
    led.height = 10.f;
    led.parameter = "bypass";
    led.style = 1;
    spec.elements.push_back(led);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 2);

    if (loaded.elements.size() == 2)
    {
      CHECK_EQ(loaded.elements[0].action, std::string("normalize-output"));
      CHECK_EQ(loaded.elements[1].parameter, std::string("bypass"));
      CHECK_EQ(loaded.elements[1].style, 1);
    }

    CHECK_EQ(UiStyleCount(UiElementType::Led), 2);
    CHECK_EQ(UiStyleName(UiElementType::Led, 1), std::string("On When Low"));

    std::vector<galah::ExposedParameter> exposed;
    galah::ExposedParameter parameter;
    parameter.id = "bypass";
    parameter.path = "n0/select";
    exposed.push_back(parameter);

    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, exposed, {}, errors));
    CHECK(errors.empty());

    UiElement unbound;
    unbound.id = "unbound";
    unbound.type = UiElementType::Footswitch;
    unbound.width = 10.f;
    unbound.height = 10.f;
    spec.elements.push_back(unbound);
    UiElement bareButton;
    bareButton.id = "bare";
    bareButton.type = UiElementType::Button;
    bareButton.width = 10.f;
    bareButton.height = 10.f;
    spec.elements.push_back(bareButton);
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
    CHECK(errors.size() >= 2);
  }

  // Action-bound footswitch, icon toggle and tuner round-trip and validate;
  // new optional v4 fields (design/LED/center fill/icons) travel with them.
  {
    UiSpec spec;
    spec.width = 400;
    spec.height = 200;

    UiElement tap;
    tap.id = "tap";
    tap.type = UiElementType::Footswitch;
    tap.width = 80.f;
    tap.height = 80.f;
    tap.style = 1;
    tap.action = "tap-tempo";
    tap.design = 2;
    tap.led = true;
    tap.text = "TAP";
    spec.elements.push_back(tap);

    UiElement phase;
    phase.id = "phase";
    phase.type = UiElementType::IconToggle;
    phase.width = 120.f;
    phase.height = 32.f;
    phase.parameter = "phase";
    phase.text = "Phase Invert";
    phase.offIcon = "phase";
    phase.onIcon = "phase";
    spec.elements.push_back(phase);

    UiElement knob;
    knob.id = "drive";
    knob.type = UiElementType::Knob;
    knob.width = 100.f;
    knob.height = 100.f;
    knob.parameter = "drive";
    knob.centerFill = true;
    spec.elements.push_back(knob);

    UiElement toggle;
    toggle.id = "bypass";
    toggle.type = UiElementType::Toggle;
    toggle.width = 160.f;
    toggle.height = 32.f;
    toggle.parameter = "bypass";
    toggle.style = 2;
    toggle.offIcon = "mono";
    toggle.onIcon = "stereo";
    spec.elements.push_back(toggle);

    UiElement tuner;
    tuner.id = "tuner";
    tuner.type = UiElementType::Tuner;
    tuner.width = 240.f;
    tuner.height = 120.f;
    tuner.parameter = "frequency";
    tuner.parameterRight = "level";
    spec.elements.push_back(tuner);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 5);

    if (loaded.elements.size() == 5)
    {
      CHECK_EQ(UiElementTypeName(loaded.elements[0].type), std::string("footswitch"));
      CHECK_EQ(loaded.elements[0].style, 1);
      CHECK_EQ(loaded.elements[0].action, std::string("tap-tempo"));
      CHECK_EQ(loaded.elements[0].design, 2);
      CHECK(loaded.elements[0].led);
      CHECK_EQ(loaded.elements[0].text, std::string("TAP"));
      CHECK_EQ(UiElementTypeName(loaded.elements[1].type), std::string("icon_toggle"));
      CHECK_EQ(loaded.elements[1].parameter, std::string("phase"));
      CHECK_EQ(loaded.elements[1].offIcon, std::string("phase"));
      CHECK_EQ(loaded.elements[1].onIcon, std::string("phase"));
      CHECK(loaded.elements[2].centerFill);
      CHECK_EQ(loaded.elements[2].parameter, std::string("drive"));
      CHECK_EQ(loaded.elements[3].style, 2);
      CHECK_EQ(loaded.elements[3].offIcon, std::string("mono"));
      CHECK_EQ(loaded.elements[3].onIcon, std::string("stereo"));
      CHECK_EQ(UiElementTypeName(loaded.elements[4].type), std::string("tuner"));
      CHECK_EQ(loaded.elements[4].parameter, std::string("frequency"));
      CHECK_EQ(loaded.elements[4].parameterRight, std::string("level"));
    }

    std::vector<galah::ExposedParameter> exposed;
    for (const char* id : {"phase", "drive", "bypass", "frequency", "level"})
    {
      galah::ExposedParameter parameter;
      parameter.id = id;
      parameter.path = std::string("n0/") + id;
      exposed.push_back(parameter);
    }

    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, exposed, {}, errors));
    CHECK(errors.empty());

    UiElement emptyAction = tap;
    emptyAction.action.clear();
    spec.elements[0] = emptyAction;
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
    spec.elements[0] = tap;

    UiElement badDesign = tap;
    badDesign.design = 9;
    spec.elements[0] = badDesign;
    errors.clear();
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
    spec.elements[0] = tap;

    UiElement badIcon = phase;
    badIcon.onIcon = "not_an_icon";
    spec.elements[1] = badIcon;
    errors.clear();
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
    spec.elements[1] = phase;

    UiElement unboundPhase = phase;
    unboundPhase.parameter.clear();
    UiElement unboundTuner = tuner;
    unboundTuner.parameter.clear();
    spec.elements[1] = unboundPhase;
    spec.elements[4] = unboundTuner;
    errors.clear();
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
  }

  // Meter dB defaults and per-meter overrides resolve element -> product ->
  // built-in, and invalid ranges are reported.
  {
    UiSpec spec;
    spec.width = 200;
    spec.height = 200;
    UiElement meter;
    meter.id = "out";
    meter.type = UiElementType::Meter;
    meter.parameter = "out";
    meter.width = 80.f;
    meter.height = 140.f;
    spec.elements.push_back(meter);

    std::vector<galah::ExposedParameter> exposed;
    galah::ExposedParameter parameter;
    parameter.id = "out";
    parameter.path = "n0/level";
    exposed.push_back(parameter);

    auto resolved = galah::iplug::ResolveUiMeterSettings(spec, spec.elements[0]);
    CHECK_NEAR(resolved.lowDb, -48.0, 1e-9);
    CHECK_NEAR(resolved.highDb, 6.0, 1e-9);
    CHECK_NEAR(resolved.idealLowDb, -16.0, 1e-9);
    CHECK_NEAR(resolved.idealHighDb, -8.0, 1e-9);

    spec.meter.lowDb = -60.0;
    spec.meter.highDb = 3.0;
    spec.meter.idealLowDb = -20.0;
    spec.meter.idealHighDb = -10.0;
    spec.elements[0].meter.idealLowDb = -18.0;

    resolved = galah::iplug::ResolveUiMeterSettings(spec, spec.elements[0]);
    CHECK_NEAR(resolved.lowDb, -60.0, 1e-9);
    CHECK_NEAR(resolved.highDb, 3.0, 1e-9);
    CHECK_NEAR(resolved.idealLowDb, -18.0, 1e-9);
    CHECK_NEAR(resolved.idealHighDb, -10.0, 1e-9);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK(loaded.meter.lowDb.has_value());
    CHECK(loaded.elements[0].meter.idealLowDb.has_value());
    resolved = galah::iplug::ResolveUiMeterSettings(loaded, loaded.elements[0]);
    CHECK_NEAR(resolved.lowDb, -60.0, 1e-9);
    CHECK_NEAR(resolved.idealHighDb, -10.0, 1e-9);

    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, exposed, {}, errors));
    CHECK(errors.empty());

    spec.elements[0].meter.idealLowDb = 5.0;
    errors.clear();
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));

    spec.elements[0].meter = {};
    spec.meter.lowDb = 4.0;
    spec.meter.highDb = 4.0;
    errors.clear();
    CHECK(!galah::iplug::ValidateUi(spec, exposed, {}, errors));
  }

  // FileSelector elements round-trip and validate against exposed files, not
  // numeric exposed parameters.
  {
    UiSpec spec;
    spec.width = 300;
    spec.height = 200;
    UiElement selector;
    selector.id = "modelSelector";
    selector.type = UiElementType::FileSelector;
    selector.width = 200.f;
    selector.height = 36.f;
    selector.parameter = "model";
    selector.text = "Choose...";
    spec.elements.push_back(selector);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 1);

    if (loaded.elements.size() == 1)
    {
      CHECK(loaded.elements[0].type == UiElementType::FileSelector);
      CHECK_EQ(UiElementTypeName(loaded.elements[0].type), std::string("file_selector"));
      CHECK_EQ(loaded.elements[0].parameter, std::string("model"));
      CHECK_EQ(loaded.elements[0].text, std::string("Choose..."));
    }

    galah::ExposedFile file;
    file.id = "model";
    file.name = "Amp model";
    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, {}, {file}, errors));
    CHECK(errors.empty());
    CHECK(!galah::iplug::ValidateUi(spec, {}, {}, errors));
    errors.clear();

    selector.parameter = "";
    spec.elements[0] = selector;
    CHECK(!galah::iplug::ValidateUi(spec, {}, {file}, errors));
    errors.clear();

    // A numeric exposed parameter with the same id does not satisfy a file
    // selector (that id belongs to the exposed file namespace only).
    selector.parameter = "model";
    spec.elements[0] = selector;
    galah::ExposedParameter parameter;
    parameter.id = "drive";
    parameter.name = "Drive";
    CHECK(!galah::iplug::ValidateUi(spec, {parameter}, {}, errors));
  }

  // Icon buttons bind an action and single icon; exposed action ids validate
  // through the action list.
  {
    UiSpec spec;
    UiElement button;
    button.id = "calibrate";
    button.type = UiElementType::IconButton;
    button.width = 48.f;
    button.height = 48.f;
    button.action = "exposed:normalize_nam";
    button.icon = "calibrate";
    spec.elements.push_back(button);

    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson(SaveUiJson(spec), loaded, error));
    CHECK_EQ(static_cast<int>(loaded.elements.size()), 1);

    if (loaded.elements.size() == 1)
    {
      CHECK_EQ(UiElementTypeName(loaded.elements[0].type), std::string("icon_button"));
      CHECK_EQ(loaded.elements[0].action, std::string("exposed:normalize_nam"));
      CHECK_EQ(loaded.elements[0].icon, std::string("calibrate"));
    }

    galah::ExposedAction action;
    action.id = "normalize_nam";
    action.name = "Normalize NAM";
    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, {}, {}, {action}, errors));
    CHECK(errors.empty());
    action.id = "other";
    CHECK(!galah::iplug::ValidateUi(spec, {}, {}, {action}, errors));

    for (std::string& message : errors)
      (void)message;
    errors.clear();
    spec.elements[0].icon = "missing";
    CHECK(!galah::iplug::ValidateUi(spec, {}, {}, {}, errors));
  }

  // GraphDocument control wires round-trip.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t macro = document.AddNode("value", {0.f, 0.f});
    const std::uint64_t target = document.AddNode("gain", {100.f, 0.f});
    document.SetGraphInput(target, 0);
    document.SetGraphOutput(target, 0);
    CHECK(document.ConnectControl(macro, "value", target, "gain"));
    CHECK_EQ(document.Description().controlWires.size(), std::size_t{1});
    CHECK(document.Description().controlWires[0].fromNode == 0);
    CHECK(document.Description().controlWires[0].toNode == 1);

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadGraphDocumentJson(document.SaveGraphDocumentJson(), error));
    CHECK_EQ(loaded.Description().controlWires.size(), std::size_t{1});
    CHECK(loaded.RemoveControlWire(0));
    CHECK(loaded.Description().controlWires.empty());
  }

  // The UI element lookup table stays in sync with the element/style registry.
#ifdef GALAH_DOCS_DIR
  {
    std::ifstream document(std::string(GALAH_DOCS_DIR) + "/design/ui-elements.md");
    CHECK(document.good());
    std::stringstream buffer;
    buffer << document.rdbuf();
    const std::string text = buffer.str();
    const UiElementType types[] = {
      UiElementType::Knob, UiElementType::Slider, UiElementType::Button,
      UiElementType::IconButton, UiElementType::Toggle, UiElementType::IconToggle,
      UiElementType::Meter, UiElementType::Label, UiElementType::Panel, UiElementType::Tab,
      UiElementType::Footswitch, UiElementType::Led, UiElementType::Image,
      UiElementType::FileSelector, UiElementType::Tuner};

    for (const UiElementType type : types)
    {
      const std::string token = std::string("`") + UiElementTypeName(type) + "`";
      CHECK(text.find(token) != std::string::npos);

      for (int style = 0; style < UiStyleCount(type); ++style)
      {
        const char* name = UiStyleName(type, style);
        CHECK(name != nullptr);

        if (name != nullptr)
        {
          const std::string styleToken = std::string("`") + name + "`";
          CHECK(text.find(styleToken) != std::string::npos);
        }
      }
    }
  }
#endif

}
