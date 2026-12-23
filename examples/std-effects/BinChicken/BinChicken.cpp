#include "BinChicken.h"

#include <string>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galahiplug/IconButtonControl.h"
#include "galahiplug/Icons.h"
#include "galahhost/ProductEditor.h"
#include "galahhost/ProductParameters.h"

#include "config.h"
#include "resources/resource.h"

#ifdef OS_WIN
#include <windows.h>
#endif

using namespace iplug;
using namespace igraphics;

// Embedded by galah_add_product() from BinChicken.galahlab.json.
extern const char* const kProductDocumentJson;

namespace
{
constexpr int kNumPresets = 1;

/** The product document, parsed once: its parameter count sizes the plugin. */
const galah::iplug::GraphDocument& ProductDocument()
{
  static const galah::iplug::GraphDocument document = []
  {
    galah::iplug::GraphDocument value;
    std::string error;

    if (!value.LoadDocumentJson(kProductDocumentJson, error))
      DBGMSG("Bin Chicken document: %s\n", error.c_str());

    return value;
  }();

  return document;
}
} // namespace

BinChicken::BinChicken(const InstanceInfo& info)
: galah::host::ProductPlugin(
    info, MakeConfig(galah::host::ProductParameterCount(ProductDocument()), kNumPresets),
    kProductDocumentJson)
{
  // The pedal's skin (mode, fonts) comes from the document's ui theme, applied
  // by the wrapper; this class only adds what the skin cannot express.

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };
#endif
}

#if IPLUG_EDITOR
void BinChicken::AttachEditor(IGraphics& graphics)
{
  graphics.AttachPanelBackground(mTheme.background);
  graphics.LoadFont("Roboto-Regular", ROBOTO_FN);
  graphics.LoadFont("SpaceGrotesk-Medium", SPACEGROTESK_FN);
  graphics.LoadFont(galah::iplug::kRemixIconFont, REMIXICON_FN);

  galah::host::AttachProductUi(graphics, Document(), mTheme,
                               [this](const std::string& id) { return HostIndex(id); },
                               FootswitchParameter());

  // Audio device settings belong to the app, not the product document.
  const IRECT bounds = graphics.GetBounds();
  const IRECT settingsRect(bounds.R - 40.f, bounds.T + 10.f, bounds.R - 10.f,
                           bounds.T + 40.f);
  const IText iconText =
    IText(mTheme.textNormal, EAlign::Center, mTheme.dimText)
      .WithFont(galah::iplug::kRemixIconFont);
  graphics.AttachControl(new galah::iplug::IconButtonControl(
    settingsRect,
    [](IControl* pControl)
    {
#ifdef OS_WIN
      if (HWND window = GetAncestor(static_cast<HWND>(pControl->GetUI()->GetWindow()), GA_ROOT))
        SendMessage(window, WM_COMMAND, MAKEWPARAM(ID_PREFERENCES, 0), 0);
#endif
    },
    galah::iplug::kIconRiSettings3Line, iconText, mTheme.text));
}
#endif
