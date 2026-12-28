#include "BinChicken.h"

#include <cstddef>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galahiplug/StudioProject.h"
#include "galahhost/ProductParameters.h"

#include "config.h"
#include "resources/resource.h"

#ifdef OS_WIN
#include <windows.h>
#endif

using namespace iplug;
using namespace igraphics;

// Embedded by galah_add_product() from BinChicken.galahstudio.zip.
extern const unsigned char kProductArchiveData[];
extern const int kProductArchiveSize;

namespace
{
constexpr int kNumPresets = 1;

/** The number of exposed host parameters in the archive, parsed once so it
 *  sizes the plugin config before the base class loads the archive itself. */
int BinChickenParameterCount()
{
  static const int count = []
  {
    galah::iplug::StudioProject project;
    std::string error;
    const std::vector<unsigned char> archive(
      kProductArchiveData,
      kProductArchiveData + static_cast<std::size_t>(kProductArchiveSize));

    if (!project.LoadArchive(archive, error))
      DBGMSG("Bin Chicken archive: %s\n", error.c_str());

    return galah::host::ProductParameterCount(project.Graph().ExposedParameters());
  }();

  return count;
}
} // namespace

BinChicken::BinChicken(const InstanceInfo& info)
: galah::host::ProductPlugin(info, MakeConfig(BinChickenParameterCount(), kNumPresets),
                             kProductArchiveData, kProductArchiveSize)
{
  // The pedal's skin (mode, fonts, palette) comes from the archive's project,
  // applied by the wrapper; this class only adds what the skin cannot express.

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

  // Fonts, images and the project's controls come from the wrapper; the
  // header (preset browser) and the standalone footer (status + settings) are
  // attached after this by ProductPlugin.
  AttachDocumentUi(graphics);
}

#if defined(APP_API)
void BinChicken::OpenSettings()
{
  // Audio device settings belong to the app, not the product archive.
#ifdef OS_WIN
  if (HWND window = GetAncestor(static_cast<HWND>(GetUI()->GetWindow()), GA_ROOT))
    SendMessage(window, WM_COMMAND, MAKEWPARAM(ID_PREFERENCES, 0), 0);
#endif
}
#endif
#endif
