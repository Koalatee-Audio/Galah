#include "galahiplug/GraphCanvasControl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "galahiplug/Icons.h"
#include "galahiplug/IconButtonControl.h"
#include "galahiplug/TextHelpers.h"

namespace galah::iplug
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
// How far a node-to-itself wire bulges out and up; the delete button sits on
// the apex, which is three quarters of the bend above the ports' midpoint.
constexpr float kSelfWireBend = 140.f;

float Distance(float x1, float y1, float x2, float y2)
{
  const float dx = x2 - x1;
  const float dy = y2 - y1;
  return std::sqrt(dx * dx + dy * dy);
}

std::string FileName(const std::string& path)
{
  const std::size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string UpperCase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));

  return text;
}

/** Body rows a node needs: enough for its ports and parameters. */
int BodyRows(const NodeTypeInfo& info, const NodePorts& ports)
{
  return std::max({ports.inputs, ports.outputs, static_cast<int>(info.parameters.size()), 1});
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

float GraphCanvasControl::NodeHeight(const NodeTypeInfo& info, const NodePorts& ports) const
{
  const float fileRow = info.fileStateKey.empty() ? 0.f : kRowHeight;
  return kHeaderHeight + kRowHeight * static_cast<float>(BodyRows(info, ports)) + fileRow +
         kFooterHeight + 6.f;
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
      height = NodeHeight(*info, mCatalog.Ports(*node));
  }

  return IRECT(position.x, position.y, position.x + kNodeWidth, position.y + height);
}

IRECT GraphCanvasControl::ParameterRowBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = NodeBounds(id);
  const NodeDesc* node = FindNode(id);
  const NodePorts ports = node != nullptr ? mCatalog.Ports(*node) : NodePorts{};
  // Leave room for port names drawn inside the node edge.
  const auto named = [](const std::vector<std::string>& names)
  {
    for (const std::string& name : names)
    {
      if (!name.empty())
        return true;
    }

    return false;
  };
  const float left = kParameterInset + (named(ports.inputNames) ? 12.f : 0.f);
  const float right = bounds.R - kParameterInset - (named(ports.outputNames) ? 12.f : 0.f);
  const float top = bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(row);
  return IRECT(bounds.L + left, top, right, top + kRowHeight);
}

IRECT GraphCanvasControl::ParameterValueBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = ParameterRowBounds(id, row);
  const ::galah::iplug::ParameterField* field = FindField(id, row);
  return field != nullptr ? field->ValueBounds(bounds)
                          : bounds.GetFromRight(92.f).GetPadded(0.f, -3.f, 0.f, -3.f);
}

void GraphCanvasControl::RebuildFields()
{
  if (mFieldsRevision == mDocument.Revision())
    return;

  mFieldsRevision = mDocument.Revision();
  mFields.clear();
  mActiveField = nullptr;

  for (const NodeDesc& node : mDocument.Description().nodes)
  {
    const NodeTypeInfo* info = mCatalog.Find(node.typeId);

    if (info == nullptr)
      continue;

    for (int row = 0; row < static_cast<int>(info->parameters.size()); ++row)
    {
      ParameterDesc desc = info->parameters[static_cast<std::size_t>(row)];
      double value = desc.defaultValue;

      for (const ParameterValue& stored : node.parameters)
      {
        if (stored.id == desc.id)
          value = stored.value;
      }

      // A stepped value that follows a sibling count (a switch's select
      // follows its outputs) shows only the valid segments.
      if (!desc.countParameter.empty())
      {
        int count = 1;

        // The type's default count first, then the node's configured one.
        for (const ParameterDesc& sibling : info->parameters)
        {
          if (sibling.id == desc.countParameter)
            count = static_cast<int>(std::lround(sibling.defaultValue));
        }

        for (const ParameterValue& stored : node.parameters)
        {
          if (stored.id == desc.countParameter)
            count = static_cast<int>(std::lround(stored.value));
        }

        count = std::clamp(count, 1, static_cast<int>(desc.valueLabels.size()));
        desc.maxValue = desc.minValue + static_cast<double>(count - 1);
        desc.valueLabels.resize(static_cast<std::size_t>(count));
      }

      auto field = std::make_unique<::galah::iplug::ParameterField>(desc, mTheme);
      field->SetValue(value);

      const bool requiresPrepare =
        galah::HasFlag(desc.flags, galah::ParameterFlags::RequiresPrepare);
      field->OnChange = [this, nodeId = node.id, parameterId = desc.id,
                         requiresPrepare](double newValue)
      {
        if (OnBeforeEdit)
          OnBeforeEdit("param:" + std::to_string(nodeId) + ":" + parameterId);

        mDocument.SetParameter(nodeId, parameterId, newValue);

        // Other fields depend on it (port counts, enum sizes): rebuild them on
        // the next interaction, not while this field is still on the stack.
        if (requiresPrepare)
          mFieldsRevision = -1;

        ApplyParameterLimits(nodeId, parameterId);

        if (OnParameterChanged)
          OnParameterChanged(nodeId, parameterId, newValue);

        SetDirty(false);
      };

      mFields[{node.id, row}] = std::move(field);
    }
  }
}

