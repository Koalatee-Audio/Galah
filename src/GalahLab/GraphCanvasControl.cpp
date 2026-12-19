#include "GraphCanvasControl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace galah::lab
{
namespace
{
using ::iplug::igraphics::EAlign;
using ::iplug::igraphics::IColor;
using ::iplug::igraphics::IGraphics;
using ::iplug::igraphics::IMouseMod;
using ::iplug::igraphics::IPattern;
using ::iplug::igraphics::IPopupMenu;
using ::iplug::igraphics::IRECT;
using ::iplug::igraphics::IText;

constexpr float kHeaderHeight = 32.f;
constexpr float kRowHeight = 24.f;
constexpr float kFooterHeight = 22.f;
constexpr float kPortRadius = 6.f;
constexpr float kPortHit = 10.f;
constexpr float kParameterInset = 14.f;
constexpr float kBoundaryWidth = 90.f;
constexpr float kBoundaryHeight = 46.f;

float Distance(float x1, float y1, float x2, float y2)
{
  const float dx = x2 - x1;
  const float dy = y2 - y1;
  return std::sqrt(dx * dx + dy * dy);
}

std::string UpperCase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));

  return text;
}

std::string FormatValue(const galah::ParameterDesc& desc, double value)
{
  char text[96] = {};

  if (!desc.valueLabels.empty() && value >= desc.minValue && value <= desc.maxValue)
  {
    const int label = static_cast<int>(std::llround(value - desc.minValue));

    if (label >= 0 && label < static_cast<int>(desc.valueLabels.size()))
    {
      std::snprintf(text, sizeof(text), "%s",
                    desc.valueLabels[static_cast<std::size_t>(label)].c_str());
      return text;
    }
  }

  // %.6g keeps ordinary audio values out of scientific notation (10000, not
  // 1e+04) while staying short enough for the field.
  if (desc.displayScale != 1.0)
  {
    // Keep the stored value first: it is what the user edits. "1.5 (150%)".
    std::snprintf(text, sizeof(text), "%.6g (%.6g%s)", value, value * desc.displayScale,
                  desc.unit.c_str());
  }
  else if (!desc.unit.empty())
  {
    std::snprintf(text, sizeof(text), "%.6g %s", value, desc.unit.c_str());
  }
  else
  {
    std::snprintf(text, sizeof(text), "%.6g", value);
  }

  return text;
}
} // namespace

GraphCanvasControl::GraphCanvasControl(const IRECT& bounds, GraphDocument& document,
                                       const NodeCatalog& catalog,
                                       const ::galah::iplug::Theme& theme)
: ::iplug::igraphics::IControl(bounds)
, mDocument(document)
, mCatalog(catalog)
, mTheme(theme)
{
}

const NodeDesc* GraphCanvasControl::FindNode(std::uint64_t id) const
{
  const int index = mDocument.IndexOf(id);
  return index >= 0 ? &mDocument.Description().nodes[static_cast<std::size_t>(index)] : nullptr;
}

bool GraphCanvasControl::IsBoundary(std::uint64_t id) const
{
  return id == GraphDocument::kGraphInputId || id == GraphDocument::kGraphOutputId;
}

float GraphCanvasControl::NodeHeight(const NodeTypeInfo& info) const
{
  const int rows = std::max(
    {info.inputPorts, info.outputPorts, static_cast<int>(info.parameters.size()), 1});
  return kHeaderHeight + kRowHeight * static_cast<float>(rows) + kFooterHeight + 6.f;
}

IRECT GraphCanvasControl::NodeBounds(std::uint64_t id) const
{
  const GraphDocument::Position position = mDocument.NodePosition(id);

  if (IsBoundary(id))
    return IRECT(position.x, position.y, position.x + kBoundaryWidth,
                 position.y + kBoundaryHeight);

  float height = 60.f;
  const NodeDesc* node = FindNode(id);

  if (node != nullptr)
  {
    const NodeTypeInfo* info = mCatalog.Find(node->typeId);

    if (info != nullptr)
      height = NodeHeight(*info);
  }

  return IRECT(position.x, position.y, position.x + kNodeWidth, position.y + height);
}

IRECT GraphCanvasControl::ParameterRowBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = NodeBounds(id);
  const float top = bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(row);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::ParameterValueBounds(std::uint64_t id, int row) const
{
  return ParameterRowBounds(id, row).GetFromRight(92.f).GetPadded(0.f, 3.f, 0.f, 3.f);
}

