#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "galahiplug/GraphDocument.h"
#include "galahiplug/NodeCatalog.h"
#include "galahiplug/ParameterField.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Node-graph editor surface: draws the document and edits it with the mouse.
 *
 * - left click a node selects it, dragging its header moves it
 * - drag empty space (or the wheel) pans the canvas
 * - drag from an output port to an input port to connect
 * - drag from the "in" node to a node input to feed it from the graph input,
 *   and from a node output to the "out" node to expose it
 * - click an input port to disconnect what feeds it
 * - click a parameter value to edit it (text entry, or a menu for enums)
 * - click the trash can in a node's footer to remove it
 *
 * Icons are drawn with the Remix Icon font (`kRemixIconFont`), so the editor
 * that attaches this control must load `remixicon.ttf` first.
 */
class GraphCanvasControl final : public ::iplug::igraphics::IControl
{
public:
  GraphCanvasControl(const ::iplug::igraphics::IRECT& bounds, GraphDocument& document,
                     const NodeCatalog& catalog, const ::galah::iplug::Theme& theme);

  void Draw(::iplug::igraphics::IGraphics& g) override;
  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseDrag(float x, float y, float dX, float dY,
                   const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseOver(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseOut() override;
  void OnMouseWheel(float x, float y, const ::iplug::igraphics::IMouseMod& mod,
                    float d) override;
  void OnTextEntryCompletion(const char* str, int valIdx) override;
  void OnPopupMenuSelection(::iplug::igraphics::IPopupMenu* pSelectedMenu,
                            int valIdx) override;

  /** A structural edit happened: the owner should rebuild the runtime graph. */
  std::function<void()> OnStructureChanged;
  /** A parameter value was edited on the canvas. */
  std::function<void(std::uint64_t, const std::string&, double)> OnParameterChanged;
  /** A node asked for a file: (node, state key, extension). */
  std::function<void(std::uint64_t, const std::string&, const std::string&)> OnRequestFile;

  static constexpr float kNodeWidth = 190.f;

private:
  struct Hit
  {
    std::uint64_t node = 0;
    int port = -1;
    int parameter = -1;
    bool output = false;
    bool remove = false;
    bool file = false;
  };

  Hit HitTest(float x, float y) const;
  const NodeDesc* FindNode(std::uint64_t id) const;
  bool IsBoundary(std::uint64_t id) const;
  ::iplug::igraphics::IRECT NodeBounds(std::uint64_t id) const;
  float NodeHeight(const NodeTypeInfo& info) const;
  ::iplug::igraphics::IRECT ParameterRowBounds(std::uint64_t id, int row) const;
  ::iplug::igraphics::IRECT ParameterValueBounds(std::uint64_t id, int row) const;
  ::iplug::igraphics::IRECT TrashBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT FileIconBounds(std::uint64_t id) const;
  std::pair<float, float> PortCenter(std::uint64_t id, int port, bool output) const;
  void DrawWire(::iplug::igraphics::IGraphics& g, std::pair<float, float> from,
                std::pair<float, float> to, const ::iplug::igraphics::IColor& color,
                float thickness) const;
  void RebuildFields();
  ::galah::iplug::ParameterField* FindField(std::uint64_t id, int row) const;

  GraphDocument& mDocument;
  const NodeCatalog& mCatalog;
  const ::galah::iplug::Theme& mTheme;

  enum class Drag
  {
    None,
    Move,
    Wire,
    Pan
  };

  Drag mDrag = Drag::None;
  std::uint64_t mDragNode = 0;
  GraphDocument::Position mDragOrigin;
  float mGrabX = 0.f;
  float mGrabY = 0.f;
  int mWireFromPort = -1;
  float mWireX = 0.f;
  float mWireY = 0.f;
  float mPanX = 0.f;
  float mPanY = 0.f;
  // Node whose trash affordance is under the mouse (0 when none).
  std::uint64_t mHoverTrash = 0;
  // Editable parameter rows, rebuilt when the document's structure changes.
  std::map<std::pair<std::uint64_t, int>, std::unique_ptr<::galah::iplug::ParameterField>>
    mFields;
  int mFieldsRevision = -1;
  ::galah::iplug::ParameterField* mActiveField = nullptr;
};
} // namespace galah::iplug