void GraphCanvasControl::ApplyParameterLimits(std::uint64_t id,
                                              const std::string& changedId)
{
  const NodeDesc* node = FindNode(id);
  const int position = mDocument.IndexOf(id);

  if (node == nullptr || position < 0)
    return;

  const NodeTypeInfo* info = mCatalog.Find(node->typeId);

  if (info == nullptr)
    return;

  double count = 0.0;

  for (const ParameterValue& value : node->parameters)
  {
    if (value.id == changedId)
      count = value.value;
  }

  // A stepped value that follows the changed parameter is clamped into it.
  for (const ParameterDesc& desc : info->parameters)
  {
    if (desc.countParameter != changedId || desc.valueLabels.empty())
      continue;

    const int positions = std::clamp(static_cast<int>(std::lround(count)), 1,
                                     static_cast<int>(desc.valueLabels.size()));
    const double maxValue = desc.minValue + static_cast<double>(positions - 1);

    for (const ParameterValue& value : node->parameters)
    {
      if (value.id != desc.id)
        continue;

      const double clamped = std::clamp(value.value, desc.minValue, maxValue);

      if (clamped != value.value)
        mDocument.SetParameter(id, desc.id, clamped);
    }
  }

  // Wires and graph endpoints cannot reference a port the node no longer has.
  const NodePorts ports = mCatalog.Ports(*node);
  bool changed = false;

  for (int index = static_cast<int>(mDocument.Description().wires.size()) - 1; index >= 0;
       --index)
  {
    const Wire& wire = mDocument.Description().wires[static_cast<std::size_t>(index)];

    if ((wire.fromNode == position && wire.fromPort >= ports.outputs) ||
        (wire.toNode == position && wire.toPort >= ports.inputs))
      changed = mDocument.RemoveWire(index) || changed;
  }

  const GraphDesc& graph = mDocument.Description();

  if (!graph.inputs.empty() && graph.inputs.front().node == position &&
      graph.inputs.front().port >= ports.inputs)
    changed = mDocument.ClearGraphInput() || changed;

  if (!graph.outputs.empty() && graph.outputs.front().node == position &&
      graph.outputs.front().port >= ports.outputs)
    changed = mDocument.ClearGraphOutput() || changed;

  if (changed && OnStructureChanged)
    OnStructureChanged();
}

::galah::iplug::ParameterField* GraphCanvasControl::FindField(std::uint64_t id, int row) const
{
  const auto it = mFields.find({id, row});
  return it != mFields.end() ? it->second.get() : nullptr;
}

IRECT GraphCanvasControl::TrashBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const IRECT footer(bounds.L, bounds.B - kFooterHeight, bounds.R, bounds.B);
  return footer.GetFromRight(28.f).GetPadded(-6.f, -4.f, -8.f, -4.f);
}

IRECT GraphCanvasControl::PowerBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const IRECT footer(bounds.L, bounds.B - kFooterHeight, bounds.R, bounds.B);
  return footer.GetFromLeft(28.f).GetPadded(-8.f, -4.f, -6.f, -4.f);
}

IRECT GraphCanvasControl::InfoBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  return IRECT(bounds.R - 24.f, bounds.T + 7.f, bounds.R - 6.f, bounds.T + 25.f);
}