IRECT GraphCanvasControl::TrashBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const IRECT footer(bounds.L, bounds.B - kFooterHeight, bounds.R, bounds.B);
  return footer.GetFromRight(28.f).GetPadded(-6.f, -4.f, -8.f, -4.f);
}

std::pair<float, float> GraphCanvasControl::PortCenter(std::uint64_t id, int port,
                                                       bool output) const
{
  const IRECT bounds = NodeBounds(id);

  if (id == GraphDocument::kGraphInputId)
    return {bounds.R, bounds.MH()};

  if (id == GraphDocument::kGraphOutputId)
    return {bounds.L, bounds.MH()};

  return {output ? bounds.R : bounds.L,
          bounds.T + kHeaderHeight + kRowHeight * (static_cast<float>(port) + 0.5f)};
}

GraphCanvasControl::Hit GraphCanvasControl::HitTest(float x, float y) const
{
  const auto inPort = PortCenter(GraphDocument::kGraphInputId, 0, true);

  if (Distance(x, y, inPort.first, inPort.second) <= kPortHit)
    return {GraphDocument::kGraphInputId, 0, -1, true, false};

  const auto outPort = PortCenter(GraphDocument::kGraphOutputId, 0, false);

  if (Distance(x, y, outPort.first, outPort.second) <= kPortHit)
    return {GraphDocument::kGraphOutputId, 0, -1, false, false};

  const std::vector<NodeDesc>& nodes = mDocument.Description().nodes;

  // Ports, parameters and the footer action first, topmost node first.
  for (int index = static_cast<int>(nodes.size()) - 1; index >= 0; --index)
  {
    const NodeDesc& node = nodes[static_cast<std::size_t>(index)];
    const NodeTypeInfo* info = mCatalog.Find(node.typeId);

    if (info == nullptr)
      continue;

    for (int port = 0; port < info->inputPorts; ++port)
    {
      const auto center = PortCenter(node.id, port, false);

      if (Distance(x, y, center.first, center.second) <= kPortHit)
        return {node.id, port, -1, false, false};
    }

    for (int port = 0; port < info->outputPorts; ++port)
    {
      const auto center = PortCenter(node.id, port, true);

      if (Distance(x, y, center.first, center.second) <= kPortHit)
        return {node.id, port, -1, true, false};
    }

    for (int row = 0; row < static_cast<int>(info->parameters.size()); ++row)
    {
      if (ParameterValueBounds(node.id, row).Contains(x, y))
        return {node.id, -1, row, false, false};
    }

    if (TrashBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, true};
  }

  // Node bodies: boundary nodes are drawn on top, so they win here too.
  if (NodeBounds(GraphDocument::kGraphInputId).Contains(x, y))
    return {GraphDocument::kGraphInputId, -1, -1, false, false};

  if (NodeBounds(GraphDocument::kGraphOutputId).Contains(x, y))
    return {GraphDocument::kGraphOutputId, -1, -1, false, false};

  for (int index = static_cast<int>(nodes.size()) - 1; index >= 0; --index)
  {
    if (NodeBounds(nodes[static_cast<std::size_t>(index)].id).Contains(x, y))
      return {nodes[static_cast<std::size_t>(index)].id, -1, -1, false, false};
  }

  return {};
}

void GraphCanvasControl::DrawWire(IGraphics& g, std::pair<float, float> from,
                                  std::pair<float, float> to, const IColor& color,
                                  float thickness) const
{
  const float x1 = from.first + mRECT.L - mPanX;
  const float y1 = from.second + mRECT.T - mPanY;
  const float x2 = to.first + mRECT.L - mPanX;
  const float y2 = to.second + mRECT.T - mPanY;
  const float bend = std::max(30.f, std::fabs(x2 - x1) * 0.5f);

  g.PathMoveTo(x1, y1);
  g.PathCubicBezierTo(x1 + bend, y1, x2 - bend, y2, x2, y2);
  g.PathStroke(IPattern(color), thickness);
}

