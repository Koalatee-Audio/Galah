#include "LoaderTest.h"

#include <cstddef>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galahiplug/StudioProject.h"
#include "galahhost/ProductParameters.h"

#include "config.h"
#include "resources/resource.h"

using namespace iplug;
using namespace igraphics;

extern const unsigned char kProductArchiveData[];
extern const int kProductArchiveSize;

namespace
{
constexpr int kNumPresets = 1;

int LoaderTestParameterCount()
{
  static const int count = []
  {
    galah::iplug::StudioProject project;
    std::string error;
    const std::vector<unsigned char> archive(
      kProductArchiveData,
      kProductArchiveData + static_cast<std::size_t>(kProductArchiveSize));

    if (!project.LoadArchive(archive, error))
      DBGMSG("Loader Test archive: %s\n", error.c_str());

    return galah::host::ProductParameterCount(project.Graph().ExposedParameters());
  }();

  return count;
}
} // namespace

LoaderTest::LoaderTest(const InstanceInfo& info)
: galah::host::ProductPlugin(info, MakeConfig(LoaderTestParameterCount(), kNumPresets),
                             kProductArchiveData, kProductArchiveSize)
{
#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };
#endif
}

#if IPLUG_EDITOR
void LoaderTest::AttachEditor(IGraphics& graphics)
{
  graphics.AttachPanelBackground(mTheme.background);
  AttachDocumentUi(graphics);
}
#endif