IRECT GraphCanvasControl::FileIconBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const NodeDesc* node = FindNode(id);
  const NodeTypeInfo* info = node != nullptr ? mCatalog.Find(node->typeId) : nullptr;
  const int rows = info != nullptr && node != nullptr ? BodyRows(*info, mCatalog.Ports(*node)) : 1;
  const float top = bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(rows);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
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

IRECT GraphCanvasControl::DeleteButtonBounds(std::pair<float, float> from,
                                             std::pair<float, float> to)
{
  // The cubic wire's midpoint equals the straight midpoint of its endpoints.
  constexpr float kSize = 18.f;
  const float x = 0.5f * (from.first + to.first);
  const float y = 0.5f * (from.second + to.second);
  return IRECT(x - kSize * 0.5f, y - kSize * 0.5f, x + kSize * 0.5f, y + kSize * 0.5f);
}

IRECT GraphCanvasControl::WireDeleteBounds(const Wire& wire) const
{
  const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
  const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

  if (from == 0 || to == 0)
    return IRECT();

  const std::pair<float, float> fromCenter = PortCenter(from, wire.fromPort, true);
  const std::pair<float, float> toCenter = PortCenter(to, wire.toPort, false);

  if (from == to)
  {
    // On the apex of the loop drawn above the node, not inside it.
    constexpr float kSize = 18.f;
    const float x = 0.5f * (fromCenter.first + toCenter.first);
    const float y = 0.5f * (fromCenter.second + toCenter.second) - 0.75f * kSelfWireBend;
    return IRECT(x - kSize * 0.5f, y - kSize * 0.5f, x + kSize * 0.5f, y + kSize * 0.5f);
  }

  return DeleteButtonBounds(fromCenter, toCenter);
}

IRECT GraphCanvasControl::BoundaryDeleteBounds(bool output) const
{
  const GraphDesc& graph = mDocument.Description();

  if (output)
  {
    if (graph.outputs.empty())
      return IRECT();

    const GraphEndpoint& endpoint = graph.outputs.front();
    const std::uint64_t from = mDocument.NodeIdAt(endpoint.node);

    if (from == 0)
      return IRECT();

    return DeleteButtonBounds(PortCenter(from, endpoint.port, true),
                              PortCenter(GraphDocument::kGraphOutputId, 0, false));
  }

  if (graph.inputs.empty())
    return IRECT();

  const GraphEndpoint& endpoint = graph.inputs.front();
  const std::uint64_t to = mDocument.NodeIdAt(endpoint.node);

  if (to == 0)
    return IRECT();

  return DeleteButtonBounds(PortCenter(GraphDocument::kGraphInputId, 0, true),
                            PortCenter(to, endpoint.port, false));
}

void GraphCanvasControl::DrawWireDelete(IGraphics& g, const IRECT& bounds,
                                        bool hovered) const
{
  // Not Empty(): iPlug's Empty() is only true for an all-zero rect, and these
  // bounds are translated into the canvas, so a missing button is zero-sized
  // at a non-zero position.
  if (bounds.W() <= 0.f || bounds.H() <= 0.f)
    return;

  const float radius = 0.5f * bounds.W();
  g.FillCircle(mTheme.panel, bounds.MW(), bounds.MH(), radius);
  g.DrawCircle(hovered ? mTheme.danger : mTheme.panelBorder, bounds.MW(), bounds.MH(), radius,
               nullptr, 1.f);
  g.DrawText(IText(mTheme.textSmall, EAlign::Center, hovered ? mTheme.danger : mTheme.dimText)
               .WithFont(kRemixIconFont),
             kIconRiCloseLine, bounds);
}

GraphDocument::Position GraphCanvasControl::CenterPosition(float width, float height) const
{
  return {mPanX + 0.5f * (mRECT.W() - width), mPanY + 0.5f * (mRECT.H() - height)};
}

IRECT GraphCanvasControl::ContentBounds() const
{
  IRECT content = NodeBounds(GraphDocument::kGraphInputId).Union(
    NodeBounds(GraphDocument::kGraphOutputId));

  for (const NodeDesc& node : mDocument.Description().nodes)
    content = content.Union(NodeBounds(node.id));

  return content;
}

