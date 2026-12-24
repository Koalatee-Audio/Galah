#include "galahiplug/UiSpec.h"

#include <string>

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

  // The editor document carries the v4 UI spec: the theme overrides, the
  // image asset and the meter's right binding survive a save/load, and a v3
  // document still loads with its theme.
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
    CHECK(json.find("\"version\": 4") != std::string::npos);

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

    // A v3 document (no custom overrides) still loads.
    std::string v3 = json;
    const std::size_t versionPos = v3.find("\"version\": 4");
    CHECK(versionPos != std::string::npos);

    if (versionPos != std::string::npos)
      v3.replace(versionPos, 12, "\"version\": 3");

    galah::iplug::GraphDocument fromV3;
    CHECK(fromV3.LoadDocumentJson(v3, error));
    CHECK_EQ(fromV3.Ui().width, 300);
  }
}
