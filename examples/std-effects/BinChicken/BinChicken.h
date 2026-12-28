#pragma once

#include "galahhost/ProductPlugin.h"

/**
 * Bin Chicken: the first Standard Line product. Its graph, exposed parameters,
 * state and editor come from BinChicken.galahstudio.zip through galahhost; this
 * class only supplies the skin.
 */
class BinChicken final : public galah::host::ProductPlugin
{
public:
  BinChicken(const ::iplug::InstanceInfo& info);

protected:
#if IPLUG_EDITOR
  void AttachEditor(::iplug::igraphics::IGraphics& graphics) override;
#endif
#if defined(APP_API)
  void OpenSettings() override;
#endif
};