IRECT GraphCanvasControl::PanLimits() const
{
  const IRECT content = ContentBounds();
  constexpr float kKeepVisible = 60.f;

  // When the graph fits in the canvas, allow only the range that keeps all of
  // it visible; otherwise keep at least a sliver on screen. Each axis is
  // decided on its own, so a one-axis drag never moves the other scrollbar.
  const float minX = content.W() <= mRECT.W() ? content.R - mRECT.W()
                                             : content.L + kKeepVisible - mRECT.W();
  const float maxX = content.W() <= mRECT.W() ? content.L : content.R - kKeepVisible;
  const float minY = content.H() <= mRECT.H() ? content.B - mRECT.H()
                                             : content.T + kKeepVisible - mRECT.H();
  const float maxY = content.H() <= mRECT.H() ? content.T : content.B - kKeepVisible;
  return IRECT(minX, minY, maxX, maxY);
}

void GraphCanvasControl::ClampPan()
{
  const IRECT limits = PanLimits();

  mPanX = limits.L <= limits.R ? std::clamp(mPanX, limits.L, limits.R)
                               : 0.5f * (limits.L + limits.R);
  mPanY = limits.T <= limits.B ? std::clamp(mPanY, limits.T, limits.B)
                               : 0.5f * (limits.T + limits.B);
}

IRECT GraphCanvasControl::VScrollTrack() const
{
  return IRECT(mRECT.R - 10.f, mRECT.T + 4.f, mRECT.R - 4.f, mRECT.B - 10.f);
}

IRECT GraphCanvasControl::HScrollTrack() const
{
  return IRECT(mRECT.L + 4.f, mRECT.B - 10.f, mRECT.R - 10.f, mRECT.B - 4.f);
}

IRECT GraphCanvasControl::VScrollArea() const
{
  return IRECT(mRECT.R - 10.f, mRECT.T, mRECT.R, mRECT.B - 10.f);
}

IRECT GraphCanvasControl::HScrollArea() const
{
  // Full width: the corner belongs to the horizontal strip.
  return IRECT(mRECT.L, mRECT.B - 10.f, mRECT.R, mRECT.B);
}

IRECT GraphCanvasControl::VScrollThumb() const
{
  const IRECT limits = PanLimits();
  const float span = limits.B - limits.T;

  if (span <= 0.f)
    return IRECT();

  const IRECT track = VScrollTrack();
  const float fraction = std::clamp((mPanY - limits.T) / span, 0.f, 1.f);
  const float thumbHeight = std::max(24.f, track.H() * mRECT.H() / (mRECT.H() + span));
  const float position = (track.H() - thumbHeight) * fraction;
  return IRECT(track.L, track.T + position, track.R, track.T + position + thumbHeight);
}

IRECT GraphCanvasControl::HScrollThumb() const
{
  const IRECT limits = PanLimits();
  const float span = limits.R - limits.L;

  if (span <= 0.f)
    return IRECT();

  const IRECT track = HScrollTrack();
  const float fraction = std::clamp((mPanX - limits.L) / span, 0.f, 1.f);
  const float thumbWidth = std::max(24.f, track.W() * mRECT.W() / (mRECT.W() + span));
  const float position = (track.W() - thumbWidth) * fraction;
  return IRECT(track.L + position, track.T, track.L + position + thumbWidth, track.B);
}

void GraphCanvasControl::DrawScrollbars(IGraphics& g) const
{
  const IRECT vThumb = VScrollThumb();
  const IRECT hThumb = HScrollThumb();

  // The strips are opaque: content that pans under them must neither show
  // through nor be grabbable at their edge.
  if (!vThumb.Empty())
    g.FillRect(mTheme.background, VScrollArea());

  if (!hThumb.Empty())
    g.FillRect(mTheme.background, HScrollArea());

  if (!vThumb.Empty())
  {
    g.FillRoundRect(mTheme.panel, VScrollTrack(), 3.f);
    g.FillRoundRect(mTheme.dimText, vThumb, 3.f);
  }

  if (!hThumb.Empty())
  {
    g.FillRoundRect(mTheme.panel, HScrollTrack(), 3.f);
    g.FillRoundRect(mTheme.dimText, hThumb, 3.f);
  }
}

