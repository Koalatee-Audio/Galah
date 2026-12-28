#pragma once

#include "galahhost/ProductPlugin.h"

/** Minimal product hosting the NAM/IR loader nodes with file selectors. */
class LoaderTest final : public galah::host::ProductPlugin
{
public:
  LoaderTest(const ::iplug::InstanceInfo& info);

protected:
#if IPLUG_EDITOR
  void AttachEditor(::iplug::igraphics::IGraphics& graphics) override;
#endif
};
