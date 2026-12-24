#include "BinChicken.h"

#include <string>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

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

  // Fonts, images and the document's controls come from the wrapper; the
  // header (preset browser) and the standalone footer (status + settings) are
  // attached after this by ProductPlugin.
  AttachDocumentUi(graphics);
}

#if defined(APP_API)
void BinChicken::OpenSettings()
{
  // Audio device settings belong to the app, not the product document.
#ifdef OS_WIN
  if (HWND window = GetAncestor(static_cast<HWND>(GetUI()->GetWindow()), GA_ROOT))
    SendMessage(window, WM_COMMAND, MAKEWPARAM(ID_PREFERENCES, 0), 0);
#endif
}
#endif
#endif