void GraphCanvasControl::ScrollToThumbY(float thumbTop)
{
  const IRECT limits = PanLimits();
  const IRECT track = VScrollTrack();
  const float span = std::max(1.f, track.H() - VScrollThumb().H());
  const float fraction = std::clamp((thumbTop - track.T) / span, 0.f, 1.f);
  mPanY = limits.T + fraction * (limits.B - limits.T);
  SetDirty(false);
}

void GraphCanvasControl::ScrollToThumbX(float thumbLeft)
{
  const IRECT limits = PanLimits();
  const IRECT track = HScrollTrack();
  const float span = std::max(1.f, track.W() - HScrollThumb().W());
  const float fraction = std::clamp((thumbLeft - track.L) / span, 0.f, 1.f);
  mPanX = limits.L + fraction * (limits.R - limits.L);
  SetDirty(false);
}

GraphCanvasControl::Hit GraphCanvasControl::HitTest(float x, float y) const
{
  // Wire delete buttons draw on top of everything, so they win the hit test.
  const GraphDesc& graph = mDocument.Description();

  for (int index = static_cast<int>(graph.wires.size()) - 1; index >= 0; --index)
  {
    const IRECT button = WireDeleteBounds(graph.wires[static_cast<std::size_t>(index)]);

    if (button.W() > 0.f && button.Contains(x, y))
    {
      Hit hit;
      hit.wire = index;
      return hit;
    }
  }

  const IRECT inputButton = BoundaryDeleteBounds(false);

  if (inputButton.W() > 0.f && inputButton.Contains(x, y))
  {
    Hit hit;
    hit.boundary = 1;
    return hit;
  }

  const IRECT outputButton = BoundaryDeleteBounds(true);

  if (outputButton.W() > 0.f && outputButton.Contains(x, y))
  {
    Hit hit;
    hit.boundary = 2;
    return hit;
  }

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

    const NodePorts ports = mCatalog.Ports(node);

    for (int port = 0; port < ports.inputs; ++port)
    {
      const auto center = PortCenter(node.id, port, false);

      if (Distance(x, y, center.first, center.second) <= kPortHit)
        return {node.id, port, -1, false, false};
    }

    for (int port = 0; port < ports.outputs; ++port)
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

    if (PowerBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, false, true};

    if (InfoBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, false, false, true};

    if (!info->fileStateKey.empty() && FileIconBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, true};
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
  RebuildFields();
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

    const std::pair<float, float> fromCenter = PortCenter(from, wire.fromPort, true);
    const std::pair<float, float> toCenter = PortCenter(to, wire.toPort, false);

    if (from == to)
    {
      // Loop out of the output port and over the node into its input port, so
      // a self-connection stays visible instead of hiding behind the node.
      const float x1 = fromCenter.first + offsetX;
      const float y1 = fromCenter.second + offsetY;
      const float x2 = toCenter.first + offsetX;
      const float y2 = toCenter.second + offsetY;
      g.PathMoveTo(x1, y1);
      g.PathCubicBezierTo(x1 + kSelfWireBend, y1 - kSelfWireBend, x2 - kSelfWireBend,
                         y2 - kSelfWireBend, x2, y2);
      g.PathStroke(IPattern(mTheme.dimText), 1.5f);
    }
    else
    {
      DrawWire(g, fromCenter, toCenter, mTheme.dimText, 1.5f);
    }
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

    g.FillRoundRect(mTheme.panel, bounds, 5.f);

    const IRECT headerBounds = bounds.GetFromTop(kHeaderHeight);
    g.FillRoundRect(mTheme.header, headerBounds, 5.f, 5.f, 0.f, 0.f);
    g.DrawRoundRect(selected ? mTheme.accent : mTheme.panelBorder, bounds, 5.f, nullptr,
                    selected ? 2.f : 1.f);

    const std::string title = UpperCase(node.typeId);
    g.DrawText(IText(mTheme.textNormal, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody),
               title.c_str(), headerBounds);

    if (info != nullptr)
    {
      IconButtonControl::DrawGlyph(
        g, InfoBounds(node.id).GetTranslated(offsetX, offsetY),
        IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont),
        kIconRiInformationLine, false, mTheme.text);
    }

    if (info == nullptr)
      continue;

    const NodePorts ports = mCatalog.Ports(node);

    for (int row = 0; row < static_cast<int>(info->parameters.size()); ++row)
    {
      ::galah::iplug::ParameterField* field = FindField(node.id, row);

      if (field != nullptr)
        field->Draw(g, ParameterRowBounds(node.id, row).GetTranslated(offsetX, offsetY));
    }

    for (int port = 0; port < ports.inputs; ++port)
    {
      const auto center = PortCenter(node.id, port, false);
      const float cx = center.first + offsetX;
      const float cy = center.second + offsetY;
      g.FillCircle(mTheme.dimText, cx, cy, kPortRadius);

      if (port < static_cast<int>(ports.inputNames.size()) && !ports.inputNames[port].empty())
        g.DrawText(IText(mTheme.textSmall * 0.8f, EAlign::Near, mTheme.dimText)
                     .WithFont(mTheme.fontBody),
                   ports.inputNames[port].c_str(),
                   IRECT(cx + kPortRadius + 3.f, cy - 8.f, cx + 44.f, cy + 8.f));
    }

    for (int port = 0; port < ports.outputs; ++port)
    {
      const auto center = PortCenter(node.id, port, true);
      const float cx = center.first + offsetX;
      const float cy = center.second + offsetY;
      g.FillCircle(mTheme.dimText, cx, cy, kPortRadius);

      if (port < static_cast<int>(ports.outputNames.size()) && !ports.outputNames[port].empty())
        g.DrawText(IText(mTheme.textSmall * 0.8f, EAlign::Far, mTheme.dimText)
                     .WithFont(mTheme.fontBody),
                   ports.outputNames[port].c_str(),
                   IRECT(cx - 44.f, cy - 8.f, cx - kPortRadius - 3.f, cy + 8.f));
    }

    // A disabled node runs as silence: dim the body, but keep its controls
    // editable so it can be set up before it is switched back on.
    if (!node.enabled)
      g.FillRoundRect(mTheme.background.WithOpacity(0.55f), bounds, 5.f);

    // Footer with the remove action, on the same dark strip as the header.
    const IRECT footer(bounds.L, bounds.B - kFooterHeight, bounds.R, bounds.B);
    g.FillRoundRect(mTheme.header, footer, 0.f, 0.f, 5.f, 5.f);
    g.DrawLine(mTheme.panelBorder, footer.L + 6.f, footer.T, footer.R - 6.f, footer.T, nullptr,
               1.f);

    const IRECT trash = TrashBounds(node.id).GetTranslated(offsetX, offsetY);

    if (!info->fileStateKey.empty())
    {
      // File row: icon plus the loaded file name, ellipsized across the node
      // (the state the factory reads).
      const IRECT fileRow = FileIconBounds(node.id).GetTranslated(offsetX, offsetY);
      g.DrawText(IText(mTheme.textNormal, EAlign::Center, mTheme.accent).WithFont(kRemixIconFont),
                 kIconRiFolderAddLine, fileRow.GetFromLeft(20.f));

      const auto fileIt = node.state.find(info->fileStateKey);
      const std::string name = fileIt != node.state.end() ? FileName(fileIt->second) : "(no file)";
      const IText nameText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
      g.DrawText(nameText, FitText(g, name.c_str(), nameText, fileRow.W() - 24.f).Get(),
                 fileRow.GetReducedFromLeft(24.f));
    }

    IconButtonControl::DrawGlyph(
      g, trash, IText(mTheme.textNormal, EAlign::Center, mTheme.danger).WithFont(kRemixIconFont),
      kIconRiDeleteBinLine, mHoverTrash == node.id, mTheme.danger.WithContrast(0.3f));

    // Power: the node's enabled state, toggled in place.
    const IRECT power = PowerBounds(node.id).GetTranslated(offsetX, offsetY);
    IconButtonControl::DrawGlyph(
      g, power,
      IText(mTheme.textNormal, EAlign::Center,
            node.enabled ? mTheme.dimText : mTheme.danger)
        .WithFont(kRemixIconFont),
      kIconRiShutDownLine, false, mTheme.text);
  }

  // Boundary nodes on top.
  const auto drawBoundary = [&](std::uint64_t id, const char* title) {
    const IRECT bounds = NodeBounds(id).GetTranslated(offsetX, offsetY);
    const bool selected = mDocument.Selected() == id;
    g.FillRoundRect(mTheme.panel, bounds, 5.f);
    g.DrawRoundRect(mTheme.accent, bounds, 5.f, nullptr, selected ? 3.f : 2.f);
    g.DrawText(IText(mTheme.textLarge, EAlign::Center, mTheme.accent).WithFont(mTheme.fontBody),
               title, bounds);
  };

  drawBoundary(GraphDocument::kGraphInputId, "in");
  drawBoundary(GraphDocument::kGraphOutputId, "out");

  const auto inPort = PortCenter(GraphDocument::kGraphInputId, 0, true);
  g.FillCircle(mTheme.accent, inPort.first + offsetX, inPort.second + offsetY, kPortRadius);
  const auto outPort = PortCenter(GraphDocument::kGraphOutputId, 0, false);
  g.FillCircle(mTheme.accent, outPort.first + offsetX, outPort.second + offsetY, kPortRadius);

  // Wire delete buttons last: always on top and never hidden by a node.
  for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
  {
    DrawWireDelete(g,
                   WireDeleteBounds(graph.wires[static_cast<std::size_t>(index)])
                     .GetTranslated(offsetX, offsetY),
                   mHoverWire == index);
  }

  DrawWireDelete(g, BoundaryDeleteBounds(false).GetTranslated(offsetX, offsetY),
                 mHoverBoundary == 1);
  DrawWireDelete(g, BoundaryDeleteBounds(true).GetTranslated(offsetX, offsetY),
                 mHoverBoundary == 2);

  DrawScrollbars(g);
}