void GraphCanvasControl::Draw(IGraphics& g)
{
  g.FillRect(mTheme.background, mRECT);

  const GraphDesc& graph = mDocument.Description();
  const float offsetX = mRECT.L - mPanX;
  const float offsetY = mRECT.T - mPanY;

  // Wires under the nodes.
  for (const Wire& wire : graph.wires)
  {
    const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
    const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

    if (from == 0 || to == 0)
      continue;

    DrawWire(g, PortCenter(from, wire.fromPort, true), PortCenter(to, wire.toPort, false),
             mTheme.wire, 1.5f);
  }

  // The graph boundary as wires from the in/out nodes.
  if (!graph.inputs.empty())
  {
    const GraphEndpoint& endpoint = graph.inputs.front();
    const std::uint64_t to = mDocument.NodeIdAt(endpoint.node);

    if (to != 0)
      DrawWire(g, PortCenter(GraphDocument::kGraphInputId, 0, true),
               PortCenter(to, endpoint.port, false), mTheme.accent, 2.f);
  }

  if (!graph.outputs.empty())
  {
    const GraphEndpoint& endpoint = graph.outputs.front();
    const std::uint64_t from = mDocument.NodeIdAt(endpoint.node);

    if (from != 0)
      DrawWire(g, PortCenter(from, endpoint.port, true),
               PortCenter(GraphDocument::kGraphOutputId, 0, false), mTheme.accent, 2.f);
  }

  if (mDrag == Drag::Wire && mDragNode != 0)
  {
    const auto from = PortCenter(mDragNode, mWireFromPort, true);
    DrawWire(g, from, {mWireX, mWireY}, mTheme.text, 2.f);
  }

  for (const NodeDesc& node : graph.nodes)
  {
    const NodeTypeInfo* info = mCatalog.Find(node.typeId);
    const IRECT bounds = NodeBounds(node.id).GetTranslated(offsetX, offsetY);
    const bool selected = mDocument.Selected() == node.id;

    g.FillRoundRect(mTheme.nodeFill, bounds, 5.f);

    const IRECT headerBounds = bounds.GetFromTop(kHeaderHeight);
    g.FillRoundRect(mTheme.nodeHeader, headerBounds, 5.f, 5.f, 0.f, 0.f);
    g.DrawRoundRect(selected ? mTheme.selection : mTheme.nodeBorder, bounds, 5.f, nullptr,
                    selected ? 2.f : 1.f);

    const std::string title = UpperCase(node.typeId);
    g.DrawText(IText(mTheme.textNormal, EAlign::Center, mTheme.text), title.c_str(), headerBounds);

    if (info == nullptr)
      continue;

    for (int row = 0; row < static_cast<int>(info->parameters.size()); ++row)
    {
      const ParameterDesc& desc = info->parameters[static_cast<std::size_t>(row)];
      double value = desc.defaultValue;

      for (const ParameterValue& stored : node.parameters)
      {
        if (stored.id == desc.id)
          value = stored.value;
      }

      const IRECT rowBounds = ParameterRowBounds(node.id, row).GetTranslated(offsetX, offsetY);
      const IRECT valueBounds = ParameterValueBounds(node.id, row).GetTranslated(offsetX, offsetY);

      // Two columns: the label, then the value as an editable field.
      g.DrawText(IText(mTheme.textSmall, EAlign::Near, mTheme.dimText), desc.id.c_str(),
                 rowBounds.GetReducedFromRight(98.f));
      g.FillRoundRect(mTheme.inputFill, valueBounds, 3.f);
      g.DrawText(IText(mTheme.textSmall, EAlign::Center, mTheme.inputText),
                 FormatValue(desc, value).c_str(), valueBounds);
    }

    for (int port = 0; port < info->inputPorts; ++port)
    {
      const auto center = PortCenter(node.id, port, false);
      g.FillCircle(mTheme.dimText, center.first + offsetX, center.second + offsetY, kPortRadius);
    }

    for (int port = 0; port < info->outputPorts; ++port)
    {
      const auto center = PortCenter(node.id, port, true);
      g.FillCircle(mTheme.dimText, center.first + offsetX, center.second + offsetY, kPortRadius);
    }

    // Footer with the remove action, on the same dark strip as the header.
    const IRECT footer(bounds.L, bounds.B - kFooterHeight, bounds.R, bounds.B);
    g.FillRoundRect(mTheme.nodeHeader, footer, 0.f, 0.f, 5.f, 5.f);
    g.DrawLine(mTheme.panelBorder, footer.L + 6.f, footer.T, footer.R - 6.f, footer.T, nullptr,
               1.f);

    const IRECT trash = TrashBounds(node.id).GetTranslated(offsetX, offsetY);
    const float centerX = 0.5f * (trash.L + trash.R);
    g.DrawLine(mTheme.danger, centerX - 3.f, trash.T + 1.f, centerX + 3.f, trash.T + 1.f, nullptr,
               1.5f);
    g.DrawLine(mTheme.danger, trash.L, trash.T + 3.f, trash.R, trash.T + 3.f, nullptr, 1.5f);
    g.DrawRect(mTheme.danger, IRECT(trash.L + 2.f, trash.T + 5.f, trash.R - 2.f, trash.B), nullptr,
               1.f);
    g.DrawLine(mTheme.danger, centerX, trash.T + 7.f, centerX, trash.B - 2.f, nullptr, 1.f);
  }

  // Boundary nodes on top.
  const auto drawBoundary = [&](std::uint64_t id, const char* title) {
    const IRECT bounds = NodeBounds(id).GetTranslated(offsetX, offsetY);
    const bool selected = mDocument.Selected() == id;
    g.FillRoundRect(mTheme.nodeFill, bounds, 5.f);
    g.DrawRoundRect(selected ? mTheme.selection : mTheme.accent, bounds, 5.f, nullptr, 2.f);
    g.DrawText(IText(mTheme.textLarge, EAlign::Center, mTheme.accent), title, bounds);
  };

  drawBoundary(GraphDocument::kGraphInputId, "in");
  drawBoundary(GraphDocument::kGraphOutputId, "out");

  const auto inPort = PortCenter(GraphDocument::kGraphInputId, 0, true);
  g.FillCircle(mTheme.accent, inPort.first + offsetX, inPort.second + offsetY, kPortRadius);
  const auto outPort = PortCenter(GraphDocument::kGraphOutputId, 0, false);
  g.FillCircle(mTheme.accent, outPort.first + offsetX, outPort.second + offsetY, kPortRadius);
}

