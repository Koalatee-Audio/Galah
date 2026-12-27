#include "galahiplug/UiSpec.h"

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
    CHECK(UiStyleCount(UiElementType::Knob) == 1);
    CHECK_EQ(UiStyleName(UiElementType::Label, 1), std::string("Display"));
    CHECK_EQ(UiStyleName(UiElementType::Image, 0), std::string("Fit"));
    CHECK(UiStyleName(UiElementType::Image, 9) == nullptr);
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
          UiElementType::Toggle, UiElementType::Meter, UiElementType::Label,
          UiElementType::Panel, UiElementType::Tab, UiElementType::Footswitch,
          UiElementType::Led, UiElementType::Image})
    {
      const auto size = galah::iplug::DefaultUiElementSize(type);
      CHECK(size.width > 0.f);
      CHECK(size.height > 0.f);
    }
  }

  // Validation: unknown parameter, bad style, an image without an asset.
  {
    galah::ProductDescriptor product;
    galah::ExposedParameter parameter;
    parameter.id = "drive";
    parameter.path = "n0/gain";
    product.parameters.push_back(parameter);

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
    CHECK(!galah::iplug::ValidateUi(spec, product, errors));
    CHECK(errors.size() >= 3);
  }

  // The editor document carries the v5 UI spec: the theme overrides, the
  // image asset and the meter's right binding survive a save/load, and older
  // documents still load.
  {
    galah::iplug::GraphDocument document;
    document.Ui().width = 300;
    document.Ui().height = 200;
    document.Ui().theme.mode = UiTheme::Mode::Custom;
    document.Ui().theme.palette = galah::iplug::UiPalette{};
    document.Ui().theme.palette->accent = {1, 2, 3, 255};
    document.Ui().theme.sizes = galah::iplug::UiTypeScale{};
    document.Ui().theme.sizes->textTitle = 40.f;

    UiElement image;
    image.id = "logo";
    image.type = UiElementType::Image;
    image.width = 30.f;
    image.height = 20.f;
    image.asset = "logo.png";
    image.style = 1;
    document.Ui().elements.push_back(image);

    UiElement meter;
    meter.id = "meter";
    meter.type = UiElementType::Meter;
    meter.width = 10.f;
    meter.height = 50.f;
    meter.parameter = "outL";
    meter.parameterRight = "outR";
    document.Ui().elements.push_back(meter);

    const std::string json = document.SaveDocumentJson();
    CHECK(json.find("\"version\": 7") != std::string::npos);

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadDocumentJson(json, error));
    CHECK(loaded.Ui().theme.mode == UiTheme::Mode::Custom);
    CHECK(loaded.Ui().theme.palette.has_value());
    CHECK(loaded.Ui().theme.sizes.has_value());
    CHECK_EQ(static_cast<int>(loaded.Ui().elements.size()), 2);

    if (!loaded.Ui().elements.empty())
    {
      CHECK_EQ(loaded.Ui().elements[0].asset, std::string("logo.png"));
      CHECK_EQ(loaded.Ui().elements[0].style, 1);
    }

    // Older documents still load: v6 (before exposed displayScale), v5
    // (named action field), v4 and v3.
    const std::size_t versionPos = json.rfind("\"version\": 7");
    CHECK(versionPos != std::string::npos);

    for (const char* version :
         {"\"version\": 6", "\"version\": 5", "\"version\": 4", "\"version\": 3"})
    {
      std::string older = json;

      if (versionPos != std::string::npos)
        older.replace(versionPos, 12, version);

      galah::iplug::GraphDocument fromOlder;
      CHECK(fromOlder.LoadDocumentJson(older, error));
      CHECK_EQ(fromOlder.Ui().width, 300);
    }
  }

  // A v5 document's product-level macros and calculations migrate into logic
  // nodes and control wires when it loads.
  {
    galah::GraphDesc graph;
    graph.nodes = {{.typeId = "gain"}, {.typeId = "svf"}};
    graph.inputs = {{0, 0}};
    graph.outputs = {{1, 0}};
    const std::string legacy =
      std::string("{\"version\": 5, \"graph\": ") + galah::SaveGraphJson(graph) +
      ", \"parameters\": [], "
      "\"macros\": [{\"id\": \"drive\", \"name\": \"Drive\", \"min\": 0, \"max\": 1, "
      "\"default\": 0.5, \"targets\": [{\"path\": \"n0/gain\", \"scale\": 2, "
      "\"offset\": 0.5}]}], "
      "\"calculations\": [{\"target\": \"n1/q\", \"kind\": \"tempo_sync\", "
      "\"arguments\": {\"division\": \"1/32\"}}]}";

    galah::iplug::GraphDocument migrated;
    std::string error;
    CHECK(migrated.LoadDocumentJson(legacy, error));
    CHECK_EQ(static_cast<int>(migrated.Description().nodes.size()), 5);
    CHECK_EQ(static_cast<int>(migrated.Product().parameters.size()), 1);
    CHECK_EQ(static_cast<int>(migrated.Description().controlWires.size()), 3);

    if (migrated.Description().nodes.size() == 5)
    {
      CHECK_EQ(migrated.Description().nodes[2].typeId, std::string("value"));
      CHECK_EQ(migrated.Description().nodes[3].typeId, std::string("scale_offset"));
      CHECK_EQ(migrated.Description().nodes[4].typeId, std::string("tempo_sync"));
    }

    if (!migrated.Product().parameters.empty())
    {
      CHECK_EQ(migrated.Product().parameters[0].id, std::string("drive"));
      CHECK_EQ(migrated.Product().parameters[0].path, std::string("n2/value"));
    }

    if (migrated.Description().controlWires.size() == 3)
    {
      CHECK_EQ(migrated.Description().controlWires[0].fromNode, 2);
      CHECK_EQ(migrated.Description().controlWires[0].toNode, 3);
      CHECK_EQ(migrated.Description().controlWires[0].toParameter, std::string("input"));
      CHECK_EQ(migrated.Description().controlWires[1].fromNode, 3);
      CHECK_EQ(migrated.Description().controlWires[1].toNode, 0);
      CHECK_EQ(migrated.Description().controlWires[2].fromNode, 4);
      CHECK_EQ(migrated.Description().controlWires[2].toNode, 1);
      CHECK_EQ(migrated.Description().controlWires[2].toParameter, std::string("q"));
    }

    // Saving writes the current graph with no legacy macro/calculation sections.
    const std::string saved = migrated.SaveDocumentJson();
    CHECK(saved.find("\"macros\"") == std::string::npos);
    CHECK(saved.find("\"calculations\"") == std::string::npos);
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

    galah::ProductDescriptor product;
    galah::ExposedParameter parameter;
    parameter.id = "bypass";
    parameter.path = "n0/select";
    product.parameters.push_back(parameter);

    std::vector<std::string> errors;
    CHECK(galah::iplug::ValidateUi(spec, product, errors));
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
    CHECK(!galah::iplug::ValidateUi(spec, product, errors));
    CHECK(errors.size() >= 2);
  }

  // GraphDocument control wires and the external input layout round-trip.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t macro = document.AddNode("value", {0.f, 0.f});
    const std::uint64_t target = document.AddNode("gain", {100.f, 0.f});
    document.SetGraphInput(target, 0);
    document.SetGraphOutput(target, 0);
    CHECK(document.SetGraphInputLayout(galah::ChannelLayout::Stereo));
    CHECK(document.ConnectControl(macro, "value", target, "gain"));
    CHECK_EQ(document.Description().controlWires.size(), std::size_t{1});
    CHECK(document.Description().controlWires[0].fromNode == 0);
    CHECK(document.Description().controlWires[0].toNode == 1);

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadDocumentJson(document.SaveDocumentJson(), error));
    CHECK(loaded.GraphInputLayout() == galah::ChannelLayout::Stereo);
    CHECK_EQ(loaded.Description().controlWires.size(), std::size_t{1});
    CHECK(loaded.RemoveControlWire(0));
    CHECK(loaded.Description().controlWires.empty());
  }

  // Exposed parameter paths follow node removal, and an entry whose own node
  // is removed is dropped instead of pointing at whatever slid into its slot.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t first = document.AddNode("value", {0.f, 0.f});
    const std::uint64_t second = document.AddNode("value", {100.f, 0.f});
    const std::uint64_t target = document.AddNode("gain", {200.f, 0.f});
    document.SetGraphInput(target, 0);
    document.SetGraphOutput(target, 0);

    galah::ExposedParameter firstParameter;
    firstParameter.id = "first";
    firstParameter.path = "n0/value";
    document.Product().parameters.push_back(firstParameter);

    galah::ExposedParameter secondParameter;
    secondParameter.id = "second";
    secondParameter.path = "n1/value";
    document.Product().parameters.push_back(secondParameter);

    CHECK(document.RemoveNode(first));
    CHECK_EQ(document.Product().parameters.size(), std::size_t{1});

    if (document.Product().parameters.size() == 1)
    {
      CHECK_EQ(document.Product().parameters[0].id, std::string("second"));
      CHECK_EQ(document.Product().parameters[0].path, std::string("n0/value"));
      CHECK_EQ(document.Description().nodes[0].id, second);
    }

    CHECK(document.RemoveNode(second));
    CHECK(document.Product().parameters.empty());
  }

  // Exposure lookup distinguishes a direct host value, a value driven by an
  // exposed source, a value driven by unexposed logic, and an ordinary value.
  {
    using Kind = galah::iplug::GraphDocument::ParameterExposure::Kind;
    galah::iplug::GraphDocument document;
    const std::uint64_t source = document.AddNode("value", {0.f, 0.f});
    const std::uint64_t logic = document.AddNode("value", {0.f, 80.f});
    const std::uint64_t math = document.AddNode("math", {100.f, 80.f});
    const std::uint64_t target = document.AddNode("gain", {200.f, 0.f});
    document.SetGraphInput(target, 0);
    document.SetGraphOutput(target, 0);
    CHECK(document.ConnectControl(logic, "value", math, "a"));
    CHECK(document.ConnectControl(source, "value", target, "gain"));

    galah::ExposedParameter exposed;
    exposed.id = "drive";
    exposed.path = "n0/value";
    document.Product().parameters.push_back(exposed);

    const auto direct = document.ExposureOf(0, "value");
    CHECK(direct.kind == Kind::Direct);
    CHECK_EQ(direct.exposedId, std::string("drive"));
    CHECK_EQ(direct.sourcePath, std::string("n0/value"));

    const auto drivenByExposed = document.ExposureOfPath("n3/gain");
    CHECK(drivenByExposed.kind == Kind::FromExposedSource);
    CHECK_EQ(drivenByExposed.exposedId, std::string("drive"));
    CHECK_EQ(drivenByExposed.sourcePath, std::string("n0/value"));

    const auto drivenByLogic = document.ExposureOfPath("n2/a");
    CHECK(drivenByLogic.kind == Kind::FromLogic);
    CHECK(drivenByLogic.exposedId.empty());
    CHECK_EQ(drivenByLogic.sourcePath, std::string("n1/value"));

    const auto ordinary = document.ExposureOfPath("n1/value");
    CHECK(ordinary.kind == Kind::None);
    CHECK(ordinary.exposedId.empty());
    CHECK(document.ExposureOfPath("bad").kind == Kind::None);
  }

  // Exposed type flags, value labels and display scale survive the document
  // codec; v6 documents without displayScale load with the neutral scale 1.0.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t value = document.AddNode("value", {0.f, 0.f});
    const std::uint64_t target = document.AddNode("gain", {200.f, 0.f});
    document.SetGraphInput(target, 0);
    document.SetGraphOutput(target, 0);
    CHECK(document.ConnectControl(value, "value", target, "gain"));

    galah::ExposedParameter toggle;
    toggle.id = "bypass";
    toggle.path = "n0/value";
    toggle.name = "Bypass";
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.defaultValue = 1.0;
    toggle.unit = "%";
    toggle.displayScale = 100.0;
    toggle.flags =
      galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean;
    toggle.valueLabels = {"Off", "On"};
    document.Product().parameters.push_back(toggle);

    const std::string json = document.SaveDocumentJson();
    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadDocumentJson(json, error));
    CHECK_EQ(loaded.Product().parameters.size(), std::size_t{1});

    if (loaded.Product().parameters.size() == 1)
    {
      const galah::ExposedParameter& parameter = loaded.Product().parameters[0];
      CHECK(galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean));
      CHECK(galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped));
      CHECK_EQ(parameter.valueLabels.size(), std::size_t{2});
      CHECK_EQ(parameter.valueLabels[0], std::string("Off"));
      CHECK_EQ(parameter.valueLabels[1], std::string("On"));
      CHECK_EQ(parameter.unit, std::string("%"));
      CHECK_EQ(parameter.displayScale, 100.0);
    }

    std::string legacy = json;
    const std::string version = "\"version\": 7";
    const std::size_t versionPos = legacy.rfind(version);
    CHECK(versionPos != std::string::npos);

    if (versionPos != std::string::npos)
      legacy.replace(versionPos, version.size(), "\"version\": 6");

    const std::string scale = "\"displayScale\": 100.0,";
    const std::size_t scalePos = legacy.find(scale);
    CHECK(scalePos != std::string::npos);

    if (scalePos != std::string::npos)
      legacy.erase(scalePos, scale.size());

    galah::iplug::GraphDocument migrated;
    CHECK(migrated.LoadDocumentJson(legacy, error));
    CHECK_EQ(migrated.Product().parameters.size(), std::size_t{1});

    if (migrated.Product().parameters.size() == 1)
      CHECK_EQ(migrated.Product().parameters[0].displayScale, 1.0);
  }
}