void GraphCanvasControl::OnMouseDown(float x, float y, const IMouseMod& mod)
{
  RebuildFields();

  // Scrollbars are drawn on top, in screen space: the whole strip swallows
  // the click so a node panned under it is never grabbed at its edge.
  const IRECT vThumb = VScrollThumb();
  const IRECT hThumb = HScrollThumb();

  if (!vThumb.Empty() && VScrollArea().Contains(x, y))
  {
    if (mod.L && VScrollTrack().Contains(x, y))
    {
      mScrollGrab = vThumb.Contains(x, y) ? y - vThumb.T : 0.5f * vThumb.H();
      mDrag = Drag::ScrollV;
      ScrollToThumbY(y - mScrollGrab);
    }

    return;
  }

  if (!hThumb.Empty() && HScrollArea().Contains(x, y))
  {
    if (mod.L && HScrollTrack().Contains(x, y))
    {
      mScrollGrab = hThumb.Contains(x, y) ? x - hThumb.L : 0.5f * hThumb.W();
      mDrag = Drag::ScrollH;
      ScrollToThumbX(x - mScrollGrab);
    }

    return;
  }

  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;
  const Hit hit = HitTest(worldX, worldY);

  if (hit.wire >= 0)
  {
    if (OnBeforeEdit)
      OnBeforeEdit("graph");

    if (mDocument.RemoveWire(hit.wire) && OnStructureChanged)
      OnStructureChanged();

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.boundary != 0)
  {
    const bool hasEndpoint = hit.boundary == 1 ? !mDocument.Description().inputs.empty()
                                              : !mDocument.Description().outputs.empty();

    if (hasEndpoint && OnBeforeEdit)
      OnBeforeEdit("graph");

    const bool changed = hit.boundary == 1 ? mDocument.ClearGraphInput()
                                           : mDocument.ClearGraphOutput();

    if (changed && OnStructureChanged)
      OnStructureChanged();

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.node == 0)
  {
    mDrag = Drag::Pan;
    // Absolute pan tracking: the drag branches below use these instead of the
    // event deltas.
    mDragOrigin = {mPanX, mPanY};
    mGrabX = x;
    mGrabY = y;
    mDocument.Select(0);
    SetDirty(false);
    return;
  }

  if (hit.remove)
  {
    if (OnRequestRemoveNode)
    {
      OnRequestRemoveNode(hit.node);
    }
    else
    {
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

      if (mDocument.RemoveNode(hit.node) && OnStructureChanged)
        OnStructureChanged();
    }

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.power)
  {
    const NodeDesc* node = FindNode(hit.node);

    if (node != nullptr)
    {
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

      if (mDocument.SetNodeEnabled(hit.node, !node->enabled) && OnStructureChanged)
        OnStructureChanged();
    }

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.info)
  {
    if (OnRequestInfo)
      OnRequestInfo(hit.node);

    SetDirty(false);
    return;
  }

  if (hit.file)
  {
    const NodeDesc* node = FindNode(hit.node);
    const NodeTypeInfo* info = node != nullptr ? mCatalog.Find(node->typeId) : nullptr;

    if (info != nullptr && OnRequestFile)
      OnRequestFile(hit.node, info->fileStateKey, info->fileExtension);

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

  if (hit.parameter >= 0)
  {
    if (::galah::iplug::ParameterField* field = FindField(hit.node, hit.parameter))
    {
      const IRECT row = ParameterRowBounds(hit.node, hit.parameter)
                          .GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);

      // A labelled enum is a segment strip: the click picks the value.
      if (!field->ClickSegment(x, row))
      {
        mActiveField = field;
        field->OpenEditor(*this, row);
      }
    }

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

void GraphCanvasControl::OnMouseDrag(float x, float y, float /*dX*/, float /*dY*/,
                                     const IMouseMod& /*mod*/)
{
  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;

  if (mDrag == Drag::Move)
  {
    mDocument.SetNodePosition(mDragNode, {mDragOrigin.x + (worldX - mGrabX),
                                          mDragOrigin.y + (worldY - mGrabY)});
    ClampPan();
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
    // Absolute, not the event deltas: a wheel message leaves iPlug's last
    // cursor position in screen coordinates, which corrupts the next delta.
    mPanX = mDragOrigin.x - (x - mGrabX);
    mPanY = mDragOrigin.y - (y - mGrabY);
    ClampPan();
    SetDirty(false);
  }
  else if (mDrag == Drag::ScrollV)
  {
    ScrollToThumbY(y - mScrollGrab);
  }
  else if (mDrag == Drag::ScrollH)
  {
    ScrollToThumbX(x - mScrollGrab);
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
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

      changed = mDocument.SetGraphOutput(mDragNode, mWireFromPort);
    }
    else if (hit.node != 0 && hit.port >= 0 && !hit.output)
    {
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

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
  ClampPan();
  SetDirty(false);
}

void GraphCanvasControl::OnMouseOver(float x, float y, const IMouseMod& mod)
{
  ::iplug::igraphics::IControl::OnMouseOver(x, y, mod);

  const float worldX = x - mRECT.L + mPanX;
  const float worldY = y - mRECT.T + mPanY;
  const Hit hit = HitTest(worldX, worldY);
  const std::uint64_t hoverTrash = hit.remove ? hit.node : 0;

  if (hoverTrash != mHoverTrash || hit.wire != mHoverWire ||
      hit.boundary != mHoverBoundary)
  {
    mHoverTrash = hoverTrash;
    mHoverWire = hit.wire;
    mHoverBoundary = hit.boundary;
    SetDirty(false);
  }
}

void GraphCanvasControl::OnMouseOut()
{
  ::iplug::igraphics::IControl::OnMouseOut();

  if (mHoverTrash != 0 || mHoverWire >= 0 || mHoverBoundary != 0)
  {
    mHoverTrash = 0;
    mHoverWire = -1;
    mHoverBoundary = 0;
    SetDirty(false);
  }
}

void GraphCanvasControl::OnTextEntryCompletion(const char* str, int /*valIdx*/)
{
  if (mActiveField != nullptr)
  {
    mActiveField->CompleteText(str);
    mActiveField = nullptr;
  }

  SetDirty(false);
}

void GraphCanvasControl::OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int /*valIdx*/)
{
  if (mActiveField != nullptr)
  {
    mActiveField->CompleteMenu(pSelectedMenu);
    mActiveField = nullptr;
  }

  SetDirty(false);
}
} // namespace galah::iplug