void GraphCanvasControl::OpenParameterEditor(std::uint64_t nodeId, int row)
{
  const NodeDesc* node = FindNode(nodeId);
  const std::vector<ParameterDesc>* parameters =
    node != nullptr ? mCatalog.Parameters(node->typeId) : nullptr;

  if (parameters == nullptr || row < 0 || row >= static_cast<int>(parameters->size()))
    return;

  const ParameterDesc& desc = (*parameters)[static_cast<std::size_t>(row)];
  double value = desc.defaultValue;

  for (const ParameterValue& stored : node->parameters)
  {
    if (stored.id == desc.id)
      value = stored.value;
  }

  mEntryNode = nodeId;
  mEntryParameter = desc.id;

  const IRECT bounds =
    ParameterValueBounds(nodeId, row).GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);

  // Enumerated parameters pick from a menu; everything else is typed.
  if (HasFlag(desc.flags, ParameterFlags::Stepped) && !desc.valueLabels.empty() &&
      std::isfinite(desc.minValue) && std::isfinite(desc.maxValue))
  {
    mPopupMenu = std::make_unique<IPopupMenu>();
    const int count = std::min<int>(static_cast<int>(desc.valueLabels.size()),
                                   static_cast<int>(desc.maxValue - desc.minValue) + 1);

    for (int item = 0; item < count; ++item)
    {
      mPopupMenu->AddItem(new IPopupMenu::Item(desc.valueLabels[static_cast<std::size_t>(item)].c_str(),
                                              IPopupMenu::Item::kNoFlags,
                                              static_cast<int>(desc.minValue) + item));
    }

    // valIdx 0: the control has one value slot; the row is tracked here.
    GetUI()->CreatePopupMenu(*this, *mPopupMenu, bounds, 0);
    return;
  }

  const IText entryText = IText(mTheme.textSmall, EAlign::Near, mTheme.inputText)
                            .WithTEColors(mTheme.inputFill, mTheme.inputText);
  char text[64];
  std::snprintf(text, sizeof(text), "%g", value);
  // valIdx 0: the control has one value slot; the row is tracked here.
  GetUI()->CreateTextEntry(*this, entryText, bounds, text, 0);
}

void GraphCanvasControl::OnMouseDown(float x, float y, const IMouseMod& /*mod*/)
{
  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;
  const Hit hit = HitTest(worldX, worldY);

  if (hit.node == 0)
  {
    mDrag = Drag::Pan;
    mDocument.Select(0);
    SetDirty(false);
    return;
  }

  if (hit.remove)
  {
    if (mDocument.RemoveNode(hit.node) && OnStructureChanged)
      OnStructureChanged();

    SetDirty(false);
    return;
  }

  if (hit.port >= 0 && hit.output)
  {
    mDrag = Drag::Wire;
    mDragNode = hit.node;
    mWireFromPort = hit.port;
    mWireX = worldX;
    mWireY = worldY;
    SetDirty(false);
    return;
  }

  if (hit.port >= 0)
  {
    bool changed = false;

    if (hit.node == GraphDocument::kGraphOutputId)
      changed = mDocument.ClearGraphOutput();
    else
      changed = mDocument.Disconnect(hit.node, hit.port);

    if (changed && OnStructureChanged)
      OnStructureChanged();

    mDocument.Select(hit.node);
    SetDirty(false);
    return;
  }

  if (hit.parameter >= 0)
  {
    OpenParameterEditor(hit.node, hit.parameter);
    SetDirty(false);
    return;
  }

  mDocument.Select(hit.node);

  // Nodes move only by their header; boundary nodes have no header.
  const bool movable =
    IsBoundary(hit.node) || NodeBounds(hit.node).GetFromTop(kHeaderHeight).Contains(worldX, worldY);

  if (movable)
  {
    mDrag = Drag::Move;
    mDragNode = hit.node;
    mDragOrigin = mDocument.NodePosition(hit.node);
    mGrabX = worldX;
    mGrabY = worldY;
  }
  else
  {
    mDrag = Drag::None;
  }

  SetDirty(false);
}

