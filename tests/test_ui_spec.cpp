#include "galahiplug/UiSpec.h"

#include <string>

#include "test_harness.h"

void RunUiSpecChecks()
{
  using galah::iplug::LoadUiJson;
  using galah::iplug::SaveUiJson;
  using galah::iplug::UiElementType;
  using galah::iplug::UiSpec;
  using galah::iplug::UiTheme;

  // The theme and the elements round-trip.
  {
    UiSpec spec;
    spec.width = 420;
    spec.height = 620;
    spec.theme.mode = UiTheme::Mode::Light;
    spec.theme.fontBody = "Roboto-Regular";
    spec.theme.fontDisplay = "SpaceGrotesk-Medium";
    spec.elements.push_back(
      {"knob1", UiElementType::Knob, 10.f, 20.f, 100.f, 90.f, "drive", "", 0});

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

  // A document without a theme gets the dark default and default fonts.
  {
    UiSpec loaded;
    std::string error;
    CHECK(LoadUiJson("{ \"width\": 100, \"height\": 80 }", loaded, error));
    CHECK(loaded.theme.mode == UiTheme::Mode::Dark);
    CHECK(loaded.theme.fontBody.empty());
    CHECK(loaded.theme.fontDisplay.empty());
  }

  // An unknown mode is reported, not guessed.
  {
    UiSpec loaded;
    std::string error;
    CHECK(!LoadUiJson("{ \"theme\": { \"mode\": \"sepia\" } }", loaded, error));
    CHECK(!error.empty());
  }
}