void GraphCanvasControl::OnMouseDrag(float x, float y, float dX, float dY,
                                     const IMouseMod& /*mod*/)
{
  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;

  if (mDrag == Drag::Move)
  {
    mDocument.SetNodePosition(mDragNode, {mDragOrigin.x + (worldX - mGrabX),
                                          mDragOrigin.y + (worldY - mGrabY)});
    SetDirty(false);
  }
  else if (mDrag == Drag::Wire)
  {
    mWireX = worldX;
    mWireY = worldY;
    SetDirty(false);
  }
  else if (mDrag == Drag::Pan)
  {
    mPanX -= dX;
    mPanY -= dY;
    SetDirty(false);
  }
}

void GraphCanvasControl::OnMouseUp(float x, float y, const IMouseMod& /*mod*/)
{
  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;

  if (mDrag == Drag::Wire)
  {
    const Hit hit = HitTest(worldX, worldY);
    bool changed = false;

    if (hit.node == GraphDocument::kGraphOutputId && hit.port >= 0)
    {
      changed = mDocument.SetGraphOutput(mDragNode, mWireFromPort);
    }
    else if (hit.node != 0 && hit.port >= 0 && !hit.output)
    {
      changed = mDragNode == GraphDocument::kGraphInputId
                  ? mDocument.SetGraphInput(hit.node, hit.port)
                  : mDocument.Connect(mDragNode, mWireFromPort, hit.node, hit.port);
    }

    if (changed && OnStructureChanged)
      OnStructureChanged();
  }

  mDrag = Drag::None;
  mDragNode = 0;
  mWireFromPort = -1;
  SetDirty(false);
}

void GraphCanvasControl::OnMouseWheel(float /*x*/, float /*y*/, const IMouseMod& mod, float d)
{
  if (mod.S)
    mPanX += d * 40.f;
  else
    mPanY += d * 40.f;

  SetDirty(false);
}

void GraphCanvasControl::OnTextEntryCompletion(const char* str, int /*valIdx*/)
{
  if (mEntryNode == 0)
    return;

  char* end = nullptr;
  const double parsed = std::strtod(str, &end);
  const bool wholeString = end != str && end != nullptr && *end == '\0';

  const NodeDesc* node = FindNode(mEntryNode);
  const std::vector<ParameterDesc>* parameters =
    node != nullptr ? mCatalog.Parameters(node->typeId) : nullptr;
  const ParameterDesc* desc = nullptr;

  if (parameters != nullptr)
  {
    for (const ParameterDesc& candidate : *parameters)
    {
      if (candidate.id == mEntryParameter)
        desc = &candidate;
    }
  }

  if (wholeString && std::isfinite(parsed) && node != nullptr && desc != nullptr)
  {
    double value = std::clamp(parsed, desc->minValue, desc->maxValue);

    if (HasFlag(desc->flags, ParameterFlags::Stepped))
      value = std::round(value);

    mDocument.SetParameter(mEntryNode, mEntryParameter, value);

    if (OnParameterChanged)
      OnParameterChanged(mEntryNode, mEntryParameter, value);
  }

  mEntryNode = 0;
  mEntryParameter.clear();
  SetDirty(false);
}

void GraphCanvasControl::OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int /*valIdx*/)
{
  if (pSelectedMenu == nullptr || mEntryNode == 0)
    return;

  IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

  if (item == nullptr)
    return;

  const double value = static_cast<double>(item->GetTag());
  mDocument.SetParameter(mEntryNode, mEntryParameter, value);

  if (OnParameterChanged)
    OnParameterChanged(mEntryNode, mEntryParameter, value);

  mEntryNode = 0;
  mEntryParameter.clear();
  SetDirty(false);
}
} // namespace galah::lab
