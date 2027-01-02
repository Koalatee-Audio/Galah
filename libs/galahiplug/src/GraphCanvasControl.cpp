#include "galahiplug/GraphCanvasControl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/DrawHelpers.h"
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
constexpr float kPortStem = 10.f;
constexpr float kControlSocketRadius = 4.f;
constexpr float kControlSocketHit = 11.f;
constexpr float kSocketOffset = 9.f;
constexpr float kParameterInset = 14.f;
constexpr float kNodeOuterMargin = 18.f;
// Clear of parameter sockets (which sit 9 px out with a 4 px radius), audio
// port stems and their labels so routed wires stay visually separate.
constexpr float kWireClearance = 24.f;
constexpr float kWireStub = 20.f;
constexpr float kWireCornerRadius = 9.f;
constexpr int kWireSamples = 24;
constexpr float kBoundaryWidth = 90.f;
constexpr float kBoundaryHeight = 46.f;
constexpr int kExposureRowCount = 9;
const char* const kExposureRowLabels[kExposureRowCount] = {
  "id", "group", "min", "max", "skew", "unit", "scale", "kind", "labels"};
constexpr int kFileExposureRowCount = 3;
const char* const kFileExposureRowLabels[kFileExposureRowCount] = {"id", "group", "ext"};
constexpr int kActionExposureRowCount = 1;
const char* const kActionExposureRowLabels[kActionExposureRowCount] = {"id"};

IRECT DeleteBoundsAt(std::pair<float, float> center)
{
  constexpr float kSize = 18.f;
  return IRECT(center.first - kSize * 0.5f, center.second - kSize * 0.5f,
               center.first + kSize * 0.5f, center.second + kSize * 0.5f);
}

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

std::uint64_t DisplayNodeId(const GraphDesc& graph, const NodeDesc& node)
{
  if (node.id != 0)
    return node.id;

  const std::ptrdiff_t index = &node - graph.nodes.data();
  return index >= 0 ? static_cast<std::uint64_t>(index) + 1 : 1;
}

std::string DisplayNodeTitle(const GraphDesc& graph, const NodeDesc& node,
                             const std::string& baseTitle)
{
  return baseTitle + " #" + std::to_string(DisplayNodeId(graph, node));
}

/** Body rows a node needs: one row per parameter. Audio ports sit on the top
 *  and bottom edges, control sockets on the row's left and right edges, so
 *  ports no longer consume body rows. */
int BodyRows(int parameterCount)
{
  return std::max(parameterCount, 1);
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

int GraphCanvasControl::ParameterRowIndex(std::uint64_t nodeId,
                                           const std::string& parameterId) const
{
  const NodeDesc* node = FindNode(nodeId);

  if (node == nullptr)
    return -1;

  const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(*node);

  for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
  {
    if (parameters[static_cast<std::size_t>(row)].id == parameterId)
      return row;
  }

  return -1;
}

std::pair<float, float> GraphCanvasControl::ParameterSocketCenter(
  std::uint64_t nodeId, const std::string& parameterId, bool output) const
{
  const int row = ParameterRowIndex(nodeId, parameterId);

  if (row < 0)
    return {0.f, 0.f};

  const IRECT bounds = NodeBounds(nodeId);
  const IRECT rowBounds = ParameterRowBounds(nodeId, row);
  return {output ? bounds.R + kSocketOffset : bounds.L - kSocketOffset,
          rowBounds.MH()};
}

bool GraphCanvasControl::IsSocketConnected(std::uint64_t nodeId, const std::string& parameterId,
                                            bool output) const
{
  for (const ControlWire& wire : mDocument.Description().controlWires)
  {
    if (output)
    {
      if (mDocument.NodeIdAt(wire.fromNode) == nodeId && wire.fromParameter == parameterId)
        return true;
    }
    else if (mDocument.NodeIdAt(wire.toNode) == nodeId && wire.toParameter == parameterId)
    {
      return true;
    }
  }

  return false;
}

bool GraphCanvasControl::IsParameterDriven(std::uint64_t nodeId,
                                            const std::string& parameterId) const
{
  const int nodeIndex = mDocument.IndexOf(nodeId);

  if (nodeIndex < 0)
    return false;

  const NodeDesc* node = FindNode(nodeId);

  if (node == nullptr)
    return false;

  for (const galah::ParameterDesc& desc : mCatalog.Parameters(*node))
  {
    if (desc.id == parameterId &&
        galah::HasFlag(desc.flags, galah::ParameterFlags::Output))
      return true;
  }

  for (const ControlWire& wire : mDocument.Description().controlWires)
  {
    if (wire.toNode == nodeIndex && wire.toParameter == parameterId)
      return true;
  }

  return false;
}

void GraphCanvasControl::UpdateLiveValues()
{
  for (const NodeDesc& node : mDocument.Description().nodes)
  {
    if (mCatalog.Find(node.typeId) == nullptr)
      continue;

    const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(node);

    for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
    {
      const std::string& parameterId = parameters[static_cast<std::size_t>(row)].id;

      if (NodePickerField* picker = FindPickerField(node.id, row))
      {
        picker->SetReadOnly(IsParameterDriven(node.id, parameterId));

        if (picker == mActivePickerField)
          continue;

        double value = 0.0;

        if (ReadLiveParameter && ReadLiveParameter(node.id, parameterId, value))
          picker->SetValue(value);

        continue;
      }

      ParameterField* field = FindField(node.id, row);

      if (field == nullptr)
        continue;

      field->SetReadOnly(IsParameterDriven(node.id, parameterId));

      if (field == mActiveField)
        continue;

      double value = 0.0;

      if (ReadLiveParameter && ReadLiveParameter(node.id, parameterId, value))
        field->SetValue(galah::SnapToDomain(field->Desc(), value));
    }
  }
}

void GraphCanvasControl::RefreshFields()
{
  mFieldsRevision = -1;
  mActiveField = nullptr;
  mActivePickerField = nullptr;
  RebuildFields();
  SetDirty(false);
}

void GraphCanvasControl::SetCalibratingNode(std::uint64_t nodeId)
{
  if (mCalibratingNode == nodeId)
    return;

  mCalibratingNode = nodeId;
  SetDirty(false);
}

float GraphCanvasControl::NodeHeight(const NodeTypeInfo& info, const NodePorts& ports,
                                     int parameterCount, int subgraphFileSlots,
                                     int subgraphActionSlots) const
{
  (void)ports;
  const float fileRows =
    (info.fileStateKey.empty() ? 0.f : kRowHeight) +
    (info.defaultStateKey.empty() ? 0.f : kRowHeight) +
    kRowHeight * static_cast<float>(std::max(0, subgraphFileSlots));
  const float actionRows = kRowHeight * static_cast<float>(std::max(0, subgraphActionSlots));
  const float exposureRows =
    galah::IsExposedNodeType(info.typeId)
      ? kRowHeight * static_cast<float>(kExposureRowCount)
      : (galah::IsFileExposedNodeType(info.typeId)
           ? kRowHeight * static_cast<float>(kFileExposureRowCount)
           : (galah::IsActionExposedNodeType(info.typeId)
                ? kRowHeight * static_cast<float>(kActionExposureRowCount)
                : 0.f));
  const float calibrationRow = info.typeId == "level_normalize" ? kRowHeight : 0.f;
  // The first body row is the editable node-name row; parameters follow.
  return kHeaderHeight + kRowHeight +
         kRowHeight * static_cast<float>(BodyRows(parameterCount)) + exposureRows + fileRows +
         actionRows + calibrationRow + kFooterHeight + 6.f;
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
      height = NodeHeight(*info, mCatalog.Ports(*node),
                          static_cast<int>(mCatalog.Parameters(*node).size()),
                          static_cast<int>(mCatalog.FileSlots(*node).size()),
                          static_cast<int>(mCatalog.ActionSlots(*node).size()));
  }

  return IRECT(position.x, position.y, position.x + kNodeWidth, position.y + height);
}

IRECT GraphCanvasControl::NameRowBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const float top = bounds.T + kHeaderHeight;
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::NameValueBounds(std::uint64_t id) const
{
  const IRECT bounds = NameRowBounds(id);
  return bounds.GetFromRight(std::min(150.f, bounds.W() * 0.7f)).GetPadded(0.f, -3.f, 0.f, -3.f);
}

void GraphCanvasControl::ApplyNodeName(const std::string& text)
{
  const std::uint64_t nodeId = mActiveNameNode;
  mActiveNameNode = 0;

  const NodeDesc* node = FindNode(nodeId);

  if (node == nullptr)
    return;

  // Trim surrounding whitespace so a blank entry clears the name and a typed
  // label has no accidental padding.
  std::string name = text;
  const std::size_t first = name.find_first_not_of(" \t\r\n");

  if (first == std::string::npos)
  {
    name.clear();
  }
  else
  {
    const std::size_t last = name.find_last_not_of(" \t\r\n");
    name = name.substr(first, last - first + 1);
  }

  if (node->name == name)
    return;

  if (OnBeforeEdit)
    OnBeforeEdit("name:" + std::to_string(nodeId));

  if (mDocument.SetNodeName(nodeId, name) && OnNameChanged)
    OnNameChanged(nodeId);
}

IRECT GraphCanvasControl::ParameterRowBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = NodeBounds(id);
  // Control sockets sit just outside the row's left and right ends; audio
  // ports are on the top/bottom edges of the node. Row 0 of the body is the
  // node-name row, so parameters start one row lower.
  const float top =
    bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(row + 1);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::ParameterValueBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = ParameterRowBounds(id, row);

  if (const ::galah::iplug::NodePickerField* picker = FindPickerField(id, row))
    return picker->ValueBounds(bounds);

  const ::galah::iplug::ParameterField* field = FindField(id, row);
  return field != nullptr ? field->ValueBounds(bounds)
                          : bounds.GetFromRight(92.f).GetPadded(0.f, -3.f, 0.f, -3.f);
}

IRECT GraphCanvasControl::ExposureRowBounds(std::uint64_t id, int row) const
{
  const NodeDesc* node = FindNode(id);

  if (node == nullptr || row < 0)
    return IRECT();

  const bool numeric = galah::IsExposedNodeType(node->typeId);
  const bool file = galah::IsFileExposedNodeType(node->typeId);
  const bool action = galah::IsActionExposedNodeType(node->typeId);
  const int rows = numeric ? kExposureRowCount
                           : (file ? kFileExposureRowCount : kActionExposureRowCount);

  if ((!numeric && !file && !action) || row >= rows)
    return IRECT();

  const int parameterRows = static_cast<int>(mCatalog.Parameters(*node).size());
  const IRECT bounds = NodeBounds(id);
  const float top =
    bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(parameterRows + row + 1);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::ExposureValueBounds(std::uint64_t id, int row) const
{
  const IRECT bounds = ExposureRowBounds(id, row);
  const float width = row == 8 ? 156.f : 92.f;
  return bounds.GetFromRight(std::min(width, bounds.W() * 0.7f))
    .GetPadded(0.f, -3.f, 0.f, -3.f);
}

std::string GraphCanvasControl::ExposureFieldText(const galah::NodeDesc& node, int row) const
{
  if (galah::IsFileExposedNodeType(node.typeId))
  {
    const galah::FileExposureConfig& file = node.fileExposure;

    switch (row)
    {
      case 0: return file.id;
      case 1: return file.group;
      case 2: return file.extension;
      default: return {};
    }
  }

  if (galah::IsActionExposedNodeType(node.typeId))
    return row == 0 ? node.actionExposure.id : std::string();

  const galah::ExposureConfig& config = node.exposure;

  switch (row)
  {
    case 0: return config.id;
    case 1: return config.group;
    case 2:
    {
      char text[32] = {};
      std::snprintf(text, sizeof(text), "%g", config.minValue);
      return text;
    }
    case 3:
    {
      char text[32] = {};
      std::snprintf(text, sizeof(text), "%g", config.maxValue);
      return text;
    }
    case 4:
    {
      char text[32] = {};
      std::snprintf(text, sizeof(text), "%g", config.skew);
      return text;
    }
    case 5: return config.unit;
    case 6:
    {
      char text[32] = {};
      std::snprintf(text, sizeof(text), "%g", config.displayScale);
      return text;
    }
    case 7:
      if (galah::HasFlag(config.flags, galah::ParameterFlags::Boolean))
        return "Toggle";
      if (galah::HasFlag(config.flags, galah::ParameterFlags::Stepped) &&
          config.valueLabels.size() >= 2)
        return "Choice";
      return "Number";
    case 8:
    {
      std::string joined;

      for (const std::string& label : config.valueLabels)
      {
        if (!joined.empty())
          joined += ", ";
        joined += label;
      }

      return joined;
    }
    default: return {};
  }
}

void GraphCanvasControl::ApplyExposureText(const std::string& text)
{
  if (mActiveExposureNode == 0 || mActiveExposureField < 0)
    return;

  const NodeDesc* node = FindNode(mActiveExposureNode);

  if (node == nullptr)
    return;

  if (galah::IsFileExposedNodeType(node->typeId))
  {
    galah::FileExposureConfig fileConfig = node->fileExposure;
    const int fileField = mActiveExposureField;

    if (fileField == 0)
      fileConfig.id = text;
    else if (fileField == 1)
      fileConfig.group = text;
    else if (fileField == 2)
      fileConfig.extension = text;

    if (OnBeforeEdit)
      OnBeforeEdit("fileExposure:" + std::to_string(mActiveExposureNode) + ":" +
                   std::to_string(fileField));

    mDocument.SetNodeFileExposure(mActiveExposureNode, fileConfig);
    mFieldsRevision = -1;

    if (OnExposureChanged)
      OnExposureChanged(mActiveExposureNode);

    return;
  }

  if (galah::IsActionExposedNodeType(node->typeId))
  {
    galah::ActionExposureConfig actionConfig = node->actionExposure;

    if (mActiveExposureField == 0)
      actionConfig.id = text;

    if (OnBeforeEdit)
      OnBeforeEdit("actionExposure:" + std::to_string(mActiveExposureNode) + ":" +
                   std::to_string(mActiveExposureField));

    mDocument.SetNodeActionExposure(mActiveExposureNode, actionConfig);
    mFieldsRevision = -1;

    if (OnExposureChanged)
      OnExposureChanged(mActiveExposureNode);

    return;
  }

  galah::ExposureConfig config = node->exposure;
  const int field = mActiveExposureField;
  const auto parseNumber = [](const std::string& value, double& result)
  {
    if (value.empty())
      return false;

    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);

    if (end == value.c_str() || end == nullptr || *end != '\0' || !std::isfinite(parsed))
      return false;

    result = parsed;
    return true;
  };

  if (field == 0)
  {
    config.id = text;
  }
  else if (field == 1)
  {
    config.group = text;
  }
  else if (field == 2)
  {
    double value = 0.0;
    if (!parseNumber(text, value))
      return;
    config.minValue = value;
  }
  else if (field == 3)
  {
    double value = 0.0;
    if (!parseNumber(text, value))
      return;
    config.maxValue = value;
  }
  else if (field == 4)
  {
    double value = 0.0;
    if (!parseNumber(text, value) || !(value > 0.0))
      return;
    config.skew = value;
  }
  else if (field == 5)
  {
    config.unit = text;
  }
  else if (field == 6)
  {
    double value = 0.0;
    if (!parseNumber(text, value) || !(value > 0.0))
      return;
    config.displayScale = value;
  }
  else if (field == 8)
  {
    config.valueLabels.clear();
    std::string item;

    for (std::size_t index = 0; index <= text.size(); ++index)
    {
      if (index < text.size() && text[index] != ',')
      {
        item.push_back(text[index]);
        continue;
      }

      std::size_t begin = 0;
      std::size_t end = item.size();

      while (begin < end && std::isspace(static_cast<unsigned char>(item[begin])))
        ++begin;
      while (end > begin && std::isspace(static_cast<unsigned char>(item[end - 1])))
        --end;

      if (end > begin)
        config.valueLabels.push_back(item.substr(begin, end - begin));

      item.clear();
    }
  }

  if (OnBeforeEdit)
    OnBeforeEdit("exposure:" + std::to_string(mActiveExposureNode) + ":" +
                 std::to_string(field));

  mDocument.SetNodeExposure(mActiveExposureNode, config);
  mFieldsRevision = -1;

  if (OnExposureChanged)
    OnExposureChanged(mActiveExposureNode);
}

void GraphCanvasControl::ApplyExposureKind(int kind)
{
  if (mActiveExposureNode == 0)
    return;

  const NodeDesc* node = FindNode(mActiveExposureNode);

  if (node == nullptr || !galah::IsExposedNodeType(node->typeId))
    return;

  galah::ExposureConfig config = node->exposure;
  config.flags =
    config.flags & ~(galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean);

  if (kind == 1)
  {
    config.flags = config.flags | galah::ParameterFlags::Stepped |
                   galah::ParameterFlags::Boolean;

    if (config.valueLabels.size() < 2)
      config.valueLabels = {"Off", "On"};
  }
  else if (kind == 2)
  {
    config.flags = config.flags | galah::ParameterFlags::Stepped;

    if (config.valueLabels.size() < 2)
      config.valueLabels = {"Off", "On"};
  }

  if (OnBeforeEdit)
    OnBeforeEdit("exposure:" + std::to_string(mActiveExposureNode) + ":kind");

  mDocument.SetNodeExposure(mActiveExposureNode, config);
  mFieldsRevision = -1;

  if (OnExposureChanged)
    OnExposureChanged(mActiveExposureNode);
}

void GraphCanvasControl::RebuildFields()
{
  if (mFieldsRevision == mDocument.Revision())
    return;

  mFieldsRevision = mDocument.Revision();
  mFields.clear();
  mPickerFields.clear();
  mActiveField = nullptr;
  mActivePickerField = nullptr;

  for (const NodeDesc& node : mDocument.Description().nodes)
  {
    if (mCatalog.Find(node.typeId) == nullptr)
      continue;

    const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(node);

    for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
    {
      ParameterDesc desc = parameters[static_cast<std::size_t>(row)];
      double value = desc.defaultValue;

      for (const ParameterValue& stored : node.parameters)
      {
        if (stored.id == desc.id)
          value = stored.value;
      }

      // A stepped value that follows a sibling count (a switch's select
      // follows its outputs) shows only the valid segments.
      if (!desc.countParameter.empty() && !desc.valueLabels.empty())
      {
        int count = 1;

        // The type's default count first, then the node's configured one.
        for (const ParameterDesc& sibling : parameters)
        {
          if (sibling.id == desc.countParameter)
            count = static_cast<int>(std::lround(sibling.defaultValue));
        }

        for (const ParameterValue& stored : node.parameters)
        {
          if (stored.id == desc.countParameter)
            count = static_cast<int>(std::lround(stored.value));
        }

        desc = galah::NarrowParameterDesc(desc, count);
      }

      // An exposed node's value field uses its inline exposure domain and
      // labels instead of the generic numeric field.
      if (galah::IsExposedNodeType(node.typeId) && desc.id == "value")
      {
        const galah::ExposureConfig& exposure = node.exposure;
        const bool choice =
          galah::HasFlag(exposure.flags, galah::ParameterFlags::Stepped) &&
          exposure.valueLabels.size() >= 2;
        const bool toggle =
          galah::HasFlag(exposure.flags, galah::ParameterFlags::Boolean);
        desc.flags = exposure.flags &
                     (galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean);
        desc.minValue = exposure.minValue;
        desc.maxValue = exposure.maxValue;
        desc.unit = exposure.unit;
        desc.displayScale =
          std::isfinite(exposure.displayScale) && exposure.displayScale > 0.0
            ? exposure.displayScale
            : 1.0;
        desc.countParameter.clear();
        desc.valueLabels = (toggle || choice) ? exposure.valueLabels
                                              : std::vector<std::string>{};

        if (toggle && desc.valueLabels.size() < 2)
          desc.valueLabels = {"Off", "On"};
      }

      value = galah::SnapToDomain(desc, value);

      if (node.typeId == "level_normalize" && desc.id == "probe")
      {
        auto picker = std::make_unique<::galah::iplug::NodePickerField>(
          desc, mTheme, [this]() { return ProbeChoices(); });
        picker->SetValue(value);
        picker->OnChange = [this, nodeId = node.id, parameterId = desc.id](double newValue)
        {
          if (OnBeforeEdit)
            OnBeforeEdit("param:" + std::to_string(nodeId) + ":" + parameterId);

          mDocument.SetParameter(nodeId, parameterId, newValue);
          ApplyParameterLimits(nodeId, parameterId);

          if (OnParameterChanged)
            OnParameterChanged(nodeId, parameterId, newValue);

          SetDirty(false);
        };
        mPickerFields[{node.id, row}] = std::move(picker);
        continue;
      }

      auto field = std::make_unique<::galah::iplug::ParameterField>(desc, mTheme);
      if (galah::IsSubgraphNodeType(node.typeId) && !desc.name.empty())
        field->SetLabel(desc.name);
      field->SetValue(value);

      const bool requiresPrepare =
        galah::HasFlag(desc.flags, galah::ParameterFlags::RequiresPrepare);
      field->OnChange = [this, nodeId = node.id, parameterId = desc.id,
                         requiresPrepare, desc](double newValue)
      {
        const double snapped = galah::SnapToDomain(desc, newValue);

        if (OnBeforeEdit)
          OnBeforeEdit("param:" + std::to_string(nodeId) + ":" + parameterId);

        mDocument.SetParameter(nodeId, parameterId, snapped);

        // Other fields depend on it (port counts, enum sizes): rebuild them on
        // the next interaction, not while this field is still on the stack.
        if (requiresPrepare)
          mFieldsRevision = -1;

        ApplyParameterLimits(nodeId, parameterId);

        if (OnParameterChanged)
          OnParameterChanged(nodeId, parameterId, snapped);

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

  if (mCatalog.Find(node->typeId) == nullptr)
    return;

  const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(*node);

  double count = 0.0;

  for (const ParameterValue& value : node->parameters)
  {
    if (value.id == changedId)
      count = value.value;
  }

  // A stepped value that follows the changed parameter is clamped into it.
  for (const ParameterDesc& desc : parameters)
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

::galah::iplug::NodePickerField* GraphCanvasControl::FindPickerField(std::uint64_t id,
                                                                     int row) const
{
  const auto it = mPickerFields.find({id, row});
  return it != mPickerFields.end() ? it->second.get() : nullptr;
}

std::vector<::galah::iplug::NodePickerItem> GraphCanvasControl::ProbeChoices() const
{
  std::vector<::galah::iplug::NodePickerItem> items;
  const std::vector<galah::NodeDesc>& nodes = mDocument.Description().nodes;

  for (int index = 0; index < static_cast<int>(nodes.size()); ++index)
  {
    const galah::NodeDesc& node = nodes[static_cast<std::size_t>(index)];
    const galah::GraphDesc& graph = mDocument.Description();

    if (node.typeId != "level_probe")
      continue;

    const std::uint64_t shownId = DisplayNodeId(graph, node);
    std::string label = node.name.empty() ? UpperCase(node.typeId) : node.name;
    label += " #" + std::to_string(shownId);

    items.push_back({static_cast<double>(node.id), label});
  }

  return items;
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

IRECT GraphCanvasControl::ExplodeBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  return IRECT(bounds.R - 50.f, bounds.T + 7.f, bounds.R - 32.f, bounds.T + 25.f);
}

IRECT GraphCanvasControl::CalibrateButtonBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const float bottom = bounds.B - kFooterHeight - 8.f;
  return IRECT(bounds.L + kParameterInset, bottom - (kRowHeight - 4.f),
               bounds.R - kParameterInset, bottom);
}

IRECT GraphCanvasControl::FileIconBounds(std::uint64_t id) const
{
  const IRECT bounds = NodeBounds(id);
  const NodeDesc* node = FindNode(id);
  const int rows =
    node != nullptr && mCatalog.Find(node->typeId) != nullptr
      ? BodyRows(static_cast<int>(mCatalog.Parameters(*node).size()))
      : 1;
  const float top = bounds.T + kHeaderHeight + kRowHeight * static_cast<float>(rows + 1);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::DefaultFileIconBounds(std::uint64_t id) const
{
  const IRECT fileRow = FileIconBounds(id);
  return fileRow.GetTranslated(0.f, kRowHeight);
}

IRECT GraphCanvasControl::SubgraphFileRowBounds(std::uint64_t id, int slotIndex) const
{
  const NodeDesc* node = FindNode(id);

  if (node == nullptr || mCatalog.Find(node->typeId) == nullptr || slotIndex < 0)
    return IRECT();

  const NodeTypeInfo* info = mCatalog.Find(node->typeId);

  if (info == nullptr)
    return IRECT();

  const int parameterRows = static_cast<int>(mCatalog.Parameters(*node).size());
  const int bodyRows = BodyRows(parameterRows);
  const int genericFileRows = (info->fileStateKey.empty() ? 0 : 1) +
                              (info->defaultStateKey.empty() ? 0 : 1);
  const IRECT bounds = NodeBounds(id);
  const float top = bounds.T + kHeaderHeight +
                    kRowHeight * static_cast<float>(bodyRows + 1 + genericFileRows + slotIndex);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

IRECT GraphCanvasControl::SubgraphActionRowBounds(std::uint64_t id, int slotIndex) const
{
  const NodeDesc* node = FindNode(id);

  if (node == nullptr || mCatalog.Find(node->typeId) == nullptr || slotIndex < 0)
    return IRECT();

  const NodeTypeInfo* info = mCatalog.Find(node->typeId);

  if (info == nullptr)
    return IRECT();

  const int parameterRows = static_cast<int>(mCatalog.Parameters(*node).size());
  const int bodyRows = BodyRows(parameterRows);
  const int genericFileRows = (info->fileStateKey.empty() ? 0 : 1) +
                              (info->defaultStateKey.empty() ? 0 : 1);
  const int fileSlots = static_cast<int>(mCatalog.FileSlots(*node).size());
  const IRECT bounds = NodeBounds(id);
  const float top =
    bounds.T + kHeaderHeight +
    kRowHeight * static_cast<float>(bodyRows + 1 + genericFileRows + fileSlots + slotIndex);
  return IRECT(bounds.L + kParameterInset, top, bounds.R - kParameterInset, top + kRowHeight);
}

std::pair<float, float> GraphCanvasControl::ActionSocketCenter(std::uint64_t id, bool output,
                                                               const std::string& slot) const
{
  const IRECT bounds = NodeBounds(id);

  if (output)
  {
    // Exposed-action source socket on the right edge of its id row.
    return {bounds.R + kSocketOffset, ExposureRowBounds(id, 0).MH()};
  }

  const NodeDesc* node = FindNode(id);

  if (node != nullptr && galah::IsSubgraphNodeType(node->typeId) && !slot.empty())
  {
    const std::vector<NodeActionSlot>& slots = mCatalog.ActionSlots(*node);

    for (int index = 0; index < static_cast<int>(slots.size()); ++index)
    {
      if (slots[static_cast<std::size_t>(index)].slot == slot)
        return {bounds.L - kSocketOffset, SubgraphActionRowBounds(id, index).MH()};
    }
  }

  // LevelNormalize destination socket on the left edge of its calibrate row.
  return {bounds.L - kSocketOffset, CalibrateButtonBounds(id).MH()};
}

std::pair<float, float> GraphCanvasControl::FileSocketCenter(std::uint64_t id,
                                                             bool output,
                                                             const std::string& slot) const
{
  const IRECT bounds = NodeBounds(id);

  if (output)
  {
    // Exposed-file source socket on the right edge of the first parameter row
    // (below the name row).
    return {bounds.R + kSocketOffset,
            bounds.T + kHeaderHeight + 1.5f * kRowHeight};
  }

  const NodeDesc* node = FindNode(id);

  if (node != nullptr && galah::IsSubgraphNodeType(node->typeId) && !slot.empty())
  {
    const std::vector<NodeFileSlot>& slots = mCatalog.FileSlots(*node);

    for (int index = 0; index < static_cast<int>(slots.size()); ++index)
    {
      if (slots[static_cast<std::size_t>(index)].slot == slot)
        return {bounds.L - kSocketOffset, SubgraphFileRowBounds(id, index).MH()};
    }
  }

  // Loader destination socket on the left edge of its file row.
  return {bounds.L - kSocketOffset, FileIconBounds(id).MH()};
}

std::pair<float, float> GraphCanvasControl::PortCenter(std::uint64_t id, int port,
                                                       bool output) const
{
  const IRECT bounds = NodeBounds(id);

  if (id == GraphDocument::kGraphInputId)
    return {bounds.R + kPortStem, bounds.MH()};

  if (id == GraphDocument::kGraphOutputId)
    return {bounds.L - kPortStem, bounds.MH()};

  // Audio inputs sit on short stems above the top edge and outputs below the
  // bottom edge, so their sockets stay outside the node body and are never
  // covered by the footer. The parameter row edges are reserved for control
  // sockets.
  const NodeDesc* node = FindNode(id);
  const NodePorts ports = node != nullptr ? mCatalog.Ports(*node) : NodePorts{};
  const int count = output ? ports.outputs : ports.inputs;
  const float span = static_cast<float>(std::max(count, 1));
  const float x = bounds.L +
                    bounds.W() * (static_cast<float>(port) + 1.f) / (span + 1.f);
  const float y = output ? bounds.B + kPortStem : bounds.T - kPortStem;
  return {x, y};
}

GraphCanvasControl::WireEnd GraphCanvasControl::AudioEnd(std::uint64_t nodeId, int port,
                                                          bool output) const
{
  const auto point = PortCenter(nodeId, port, output);
  WireEnd end;
  end.x = point.first;
  end.y = point.second;

  if (nodeId == GraphDocument::kGraphInputId)
    end.dx = 1.f;
  else if (nodeId == GraphDocument::kGraphOutputId)
    end.dx = -1.f;
  else if (output)
    end.dy = 1.f;
  else
    end.dy = -1.f;

  return end;
}

GraphCanvasControl::WireEnd GraphCanvasControl::ControlEnd(
  std::uint64_t nodeId, const std::string& parameterId, bool output) const
{
  const auto point = ParameterSocketCenter(nodeId, parameterId, output);
  WireEnd end;
  end.x = point.first;
  end.y = point.second;
  end.dx = output ? 1.f : -1.f;
  return end;
}

GraphCanvasControl::WireEnd GraphCanvasControl::FileEnd(std::uint64_t nodeId,
                                                         bool output,
                                                         const std::string& slot) const
{
  const auto point = FileSocketCenter(nodeId, output, slot);
  WireEnd end;
  end.x = point.first;
  end.y = point.second;
  end.dx = output ? 1.f : -1.f;
  return end;
}

GraphCanvasControl::WireEnd GraphCanvasControl::ActionEnd(std::uint64_t nodeId,
                                                           bool output,
                                                           const std::string& slot) const
{
  const auto point = ActionSocketCenter(nodeId, output, slot);
  WireEnd end;
  end.x = point.first;
  end.y = point.second;
  end.dx = output ? 1.f : -1.f;
  return end;
}

GraphCanvasControl::WirePath GraphCanvasControl::RouteWire(const WireEnd& from,
                                                           const WireEnd& to) const
{
  struct Point
  {
    float x = 0.f;
    float y = 0.f;
  };

  const auto distance = [](const Point& a, const Point& b)
  { return Distance(a.x, a.y, b.x, b.y); };
  const auto cubicPoint = [](const WireCubic& c, float t)
  {
    const float u = 1.f - t;
    const float a = u * u * u;
    const float b = 3.f * u * u * t;
    const float d = 3.f * u * t * t;
    const float e = t * t * t;
    return Point{a * c.x0 + b * c.c1x + d * c.c2x + e * c.x1,
                 a * c.y0 + b * c.c1y + d * c.c2y + e * c.y1};
  };

  WirePath path;

  // A free cursor (wire being dragged) gets one smooth curve that leaves the
  // source port along its outward normal.
  if ((to.dx == 0.f && to.dy == 0.f) || (from.dx == 0.f && from.dy == 0.f))
  {
    const float span = Distance(from.x, from.y, to.x, to.y);
    const float reach = std::clamp(span * 0.45f, 18.f, 140.f);
    path.push_back({from.x, from.y, from.x + from.dx * reach, from.y + from.dy * reach,
                    to.x + to.dx * reach, to.y + to.dy * reach, to.x, to.y});
    return path;
  }

  std::vector<IRECT> obstacles;
  std::vector<IRECT> bodies;
  const auto addObstacle = [this, &obstacles, &bodies](std::uint64_t id)
  {
    const IRECT bounds = NodeBounds(id);
    bodies.push_back(bounds);
    obstacles.push_back(bounds.GetPadded(kWireClearance));
  };
  addObstacle(GraphDocument::kGraphInputId);
  addObstacle(GraphDocument::kGraphOutputId);

  for (const NodeDesc& node : mDocument.Description().nodes)
    addObstacle(node.id);

  const auto insideRect = [](const Point& point, const IRECT& rect)
  {
    constexpr float kEps = 0.01f;
    return point.x > rect.L + kEps && point.x < rect.R - kEps &&
           point.y > rect.T + kEps && point.y < rect.B - kEps;
  };

  const auto insideObstacle = [&obstacles, &insideRect](const Point& point)
  {
    for (const IRECT& rect : obstacles)
    {
      if (insideRect(point, rect))
        return true;
    }

    return false;
  };

  // A direct curve begins inside its own endpoint node's clearance padding.
  // For those two nodes keep the unpadded body as the obstacle (so the curve
  // cannot cross its own node), while every other node keeps the full wire
  // clearance so parameter sockets stay clear.
  const auto insideDirectObstacle = [&obstacles, &bodies, &insideRect, &from,
                                     &to](const Point& point)
  {
    for (std::size_t index = 0; index < obstacles.size(); ++index)
    {
      const IRECT& rect = obstacles[index];
      const bool endpoint =
        rect.Contains(from.x, from.y) || rect.Contains(to.x, to.y);
      const IRECT& check = endpoint ? bodies[index] : rect;

      if (insideRect(point, check))
        return true;
    }

    return false;
  };

  // Prefer a direct port-to-port curve. It is readable and keeps the delete
  // affordance naturally centred; fall back to routed lanes only when it
  // would pass through a node.
  {
    const float span = Distance(from.x, from.y, to.x, to.y);
    const float reach = std::clamp(span * 0.45f, 22.f, 150.f);
    const WireCubic direct{from.x, from.y, from.x + from.dx * reach,
                           from.y + from.dy * reach, to.x + to.dx * reach,
                           to.y + to.dy * reach, to.x, to.y};
    bool clear = true;

    for (int sample = 1; sample < kWireSamples && clear; ++sample)
    {
      const Point point = cubicPoint(direct, static_cast<float>(sample) /
                                               static_cast<float>(kWireSamples));

      if (insideDirectObstacle(point))
        clear = false;
    }

    if (clear)
    {
      path.push_back(direct);
      return path;
    }
  }

  const Point start{from.x + from.dx * kWireStub, from.y + from.dy * kWireStub};
  const Point end{to.x + to.dx * kWireStub, to.y + to.dy * kWireStub};

  std::vector<float> xs{start.x, end.x};
  std::vector<float> ys{start.y, end.y};

  for (const IRECT& rect : obstacles)
  {
    xs.push_back(rect.L);
    xs.push_back(rect.R);
    ys.push_back(rect.T);
    ys.push_back(rect.B);
  }

  const auto sortUnique = [](std::vector<float>& values)
  {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end(),
                             [](float a, float b) { return std::fabs(a - b) <= 0.5f; }),
                 values.end());
  };
  sortUnique(xs);
  sortUnique(ys);

  const int nx = static_cast<int>(xs.size());
  const int ny = static_cast<int>(ys.size());
  std::vector<unsigned char> valid(static_cast<std::size_t>(nx) * ny, 1);

  for (int iy = 0; iy < ny; ++iy)
  {
    for (int ix = 0; ix < nx; ++ix)
    {
      if (insideObstacle({xs[static_cast<std::size_t>(ix)],
                          ys[static_cast<std::size_t>(iy)]}))
        valid[static_cast<std::size_t>(iy) * nx + ix] = 0;
    }
  }

  const auto indexOf = [](const std::vector<float>& values, float value)
  {
    int best = 0;

    for (int index = 1; index < static_cast<int>(values.size()); ++index)
    {
      if (std::fabs(values[static_cast<std::size_t>(index)] - value) <
          std::fabs(values[static_cast<std::size_t>(best)] - value))
        best = index;
    }

    return best;
  };

  const int startX = indexOf(xs, start.x);
  const int startY = indexOf(ys, start.y);
  const int endX = indexOf(xs, end.x);
  const int endY = indexOf(ys, end.y);

  const auto dirIndex = [](float dx, float dy)
  {
    if (dx > 0.5f) return 0;
    if (dy > 0.5f) return 1;
    if (dx < -0.5f) return 2;
    if (dy < -0.5f) return 3;
    return -1;
  };

  constexpr int kStepX[4] = {1, 0, -1, 0};
  constexpr int kStepY[4] = {0, 1, 0, -1};
  constexpr float kTurnCost = 24.f;

  const auto segmentClear = [&obstacles](const Point& a, const Point& b)
  {
    constexpr float kEps = 0.01f;

    if (std::fabs(a.y - b.y) < 0.01f)
    {
      const float lo = std::min(a.x, b.x);
      const float hi = std::max(a.x, b.x);

      for (const IRECT& rect : obstacles)
      {
        if (a.y > rect.T + kEps && a.y < rect.B - kEps &&
            std::max(lo, rect.L) < std::min(hi, rect.R) - kEps)
          return false;
      }

      return true;
    }

    const float lo = std::min(a.y, b.y);
    const float hi = std::max(a.y, b.y);

    for (const IRECT& rect : obstacles)
    {
      if (a.x > rect.L + kEps && a.x < rect.R - kEps &&
          std::max(lo, rect.T) < std::min(hi, rect.B) - kEps)
        return false;
    }

    return true;
  };

  std::vector<Point> polyline;
  const bool startValid =
    valid[static_cast<std::size_t>(startY) * nx + startX] != 0;
  const bool endValid = valid[static_cast<std::size_t>(endY) * nx + endX] != 0;

  if (startValid && endValid)
  {
    const int stateCount = nx * ny * 4;
    std::vector<float> best(static_cast<std::size_t>(stateCount),
                            std::numeric_limits<float>::infinity());
    std::vector<int> previous(static_cast<std::size_t>(stateCount), -1);
    using QueueEntry = std::pair<float, int>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>,
                        std::greater<QueueEntry>>
      queue;

    const int startDir = dirIndex(from.dx, from.dy);
    const int finalDir = dirIndex(-to.dx, -to.dy);
    const int startCell = startY * nx + startX;
    const int endCell = endY * nx + endX;

    if (startDir >= 0)
    {
      const int state = startCell * 4 + startDir;
      best[static_cast<std::size_t>(state)] = 0.f;
      queue.push({0.f, state});
    }
    else
    {
      for (int dir = 0; dir < 4; ++dir)
      {
        const int state = startCell * 4 + dir;
        best[static_cast<std::size_t>(state)] = 0.f;
        queue.push({0.f, state});
      }
    }

    int goalState = -1;
    float goalCost = std::numeric_limits<float>::infinity();

    while (!queue.empty())
    {
      const auto [cost, state] = queue.top();
      queue.pop();

      if (cost > best[static_cast<std::size_t>(state)] + 0.001f)
        continue;

      if (cost >= goalCost)
        break;

      const int cell = state / 4;
      const int dir = state % 4;
      const int ix = cell % nx;
      const int iy = cell / nx;

      if (cell == endCell)
      {
        const float total = cost + (dir == finalDir ? 0.f : kTurnCost);

        if (total < goalCost)
        {
          goalCost = total;
          goalState = state;
        }

        continue;
      }

      const Point current{xs[static_cast<std::size_t>(ix)],
                          ys[static_cast<std::size_t>(iy)]};

      for (int nextDir = 0; nextDir < 4; ++nextDir)
      {
        const int nextX = ix + kStepX[nextDir];
        const int nextY = iy + kStepY[nextDir];

        if (nextX < 0 || nextX >= nx || nextY < 0 || nextY >= ny ||
            valid[static_cast<std::size_t>(nextY) * nx + nextX] == 0)
          continue;

        const Point next{xs[static_cast<std::size_t>(nextX)],
                         ys[static_cast<std::size_t>(nextY)]};

        if (!segmentClear(current, next))
          continue;

        const float nextCost =
          cost + distance(current, next) + (nextDir == dir ? 0.f : kTurnCost);
        const int nextState = (nextY * nx + nextX) * 4 + nextDir;

        if (nextCost < best[static_cast<std::size_t>(nextState)] - 0.001f)
        {
          best[static_cast<std::size_t>(nextState)] = nextCost;
          previous[static_cast<std::size_t>(nextState)] = state;
          queue.push({nextCost, nextState});
        }
      }
    }

    if (goalState >= 0)
    {
      std::vector<Point> gridPoints;

      for (int state = goalState; state >= 0;
           state = previous[static_cast<std::size_t>(state)])
      {
        const int cell = state / 4;
        gridPoints.push_back({xs[static_cast<std::size_t>(cell % nx)],
                              ys[static_cast<std::size_t>(cell / nx)]});
      }

      std::reverse(gridPoints.begin(), gridPoints.end());
      polyline.push_back({from.x, from.y});
      polyline.push_back(start);

      for (const Point& point : gridPoints)
      {
        if (polyline.empty() || distance(polyline.back(), point) > 0.5f)
          polyline.push_back(point);
      }

      if (polyline.empty() || distance(polyline.back(), end) > 0.5f)
        polyline.push_back(end);

      polyline.push_back({to.x, to.y});
    }
  }

  if (polyline.empty())
  {
    // Degenerate obstacle layout: keep the wire connected and visible even
    // when no clean lane was found.
    path.push_back({from.x, from.y, start.x, start.y, end.x, end.y, to.x, to.y});
    return path;
  }

  // Remove duplicate and collinear points so corners are real turns.
  std::vector<Point> simplified;

  for (const Point& point : polyline)
  {
    if (simplified.empty() || distance(simplified.back(), point) > 0.5f)
      simplified.push_back(point);
  }

  bool collapsed = true;

  while (collapsed && simplified.size() >= 3)
  {
    collapsed = false;
    std::vector<Point> reduced;
    reduced.push_back(simplified.front());

    for (std::size_t index = 1; index + 1 < simplified.size(); ++index)
    {
      const Point& a = reduced.back();
      const Point& b = simplified[index];
      const Point& c = simplified[index + 1];
      const float cross = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
      const float dot = (b.x - a.x) * (c.x - b.x) + (b.y - a.y) * (c.y - b.y);

      if (std::fabs(cross) < 0.01f && dot >= 0.f)
      {
        collapsed = true;
        continue;
      }

      reduced.push_back(b);
    }

    reduced.push_back(simplified.back());
    simplified = std::move(reduced);
  }

  if (simplified.size() < 2)
    return path;

  const auto emitLine = [&path](const Point& a, const Point& b)
  {
    if (Distance(a.x, a.y, b.x, b.y) < 0.01f)
      return;

    path.push_back({a.x, a.y,
                    a.x + (b.x - a.x) / 3.f, a.y + (b.y - a.y) / 3.f,
                    a.x + (b.x - a.x) * 2.f / 3.f, a.y + (b.y - a.y) * 2.f / 3.f,
                    b.x, b.y});
  };

  Point current = simplified.front();

  for (std::size_t index = 0; index + 1 < simplified.size(); ++index)
  {
    const Point a = simplified[index];
    const Point b = simplified[index + 1];
    const float length = distance(a, b);

    if (length < 0.01f)
      continue;

    const Point dir{(b.x - a.x) / length, (b.y - a.y) / length};
    const float trimEnd =
      (index + 2 < simplified.size())
        ? std::min(kWireCornerRadius, length * 0.5f)
        : 0.f;
    const Point segEnd{b.x - dir.x * trimEnd, b.y - dir.y * trimEnd};
    emitLine(current, segEnd);

    if (index + 2 < simplified.size())
    {
      const Point c = simplified[index + 2];
      const float nextLength = distance(b, c);

      if (nextLength > 0.01f)
      {
        const Point nextDir{(c.x - b.x) / nextLength, (c.y - b.y) / nextLength};
        const float trimStart = std::min(kWireCornerRadius, nextLength * 0.5f);
        const Point cornerEnd{b.x + nextDir.x * trimStart,
                              b.y + nextDir.y * trimStart};
        // Quadratic corner as an equivalent cubic, with the corner point b
        // as the control intersection.
        path.push_back({segEnd.x, segEnd.y,
                        segEnd.x + (b.x - segEnd.x) * 2.f / 3.f,
                        segEnd.y + (b.y - segEnd.y) * 2.f / 3.f,
                        cornerEnd.x + (b.x - cornerEnd.x) * 2.f / 3.f,
                        cornerEnd.y + (b.y - cornerEnd.y) * 2.f / 3.f,
                        cornerEnd.x, cornerEnd.y});
        current = cornerEnd;
      }
      else
      {
        current = segEnd;
      }
    }
    else
    {
      current = segEnd;
    }
  }

  return path;
}

std::pair<float, float> GraphCanvasControl::WireMidpoint(const WirePath& path) const
{
  if (path.empty())
    return {0.f, 0.f};

  struct Sample
  {
    float x = 0.f;
    float y = 0.f;
    float distance = 0.f;
  };

  std::vector<Sample> samples;

  for (const WireCubic& cubic : path)
  {
    for (int index = 0; index <= kWireSamples; ++index)
    {
      const float t = static_cast<float>(index) / static_cast<float>(kWireSamples);
      const float u = 1.f - t;
      const float a = u * u * u;
      const float b = 3.f * u * u * t;
      const float c = 3.f * u * t * t;
      const float d = t * t * t;
      const Sample point{a * cubic.x0 + b * cubic.c1x + c * cubic.c2x + d * cubic.x1,
                         a * cubic.y0 + b * cubic.c1y + c * cubic.c2y + d * cubic.y1,
                         0.f};

      if (samples.empty())
      {
        samples.push_back(point);
      }
      else
      {
        const Sample& previous = samples.back();
        Sample next = point;
        next.distance =
          previous.distance + Distance(previous.x, previous.y, next.x, next.y);
        samples.push_back(next);
      }
    }
  }

  if (samples.size() < 2 || samples.back().distance <= 0.001f)
    return {samples.front().x, samples.front().y};

  const float target = 0.5f * samples.back().distance;

  for (std::size_t index = 1; index < samples.size(); ++index)
  {
    const Sample& previous = samples[index - 1];
    const Sample& next = samples[index];

    if (next.distance >= target)
    {
      const float span = next.distance - previous.distance;

      if (span <= 0.001f)
        return {next.x, next.y};

      const float t = (target - previous.distance) / span;
      return {previous.x + (next.x - previous.x) * t,
              previous.y + (next.y - previous.y) * t};
    }
  }

  return {samples.back().x, samples.back().y};
}

float GraphCanvasControl::WireDistance(const WirePath& path, float px, float py) const
{
  const auto pointOnCubic = [](const WireCubic& cubic, float t)
  {
    const float u = 1.f - t;
    const float a = u * u * u;
    const float b = 3.f * u * u * t;
    const float c = 3.f * u * t * t;
    const float d = t * t * t;
    return std::pair<float, float>{
      a * cubic.x0 + b * cubic.c1x + c * cubic.c2x + d * cubic.x1,
      a * cubic.y0 + b * cubic.c1y + c * cubic.c2y + d * cubic.y1};
  };
  const auto segmentDistance = [px, py](float ax, float ay, float bx, float by)
  {
    const float dx = bx - ax;
    const float dy = by - ay;
    const float lengthSquared = dx * dx + dy * dy;
    float t = lengthSquared > 1e-6f
                ? ((px - ax) * dx + (py - ay) * dy) / lengthSquared
                : 0.f;
    t = std::clamp(t, 0.f, 1.f);
    return Distance(px, py, ax + dx * t, ay + dy * t);
  };

  float best = std::numeric_limits<float>::infinity();
  constexpr int kSteps = 12;

  for (const WireCubic& cubic : path)
  {
    auto previous = pointOnCubic(cubic, 0.f);

    for (int index = 1; index <= kSteps; ++index)
    {
      const auto next =
        pointOnCubic(cubic, static_cast<float>(index) / static_cast<float>(kSteps));
      best = std::min(best, segmentDistance(previous.first, previous.second, next.first,
                                            next.second));
      previous = next;
    }
  }

  return best;
}

void GraphCanvasControl::DrawWire(IGraphics& g, const WireEnd& from, const WireEnd& to,
                                  const IColor& color, float thickness) const
{
  const WirePath path = RouteWire(from, to);

  if (path.empty())
    return;

  const float offsetX = mRECT.L - mPanX;
  const float offsetY = mRECT.T - mPanY;
  g.PathMoveTo(path.front().x0 + offsetX, path.front().y0 + offsetY);

  for (const WireCubic& cubic : path)
  {
    g.PathCubicBezierTo(cubic.c1x + offsetX, cubic.c1y + offsetY,
                        cubic.c2x + offsetX, cubic.c2y + offsetY,
                        cubic.x1 + offsetX, cubic.y1 + offsetY);
  }

  g.PathStroke(IPattern(color), thickness);
}

IRECT GraphCanvasControl::WireDeleteBounds(const Wire& wire) const
{
  const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
  const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

  if (from == 0 || to == 0)
    return IRECT();

  const WirePath path =
    RouteWire(AudioEnd(from, wire.fromPort, true), AudioEnd(to, wire.toPort, false));
  return DeleteBoundsAt(WireMidpoint(path));
}

IRECT GraphCanvasControl::ControlWireDeleteBounds(const ControlWire& wire) const
{
  const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
  const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);
  const auto fromPoint = ParameterSocketCenter(from, wire.fromParameter, true);
  const auto toPoint = ParameterSocketCenter(to, wire.toParameter, false);

  if ((fromPoint.first == 0.f && fromPoint.second == 0.f) ||
      (toPoint.first == 0.f && toPoint.second == 0.f))
    return IRECT();

  const WirePath path = RouteWire(ControlEnd(from, wire.fromParameter, true),
                                  ControlEnd(to, wire.toParameter, false));
  return DeleteBoundsAt(WireMidpoint(path));
}

IRECT GraphCanvasControl::FileWireDeleteBounds(const FileWire& wire) const
{
  const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
  const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

  if (from == 0 || to == 0)
    return IRECT();

  const WirePath path = RouteWire(FileEnd(from, true), FileEnd(to, false, wire.toSlot));
  return DeleteBoundsAt(WireMidpoint(path));
}

IRECT GraphCanvasControl::ActionWireDeleteBounds(const ActionWire& wire) const
{
  const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
  const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

  if (from == 0 || to == 0)
    return IRECT();

  const WirePath path = RouteWire(ActionEnd(from, true), ActionEnd(to, false, wire.toSlot));
  return DeleteBoundsAt(WireMidpoint(path));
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

    const WirePath path =
      RouteWire(AudioEnd(from, endpoint.port, true),
                AudioEnd(GraphDocument::kGraphOutputId, 0, false));
    return DeleteBoundsAt(WireMidpoint(path));
  }

  if (graph.inputs.empty())
    return IRECT();

  const GraphEndpoint& endpoint = graph.inputs.front();
  const std::uint64_t to = mDocument.NodeIdAt(endpoint.node);

  if (to == 0)
    return IRECT();

  const WirePath path =
    RouteWire(AudioEnd(GraphDocument::kGraphInputId, 0, true),
              AudioEnd(to, endpoint.port, false));
  return DeleteBoundsAt(WireMidpoint(path));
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

GraphDocument::Position GraphCanvasControl::SpawnPosition(const NodeTypeInfo& info) const
{
  const float width = kNodeWidth;
  const float height = NodeHeight(info, NodePorts{},
                                   static_cast<int>(info.parameters.size()), 0, 0);
  const IRECT view(mPanX, mPanY, mPanX + mRECT.W(), mPanY + mRECT.H());
  const IRECT usable = view.GetPadded(-kNodeOuterMargin);
  const GraphDocument::Position center = CenterPosition(width, height);

  if (usable.W() < width || usable.H() < height)
    return center;

  const auto overlaps = [this](const IRECT& candidate)
  {
    // Leave room for the port/socket stems and a readable wire gap around
    // every node. The candidate and the existing node both own margins.
    const IRECT padded = candidate.GetPadded(2.f * kNodeOuterMargin);

    if (padded.Intersects(NodeBounds(GraphDocument::kGraphInputId)) ||
        padded.Intersects(NodeBounds(GraphDocument::kGraphOutputId)))
      return true;

    for (const NodeDesc& node : mDocument.Description().nodes)
    {
      if (padded.Intersects(NodeBounds(node.id)))
        return true;
    }

    return false;
  };

  const float stepX = width + 2.f * kNodeOuterMargin + 20.f;
  const float stepY = height + 2.f * kNodeOuterMargin + 20.f;

  for (int ring = 0; ring <= 4; ++ring)
  {
    for (int dy = -ring; dy <= ring; ++dy)
    {
      for (int dx = -ring; dx <= ring; ++dx)
      {
        if (std::max(std::abs(dx), std::abs(dy)) != ring)
          continue;

        GraphDocument::Position candidate{
          std::clamp(center.x + static_cast<float>(dx) * stepX, usable.L, usable.R - width),
          std::clamp(center.y + static_cast<float>(dy) * stepY, usable.T, usable.B - height)};
        const IRECT bounds(candidate.x, candidate.y, candidate.x + width,
                           candidate.y + height);

        if (!overlaps(bounds))
          return candidate;
      }
    }
  }

  return center;
}

IRECT GraphCanvasControl::ContentBounds() const
{
  const auto outer = [this](std::uint64_t id)
  { return NodeBounds(id).GetPadded(kNodeOuterMargin); };
  IRECT content = outer(GraphDocument::kGraphInputId).Union(
    outer(GraphDocument::kGraphOutputId));

  for (const NodeDesc& node : mDocument.Description().nodes)
    content = content.Union(outer(node.id));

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

  for (int index = static_cast<int>(graph.controlWires.size()) - 1; index >= 0; --index)
  {
    const IRECT button =
      ControlWireDeleteBounds(graph.controlWires[static_cast<std::size_t>(index)]);

    if (button.W() > 0.f && button.Contains(x, y))
    {
      Hit hit;
      hit.controlWire = index;
      return hit;
    }
  }

  for (int index = static_cast<int>(graph.fileWires.size()) - 1; index >= 0; --index)
  {
    const IRECT button =
      FileWireDeleteBounds(graph.fileWires[static_cast<std::size_t>(index)]);

    if (button.W() > 0.f && button.Contains(x, y))
    {
      Hit hit;
      hit.fileWire = index;
      return hit;
    }
  }

  for (int index = static_cast<int>(graph.actionWires.size()) - 1; index >= 0; --index)
  {
    const IRECT button =
      ActionWireDeleteBounds(graph.actionWires[static_cast<std::size_t>(index)]);

    if (button.W() > 0.f && button.Contains(x, y))
    {
      Hit hit;
      hit.actionWire = index;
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

    if (galah::IsFileExposedNodeType(node.typeId))
    {
      const auto socket = FileSocketCenter(node.id, true);

      if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.fileNode = node.id;
        hit.fileOutput = true;
        return hit;
      }
    }

    if (info->fileSlot)
    {
      const auto socket = FileSocketCenter(node.id, false);

      if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.fileNode = node.id;
        hit.fileOutput = false;
        return hit;
      }
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeFileSlot>& slots = mCatalog.FileSlots(node);

      for (const NodeFileSlot& slot : slots)
      {
        const auto socket = FileSocketCenter(node.id, false, slot.slot);

        if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
        {
          Hit hit;
          hit.node = node.id;
          hit.fileNode = node.id;
          hit.fileOutput = false;
          hit.fileSlot = slot.slot;
          hit.fileExtension = slot.extension;
          return hit;
        }
      }
    }

    if (galah::IsActionExposedNodeType(node.typeId))
    {
      const auto socket = ActionSocketCenter(node.id, true);

      if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.actionNode = node.id;
        hit.actionOutput = true;
        return hit;
      }
    }

    if (node.typeId == "level_normalize")
    {
      const auto socket = ActionSocketCenter(node.id, false, "calibrate");

      if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.actionNode = node.id;
        hit.actionOutput = false;
        hit.actionSlot = "calibrate";
        return hit;
      }
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeActionSlot>& slots = mCatalog.ActionSlots(node);

      for (const NodeActionSlot& slot : slots)
      {
        const auto socket = ActionSocketCenter(node.id, false, slot.slot);

        if (Distance(x, y, socket.first, socket.second) <= kControlSocketHit)
        {
          Hit hit;
          hit.node = node.id;
          hit.actionNode = node.id;
          hit.actionOutput = false;
          hit.actionSlot = slot.slot;
          return hit;
        }
      }
    }

    const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(node);

    // Control sockets sit just inside each parameter row's left and right
    // edges. They win over the parameter value field so a click near the edge
    // grabs the socket.
    for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
    {
      const galah::ParameterDesc& desc = parameters[static_cast<std::size_t>(row)];
      const bool isOutput = galah::HasFlag(desc.flags, galah::ParameterFlags::Output);
      const std::string& parameterId = desc.id;
      const auto inSocket = ParameterSocketCenter(node.id, parameterId, false);
      const auto outSocket = ParameterSocketCenter(node.id, parameterId, true);

      if (!isOutput && Distance(x, y, inSocket.first, inSocket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.controlNode = node.id;
        hit.controlParameter = parameterId;
        hit.controlOutput = false;
        return hit;
      }

      if (Distance(x, y, outSocket.first, outSocket.second) <= kControlSocketHit)
      {
        Hit hit;
        hit.node = node.id;
        hit.controlNode = node.id;
        hit.controlParameter = parameterId;
        hit.controlOutput = true;
        return hit;
      }
    }

    for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
    {
      if (ParameterValueBounds(node.id, row).Contains(x, y))
        return {node.id, -1, row, false, false};
    }

    if (NameValueBounds(node.id).Contains(x, y))
    {
      Hit hit;
      hit.node = node.id;
      hit.name = true;
      return hit;
    }

    if (galah::IsExposedNodeType(node.typeId) || galah::IsFileExposedNodeType(node.typeId) ||
        galah::IsActionExposedNodeType(node.typeId))
    {
      const int exposureRows =
        galah::IsFileExposedNodeType(node.typeId)
          ? kFileExposureRowCount
          : (galah::IsActionExposedNodeType(node.typeId) ? kActionExposureRowCount
                                                         : kExposureRowCount);

      for (int row = 0; row < exposureRows; ++row)
      {
        if (ExposureValueBounds(node.id, row).Contains(x, y))
        {
          Hit hit;
          hit.node = node.id;
          hit.exposure = row;
          return hit;
        }
      }
    }

    if (TrashBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, true};

    if (PowerBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, false, true};

    if (InfoBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, false, false, true};

    if (galah::IsSubgraphNodeType(node.typeId) && ExplodeBounds(node.id).Contains(x, y))
    {
      Hit hit;
      hit.node = node.id;
      hit.explode = true;
      return hit;
    }

    if (node.typeId == "level_normalize" && CalibrateButtonBounds(node.id).Contains(x, y))
    {
      Hit hit;
      hit.node = node.id;
      hit.calibrate = true;
      return hit;
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeFileSlot>& slots = mCatalog.FileSlots(node);

      for (int slotIndex = 0; slotIndex < static_cast<int>(slots.size()); ++slotIndex)
      {
        if (SubgraphFileRowBounds(node.id, slotIndex).Contains(x, y))
        {
          Hit hit;
          hit.node = node.id;
          hit.file = true;
          hit.fileSlot = slots[static_cast<std::size_t>(slotIndex)].slot;
          hit.fileExtension = slots[static_cast<std::size_t>(slotIndex)].extension;
          return hit;
        }
      }
    }

    if (!info->fileStateKey.empty() && FileIconBounds(node.id).Contains(x, y))
      return {node.id, -1, -1, false, false, true};

    if (!info->defaultStateKey.empty() && DefaultFileIconBounds(node.id).Contains(x, y))
    {
      Hit hit;
      hit.node = node.id;
      hit.defaultFile = true;
      return hit;
    }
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

void GraphCanvasControl::SetSelection(std::uint64_t id)
{
  if (mDocument.Selected() == id)
    return;

  mDocument.Select(id);

  if (OnSelectionChanged)
    OnSelectionChanged(id);
}

void GraphCanvasControl::SetActiveNodes(std::vector<std::uint64_t> activeNodes)
{
  mActiveNodes = std::move(activeNodes);
  SetDirty(false);
}

namespace
{
bool HasNode(const std::vector<std::uint64_t>& nodes, std::uint64_t id)
{
  return std::find(nodes.begin(), nodes.end(), id) != nodes.end();
}
} // namespace

void GraphCanvasControl::Draw(IGraphics& g)
{
  RebuildFields();
  UpdateLiveValues();
  g.FillRect(mTheme.background, mRECT);

  const GraphDesc& graph = mDocument.Description();
  const float offsetX = mRECT.L - mPanX;
  const float offsetY = mRECT.T - mPanY;

  // Wires under the nodes, routed clear of node bodies.
  for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
  {
    const Wire& wire = graph.wires[static_cast<std::size_t>(index)];
    const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
    const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

    if (from == 0 || to == 0)
      continue;

    const bool hovered = mHoverWire == index;
    DrawWire(g, AudioEnd(from, wire.fromPort, true),
             AudioEnd(to, wire.toPort, false),
             hovered ? mTheme.text : mTheme.dimText, hovered ? 2.2f : 1.5f);
  }

  // Control wires: accent-coloured connections between parameter sockets.
  for (int index = 0; index < static_cast<int>(graph.controlWires.size()); ++index)
  {
    const ControlWire& wire = graph.controlWires[static_cast<std::size_t>(index)];
    const std::uint64_t fromId = mDocument.NodeIdAt(wire.fromNode);
    const std::uint64_t toId = mDocument.NodeIdAt(wire.toNode);
    const auto from = ParameterSocketCenter(fromId, wire.fromParameter, true);
    const auto to = ParameterSocketCenter(toId, wire.toParameter, false);

    if ((from.first == 0.f && from.second == 0.f) || (to.first == 0.f && to.second == 0.f))
      continue;

    const bool hovered = mHoverControlWire == index;
    DrawWire(g, ControlEnd(fromId, wire.fromParameter, true),
             ControlEnd(toId, wire.toParameter, false), mTheme.accent,
             hovered ? 2.2f : 1.5f);
  }

  // File wires: exposed file source to loader file slot.
  for (int index = 0; index < static_cast<int>(graph.fileWires.size()); ++index)
  {
    const FileWire& wire = graph.fileWires[static_cast<std::size_t>(index)];
    const std::uint64_t fromId = mDocument.NodeIdAt(wire.fromNode);
    const std::uint64_t toId = mDocument.NodeIdAt(wire.toNode);

    if (fromId == 0 || toId == 0)
      continue;

    const bool hovered = mHoverFileWire == index;
    DrawWire(g, FileEnd(fromId, true), FileEnd(toId, false, wire.toSlot), mTheme.accent,
             hovered ? 2.2f : 1.5f);
  }

  // Action wires: exposed action source to target action slot.
  for (int index = 0; index < static_cast<int>(graph.actionWires.size()); ++index)
  {
    const ActionWire& wire = graph.actionWires[static_cast<std::size_t>(index)];
    const std::uint64_t fromId = mDocument.NodeIdAt(wire.fromNode);
    const std::uint64_t toId = mDocument.NodeIdAt(wire.toNode);

    if (fromId == 0 || toId == 0)
      continue;

    const bool hovered = mHoverActionWire == index;
    DrawWire(g, ActionEnd(fromId, true), ActionEnd(toId, false, wire.toSlot), mTheme.accent,
             hovered ? 2.2f : 1.5f);
  }

  // The graph boundary as wires from the in/out nodes.
  if (!graph.inputs.empty())
  {
    const GraphEndpoint& endpoint = graph.inputs.front();
    const std::uint64_t to = mDocument.NodeIdAt(endpoint.node);

    if (to != 0)
      DrawWire(g, AudioEnd(GraphDocument::kGraphInputId, 0, true),
               AudioEnd(to, endpoint.port, false), mTheme.accent,
               mHoverBoundary == 1 ? 2.6f : 2.f);
  }

  if (!graph.outputs.empty())
  {
    const GraphEndpoint& endpoint = graph.outputs.front();
    const std::uint64_t from = mDocument.NodeIdAt(endpoint.node);

    if (from != 0)
      DrawWire(g, AudioEnd(from, endpoint.port, true),
               AudioEnd(GraphDocument::kGraphOutputId, 0, false), mTheme.accent,
               mHoverBoundary == 2 ? 2.6f : 2.f);
  }

  if (mDrag == Drag::Wire && mDragNode != 0)
    DrawWire(g, AudioEnd(mDragNode, mWireFromPort, true),
             WireEnd{mWireX, mWireY, 0.f, 0.f}, mTheme.text, 2.f);

  for (const NodeDesc& node : graph.nodes)
  {
    const NodeTypeInfo* info = mCatalog.Find(node.typeId);
    const IRECT bounds = NodeBounds(node.id).GetTranslated(offsetX, offsetY);
    const bool selected = mDocument.Selected() == node.id;
    const bool exposedValue =
      galah::IsExposedNodeType(node.typeId) || galah::IsFileExposedNodeType(node.typeId) ||
      galah::IsActionExposedNodeType(node.typeId);

    g.FillRoundRect(mTheme.panel, bounds, 5.f);

    const IRECT headerBounds = bounds.GetFromTop(kHeaderHeight);
    g.FillRoundRect(exposedValue ? mTheme.accent : mTheme.header, headerBounds, 5.f, 5.f, 0.f,
                    0.f);
    g.DrawRoundRect(selected ? mTheme.accent : mTheme.panelBorder, bounds, 5.f, nullptr,
                    selected ? 2.f : 1.f);

    // An exposed node gets an accented header with a pin; ordinary nodes stay
    // plain. A custom node name wins over the type title. Whenever the header
    // title differs from the type title, the type stays visible as a small dim
    // caption beneath it so a renamed node is never ambiguous.
    const std::string typeTitle = UpperCase(node.typeId);
    std::string title = typeTitle;

    if (exposedValue)
    {
      g.DrawText(IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(kRemixIconFont),
                 kIconRiPushpinFill, headerBounds.GetFromLeft(24.f));
    }

    if (!node.name.empty())
      title = node.name;

    const bool customTitle = title != typeTitle;
    title = DisplayNodeTitle(graph, node, title);

    if (customTitle)
    {
      const IRECT textBounds = headerBounds.GetPadded(-22.f, 2.f, -22.f, 2.f);
      const IRECT primaryBounds = textBounds.GetFromTop(textBounds.H() * 0.58f);
      const IRECT typeBounds = textBounds.GetReducedFromTop(textBounds.H() * 0.58f);
      const IText primaryText =
        IText(mTheme.textNormal, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);
      const IText typeText =
        IText(mTheme.textSmall * 0.85f, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
      g.DrawText(primaryText,
                 FitText(g, title.c_str(), primaryText, primaryBounds.W()).Get(),
                 primaryBounds);
      g.DrawText(typeText, FitText(g, typeTitle.c_str(), typeText, typeBounds.W()).Get(),
                 typeBounds);
    }
    else
    {
      const IText headerText =
        IText(mTheme.textNormal, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);
      g.DrawText(headerText,
                 FitText(g, title.c_str(), headerText,
                         headerBounds.GetPadded(-22.f, 0.f, -22.f, 0.f).W())
                   .Get(),
                 headerBounds.GetPadded(-22.f, 0.f, -22.f, 0.f));
    }

    if (info != nullptr)
    {
      IconButtonControl::DrawGlyph(
        g, InfoBounds(node.id).GetTranslated(offsetX, offsetY),
        IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont),
        kIconRiInformationLine, false, mTheme.text);

      if (galah::IsSubgraphNodeType(node.typeId))
      {
        IconButtonControl::DrawGlyph(
          g, ExplodeBounds(node.id).GetTranslated(offsetX, offsetY),
          IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont),
          kIconRiNodeTree, false, mTheme.text);
      }
    }

    if (info == nullptr)
      continue;

    const IText labelText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText valueText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);

    // Editable display-name row at the top of the body; empty means the header
    // falls back to the type title.
    {
      const IRECT rowBounds = NameRowBounds(node.id).GetTranslated(offsetX, offsetY);
      const IRECT valueBounds = NameValueBounds(node.id).GetTranslated(offsetX, offsetY);
      g.DrawText(labelText, "name",
                 rowBounds.GetReducedFromRight(valueBounds.W() + 6.f));
      g.FillRoundRect(mTheme.background, valueBounds, 3.f);

      if (!node.name.empty())
        g.DrawText(valueText,
                   FitText(g, node.name.c_str(), valueText, valueBounds.W() - 6.f).Get(),
                   valueBounds);
    }

    const NodePorts ports = mCatalog.Ports(node);
    const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(node);

    for (int row = 0; row < static_cast<int>(parameters.size()); ++row)
    {
      if (::galah::iplug::NodePickerField* picker = FindPickerField(node.id, row))
      {
        picker->Draw(g, ParameterRowBounds(node.id, row).GetTranslated(offsetX, offsetY));
      }
      else if (::galah::iplug::ParameterField* field = FindField(node.id, row))
      {
        field->Draw(g, ParameterRowBounds(node.id, row).GetTranslated(offsetX, offsetY));
      }

      // Control sockets sit on short stems outside the row edges so they
      // never crowd the parameter label or value field.
      const galah::ParameterDesc& desc = parameters[static_cast<std::size_t>(row)];
      const bool isOutput = galah::HasFlag(desc.flags, galah::ParameterFlags::Output);
      const std::string& parameterId = desc.id;
      const auto inSocket = ParameterSocketCenter(node.id, parameterId, false);
      const auto outSocket = ParameterSocketCenter(node.id, parameterId, true);
      const bool hasInput = IsSocketConnected(node.id, parameterId, false);
      const bool hasOutput = IsSocketConnected(node.id, parameterId, true);

      if (!isOutput)
      {
        const float sx = inSocket.first + offsetX;
        const float sy = inSocket.second + offsetY;
        g.DrawLine(mTheme.dimText, bounds.L, sy, sx, sy, nullptr, 2.f);
        g.FillCircle(hasInput ? mTheme.accent : mTheme.panel, sx, sy,
                     kControlSocketRadius);
        g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
      }

      const float ox = outSocket.first + offsetX;
      const float oy = outSocket.second + offsetY;
      g.DrawLine(mTheme.dimText, bounds.R, oy, ox, oy, nullptr, 2.f);
      g.FillCircle(hasOutput ? mTheme.accent : mTheme.panel, ox, oy,
                   kControlSocketRadius);
      g.DrawCircle(mTheme.dimText, ox, oy, kControlSocketRadius, nullptr, 1.f);
    }

    if (node.typeId == "level_normalize")
    {
      const IRECT button = CalibrateButtonBounds(node.id).GetTranslated(offsetX, offsetY);
      const bool busy = mCalibratingNode == node.id;
      g.FillRoundRect(busy ? mTheme.accent : mTheme.header, button, 4.f);
      g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(button), 4.f, nullptr, 1.f);
      const IText buttonText =
        IText(mTheme.textSmall, EAlign::Center, busy ? mTheme.background : mTheme.text)
          .WithFont(mTheme.fontBody);
      const std::string label = busy ? "CALIBRATING..." : "CALIBRATE";
      g.DrawText(buttonText,
                 FitText(g, label.c_str(), buttonText, button.W() - 8.f).Get(), button);
    }

    // Inline exposure configuration on explicit exposed nodes: field label on
    // the left, editable value box on the right.
    if (galah::IsExposedNodeType(node.typeId) || galah::IsFileExposedNodeType(node.typeId) ||
        galah::IsActionExposedNodeType(node.typeId))
    {
      const bool fileExposure = galah::IsFileExposedNodeType(node.typeId);
      const bool actionExposure = galah::IsActionExposedNodeType(node.typeId);
      const int exposureRows = fileExposure
                                 ? kFileExposureRowCount
                                 : (actionExposure ? kActionExposureRowCount
                                                   : kExposureRowCount);
      const char* const* labels =
        fileExposure
          ? kFileExposureRowLabels
          : (actionExposure ? kActionExposureRowLabels : kExposureRowLabels);

      for (int row = 0; row < exposureRows; ++row)
      {
        const IRECT rowBounds =
          ExposureRowBounds(node.id, row).GetTranslated(offsetX, offsetY);
        const IRECT valueBounds =
          ExposureValueBounds(node.id, row).GetTranslated(offsetX, offsetY);
        g.DrawText(labelText, labels[row],
                   rowBounds.GetReducedFromRight(valueBounds.W() + 6.f));
        g.FillRoundRect(mTheme.background, valueBounds, 3.f);
        const std::string value = ExposureFieldText(node, row);
        g.DrawText(valueText,
                   FitText(g, value.c_str(), valueText, valueBounds.W() - 6.f).Get(),
                   valueBounds);
      }
    }

    // File sockets: exposed_file sources on the right, loader slots on the left.
    if (galah::IsFileExposedNodeType(node.typeId) || info->fileSlot)
    {
      const bool isExposed = galah::IsFileExposedNodeType(node.typeId);
      const auto socket = FileSocketCenter(node.id, isExposed);
      bool connected = false;

      for (const FileWire& wire : graph.fileWires)
      {
        if (isExposed && wire.fromNode == mDocument.IndexOf(node.id))
          connected = true;
        else if (!isExposed && wire.toNode == mDocument.IndexOf(node.id))
          connected = true;
      }

      const float sx = socket.first + offsetX;
      const float sy = socket.second + offsetY;
      const float edgeX = isExposed ? bounds.R : bounds.L;
      g.DrawLine(mTheme.dimText, edgeX, sy, sx, sy, nullptr, 2.f);
      g.FillCircle(connected ? mTheme.accent : mTheme.panel, sx, sy, kControlSocketRadius);
      g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeFileSlot>& slots = mCatalog.FileSlots(node);

      for (const NodeFileSlot& slot : slots)
      {
        const auto socket = FileSocketCenter(node.id, false, slot.slot);
        bool connected = false;

        for (const FileWire& wire : graph.fileWires)
        {
          if (wire.toNode == mDocument.IndexOf(node.id) && wire.toSlot == slot.slot)
          {
            connected = true;
            break;
          }
        }

        const float sx = socket.first + offsetX;
        const float sy = socket.second + offsetY;
        g.DrawLine(mTheme.dimText, bounds.L, sy, sx, sy, nullptr, 2.f);
        g.FillCircle(connected ? mTheme.accent : mTheme.panel, sx, sy, kControlSocketRadius);
        g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
      }
    }

    // Action sockets: exposed_action sources on the right; level_normalize
    // calibrate/subgraph action slots on the left.
    if (galah::IsActionExposedNodeType(node.typeId))
    {
      const auto socket = ActionSocketCenter(node.id, true);
      bool connected = false;

      for (const ActionWire& wire : graph.actionWires)
      {
        if (wire.fromNode == mDocument.IndexOf(node.id))
          connected = true;
      }

      const float sx = socket.first + offsetX;
      const float sy = socket.second + offsetY;
      g.DrawLine(mTheme.dimText, bounds.R, sy, sx, sy, nullptr, 2.f);
      g.FillCircle(connected ? mTheme.accent : mTheme.panel, sx, sy, kControlSocketRadius);
      g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
    }

    if (node.typeId == "level_normalize")
    {
      const auto socket = ActionSocketCenter(node.id, false, "calibrate");
      bool connected = false;

      for (const ActionWire& wire : graph.actionWires)
      {
        if (wire.toNode == mDocument.IndexOf(node.id) && wire.toSlot == "calibrate")
          connected = true;
      }

      const float sx = socket.first + offsetX;
      const float sy = socket.second + offsetY;
      g.DrawLine(mTheme.dimText, bounds.L, sy, sx, sy, nullptr, 2.f);
      g.FillCircle(connected ? mTheme.accent : mTheme.panel, sx, sy, kControlSocketRadius);
      g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeActionSlot>& slots = mCatalog.ActionSlots(node);

      for (const NodeActionSlot& slot : slots)
      {
        const auto socket = ActionSocketCenter(node.id, false, slot.slot);
        bool connected = false;

        for (const ActionWire& wire : graph.actionWires)
        {
          if (wire.toNode == mDocument.IndexOf(node.id) && wire.toSlot == slot.slot)
          {
            connected = true;
            break;
          }
        }

        const float sx = socket.first + offsetX;
        const float sy = socket.second + offsetY;
        g.DrawLine(mTheme.dimText, bounds.L, sy, sx, sy, nullptr, 2.f);
        g.FillCircle(connected ? mTheme.accent : mTheme.panel, sx, sy, kControlSocketRadius);
        g.DrawCircle(mTheme.dimText, sx, sy, kControlSocketRadius, nullptr, 1.f);
      }
    }

    // A disabled node (manually, or behind an unselected structural switch)
    // runs as silence: dim the body, but keep its controls editable so it can
    // be set up before it is switched back on.
    const bool structurallyActive =
      mActiveNodes.empty() || HasNode(mActiveNodes, node.id);
    if (!node.enabled || !structurallyActive)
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
      const std::string name =
        galah::IsSubgraphNodeType(node.typeId)
          ? (node.subgraphPath.empty() ? std::string("(no subgraph)") : FileName(node.subgraphPath))
          : (fileIt != node.state.end() ? FileName(fileIt->second) : std::string("(no file)"));
      const IText nameText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
      g.DrawText(nameText, FitText(g, name.c_str(), nameText, fileRow.W() - 24.f).Get(),
                 fileRow.GetReducedFromLeft(24.f));
    }

    if (!info->defaultStateKey.empty())
    {
      // Bundled default row: the archive resource assigned at design time.
      const IRECT defaultRow =
        DefaultFileIconBounds(node.id).GetTranslated(offsetX, offsetY);
      g.DrawText(IText(mTheme.textNormal, EAlign::Center, mTheme.accent).WithFont(kRemixIconFont),
                 kIconRiFolderLine, defaultRow.GetFromLeft(20.f));

      const auto defaultIt = node.state.find(info->defaultStateKey);
      const std::string name =
        defaultIt != node.state.end() && !defaultIt->second.empty()
          ? "Default: " + FileName(defaultIt->second)
          : std::string("Default: (none)");
      const IText defaultText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
      g.DrawText(defaultText,
                 FitText(g, name.c_str(), defaultText, defaultRow.W() - 24.f).Get(),
                 defaultRow.GetReducedFromLeft(24.f));
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeFileSlot>& slots = mCatalog.FileSlots(node);

      for (int slotIndex = 0; slotIndex < static_cast<int>(slots.size()); ++slotIndex)
      {
        const NodeFileSlot& slot = slots[static_cast<std::size_t>(slotIndex)];
        const IRECT row =
          SubgraphFileRowBounds(node.id, slotIndex).GetTranslated(offsetX, offsetY);
        g.DrawText(
          IText(mTheme.textNormal, EAlign::Center, mTheme.accent).WithFont(kRemixIconFont),
          kIconRiFolderLine, row.GetFromLeft(20.f));
        const auto selected = node.state.find(slot.slot);
        const std::string name =
          selected != node.state.end() && !selected->second.empty()
            ? slot.label + ": " + FileName(selected->second)
            : slot.label + ": (no file)";
        const IText slotText =
          IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
        g.DrawText(slotText, FitText(g, name.c_str(), slotText, row.W() - 24.f).Get(),
                   row.GetReducedFromLeft(24.f));
      }
    }

    if (galah::IsSubgraphNodeType(node.typeId))
    {
      const std::vector<NodeActionSlot>& slots = mCatalog.ActionSlots(node);

      for (int slotIndex = 0; slotIndex < static_cast<int>(slots.size()); ++slotIndex)
      {
        const NodeActionSlot& slot = slots[static_cast<std::size_t>(slotIndex)];
        const IRECT row =
          SubgraphActionRowBounds(node.id, slotIndex).GetTranslated(offsetX, offsetY);
        g.DrawText(
          IText(mTheme.textNormal, EAlign::Center, mTheme.accent).WithFont(kRemixIconFont),
          kIconRiFlashlightLine, row.GetFromLeft(20.f));
        const IText slotText =
          IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
        g.DrawText(slotText, FitText(g, slot.label.c_str(), slotText, row.W() - 24.f).Get(),
                   row.GetReducedFromLeft(24.f));
      }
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

    // Audio ports sit on short stems outside the top/bottom edges, drawn last
    // so the footer never covers an output socket.
    for (int port = 0; port < ports.inputs; ++port)
    {
      const auto center = PortCenter(node.id, port, false);
      const float cx = center.first + offsetX;
      const float cy = center.second + offsetY;
      const bool modulation =
        port < static_cast<int>(ports.inputNames.size()) && ports.inputNames[port] == "Mod";
      const IColor portColor = modulation ? mTheme.accent : mTheme.dimText;
      g.DrawLine(portColor, cx, bounds.T, cx, cy, nullptr, 2.f);

      // Modulation inputs are a rounded square in the accent colour so they
      // read as a different kind of socket from audio inputs.
      if (modulation)
      {
        g.FillRoundRect(portColor,
                        IRECT(cx - kPortRadius, cy - kPortRadius, cx + kPortRadius,
                              cy + kPortRadius),
                        2.f);
      }
      else
      {
        g.FillCircle(portColor, cx, cy, kPortRadius);
      }

      if (port < static_cast<int>(ports.inputNames.size()) && !ports.inputNames[port].empty())
      {
        g.DrawText(IText(mTheme.textSmall * 0.8f, EAlign::Center, portColor)
                     .WithFont(mTheme.fontBody),
                   ports.inputNames[port].c_str(),
                   IRECT(cx - 30.f, cy - kPortRadius - 16.f, cx + 30.f,
                         cy - kPortRadius - 2.f));
      }
    }

    for (int port = 0; port < ports.outputs; ++port)
    {
      const auto center = PortCenter(node.id, port, true);
      const float cx = center.first + offsetX;
      const float cy = center.second + offsetY;
      g.DrawLine(mTheme.dimText, cx, bounds.B, cx, cy, nullptr, 2.f);
      g.FillCircle(mTheme.dimText, cx, cy, kPortRadius);

      if (port < static_cast<int>(ports.outputNames.size()) && !ports.outputNames[port].empty())
      {
        g.DrawText(IText(mTheme.textSmall * 0.8f, EAlign::Center, mTheme.dimText)
                     .WithFont(mTheme.fontBody),
                   ports.outputNames[port].c_str(),
                   IRECT(cx - 30.f, cy + kPortRadius + 2.f, cx + 30.f,
                         cy + kPortRadius + 16.f));
      }
    }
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

  const IRECT inputBounds = NodeBounds(GraphDocument::kGraphInputId).GetTranslated(offsetX, offsetY);
  const auto inPort = PortCenter(GraphDocument::kGraphInputId, 0, true);
  g.DrawLine(mTheme.accent, inputBounds.R, inPort.second + offsetY, inPort.first + offsetX,
             inPort.second + offsetY, nullptr, 2.f);
  g.FillCircle(mTheme.accent, inPort.first + offsetX, inPort.second + offsetY, kPortRadius);
  const IRECT outputBounds =
    NodeBounds(GraphDocument::kGraphOutputId).GetTranslated(offsetX, offsetY);
  const auto outPort = PortCenter(GraphDocument::kGraphOutputId, 0, false);
  g.DrawLine(mTheme.accent, outputBounds.L, outPort.second + offsetY, outPort.first + offsetX,
             outPort.second + offsetY, nullptr, 2.f);
  g.FillCircle(mTheme.accent, outPort.first + offsetX, outPort.second + offsetY, kPortRadius);

  if (mDrag == Drag::ControlWire && mControlFromNode != 0)
  {
    DrawWire(g, ControlEnd(mControlFromNode, mControlFromParameter, true),
             WireEnd{mControlX, mControlY, 0.f, 0.f}, mTheme.accent, 2.f);
  }

  if (mDrag == Drag::FileWire && mFileFromNode != 0)
  {
    DrawWire(g, FileEnd(mFileFromNode, true), WireEnd{mFileX, mFileY, 0.f, 0.f}, mTheme.accent,
             2.f);
  }

  if (mDrag == Drag::ActionWire && mActionFromNode != 0)
  {
    DrawWire(g, ActionEnd(mActionFromNode, true),
             WireEnd{mActionX, mActionY, 0.f, 0.f}, mTheme.accent, 2.f);
  }

  // The delete affordance appears only on the hovered wire at its actual
  // routed midpoint, keeping dense graphs readable.
  if (mHoverControlWire >= 0 &&
      mHoverControlWire < static_cast<int>(graph.controlWires.size()))
  {
    const ControlWire& wire = graph.controlWires[static_cast<std::size_t>(mHoverControlWire)];
    DrawWireDelete(g, ControlWireDeleteBounds(wire).GetTranslated(offsetX, offsetY), true);
  }

  if (mHoverFileWire >= 0 && mHoverFileWire < static_cast<int>(graph.fileWires.size()))
  {
    const FileWire& wire = graph.fileWires[static_cast<std::size_t>(mHoverFileWire)];
    DrawWireDelete(g, FileWireDeleteBounds(wire).GetTranslated(offsetX, offsetY), true);
  }

  if (mHoverActionWire >= 0 &&
      mHoverActionWire < static_cast<int>(graph.actionWires.size()))
  {
    const ActionWire& wire = graph.actionWires[static_cast<std::size_t>(mHoverActionWire)];
    DrawWireDelete(g, ActionWireDeleteBounds(wire).GetTranslated(offsetX, offsetY), true);
  }

  if (mHoverWire >= 0 && mHoverWire < static_cast<int>(graph.wires.size()))
  {
    DrawWireDelete(g, WireDeleteBounds(graph.wires[static_cast<std::size_t>(mHoverWire)])
                          .GetTranslated(offsetX, offsetY),
                   true);
  }

  if (mHoverBoundary == 1)
    DrawWireDelete(g, BoundaryDeleteBounds(false).GetTranslated(offsetX, offsetY), true);
  else if (mHoverBoundary == 2)
    DrawWireDelete(g, BoundaryDeleteBounds(true).GetTranslated(offsetX, offsetY), true);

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

  if (mod.R)
  {
    OpenContextMenu(x, y, hit);
    SetDirty(false);
    return;
  }

  if (hit.controlWire >= 0)
  {
    if (OnBeforeEdit)
      OnBeforeEdit("graph");

    if (mDocument.RemoveControlWire(hit.controlWire) && OnStructureChanged)
      OnStructureChanged();

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.fileWire >= 0)
  {
    if (OnBeforeEdit)
      OnBeforeEdit("graph");

    if (mDocument.RemoveFileWire(hit.fileWire) && OnStructureChanged)
      OnStructureChanged();

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.actionWire >= 0)
  {
    if (OnBeforeEdit)
      OnBeforeEdit("graph");

    if (mDocument.RemoveActionWire(hit.actionWire) && OnStructureChanged)
      OnStructureChanged();

    ClampPan();
    SetDirty(false);
    return;
  }

  if (hit.controlNode != 0 && hit.controlOutput)
  {
    mDrag = Drag::ControlWire;
    mControlFromNode = hit.controlNode;
    mControlFromParameter = hit.controlParameter;
    mControlX = worldX;
    mControlY = worldY;
    SetDirty(false);
    return;
  }

  if (hit.fileNode != 0 && hit.fileOutput)
  {
    mDrag = Drag::FileWire;
    mFileFromNode = hit.fileNode;
    mFileX = worldX;
    mFileY = worldY;
    SetDirty(false);
    return;
  }

  if (hit.actionNode != 0 && hit.actionOutput)
  {
    mDrag = Drag::ActionWire;
    mActionFromNode = hit.actionNode;
    mActionX = worldX;
    mActionY = worldY;
    SetDirty(false);
    return;
  }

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
    SetSelection(0);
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

  if (hit.explode)
  {
    if (OnExplodeSubgraph)
      OnExplodeSubgraph(hit.node);

    SetDirty(false);
    return;
  }

  if (hit.calibrate)
  {
    if (OnCalibrateNode)
      OnCalibrateNode(hit.node);

    SetDirty(false);
    return;
  }

  if (hit.file)
  {
    const NodeDesc* node = FindNode(hit.node);
    const NodeTypeInfo* info = node != nullptr ? mCatalog.Find(node->typeId) : nullptr;

    if (OnRequestFile)
    {
      if (!hit.fileSlot.empty())
        OnRequestFile(hit.node, hit.fileSlot, hit.fileExtension);
      else if (info != nullptr)
        OnRequestFile(hit.node, info->fileStateKey, info->fileExtension);
    }

    SetDirty(false);
    return;
  }

  if (hit.defaultFile)
  {
    const NodeDesc* node = FindNode(hit.node);
    const NodeTypeInfo* info = node != nullptr ? mCatalog.Find(node->typeId) : nullptr;
    IGraphics* ui = GetUI();

    if (info != nullptr && ui != nullptr && ListDefaultFiles)
    {
      mDefaultChoices = ListDefaultFiles(hit.node, info->fileExtension);
      mDefaultMenu = std::make_unique<IPopupMenu>();
      mDefaultMenu->AddItem(new IPopupMenu::Item("(none)", IPopupMenu::Item::kNoFlags, 0));

      for (int index = 0; index < static_cast<int>(mDefaultChoices.size()); ++index)
      {
        mDefaultMenu->AddItem(new IPopupMenu::Item(
          mDefaultChoices[static_cast<std::size_t>(index)].c_str(),
          IPopupMenu::Item::kNoFlags, index + 1));
      }

      mActiveDefaultNode = hit.node;
      const IRECT menuBounds =
        DefaultFileIconBounds(hit.node).GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);
      ui->CreatePopupMenu(*this, *mDefaultMenu, menuBounds, 0);
    }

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

  if (hit.name)
  {
    const NodeDesc* node = FindNode(hit.node);
    IGraphics* ui = GetUI();

    if (node != nullptr && ui != nullptr)
    {
      const IRECT valueBounds =
        NameValueBounds(hit.node).GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);
      const IText entryText = IText(mTheme.textSmall, EAlign::Center, mTheme.text)
                                .WithTEColors(mTheme.background, mTheme.text)
                                .WithFont(mTheme.fontBody);
      mActiveNameNode = hit.node;
      ui->CreateTextEntry(*this, entryText, valueBounds, node->name.c_str(), 0);
    }

    SetDirty(false);
    return;
  }

  if (hit.exposure >= 0)
  {
    const NodeDesc* node = FindNode(hit.node);

    if (node == nullptr || node->id != hit.node)
    {
      SetDirty(false);
      return;
    }

    const IRECT valueBounds = ExposureValueBounds(hit.node, hit.exposure)
                                .GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);
    IGraphics* ui = GetUI();

    if (ui == nullptr)
      return;

    mActiveExposureNode = hit.node;
    mActiveExposureField = hit.exposure;

    if (hit.exposure == 7)
    {
      mExposureMenu = std::make_unique<IPopupMenu>();
      mExposureMenu->AddItem(new IPopupMenu::Item("Number", IPopupMenu::Item::kNoFlags, 0));
      mExposureMenu->AddItem(new IPopupMenu::Item("Toggle", IPopupMenu::Item::kNoFlags, 1));
      mExposureMenu->AddItem(new IPopupMenu::Item("Choice", IPopupMenu::Item::kNoFlags, 2));
      ui->CreatePopupMenu(*this, *mExposureMenu, valueBounds, 0);
    }
    else
    {
      const IText entryText = IText(mTheme.textSmall, EAlign::Center, mTheme.text)
                                .WithTEColors(mTheme.background, mTheme.text)
                                .WithFont(mTheme.fontBody);
      const std::string text = ExposureFieldText(*node, hit.exposure);
      ui->CreateTextEntry(*this, entryText, valueBounds, text.c_str(), 0);
    }

    SetDirty(false);
    return;
  }

  if (hit.parameter >= 0)
  {
    const NodeDesc* node = FindNode(hit.node);
    const std::vector<galah::ParameterDesc>* parameters =
      node != nullptr && mCatalog.Find(node->typeId) != nullptr
        ? &mCatalog.Parameters(*node)
        : nullptr;
    const std::string parameterId =
      parameters != nullptr && hit.parameter < static_cast<int>(parameters->size())
        ? (*parameters)[static_cast<std::size_t>(hit.parameter)].id
        : std::string();

    if (IsParameterDriven(hit.node, parameterId))
    {
      // Driven by a control wire or written by its processor: the value is
      // live, so only selection is allowed (editing would be overwritten).
      SetSelection(hit.node);
      SetDirty(false);
      return;
    }

    const IRECT row = ParameterRowBounds(hit.node, hit.parameter)
                        .GetTranslated(mRECT.L - mPanX, mRECT.T - mPanY);

    if (::galah::iplug::NodePickerField* picker = FindPickerField(hit.node, hit.parameter))
    {
      mActivePickerField = picker;
      picker->OpenEditor(*this, row);
    }
    else if (::galah::iplug::ParameterField* field = FindField(hit.node, hit.parameter))
    {
      mActiveField = field;
      field->OpenEditor(*this, row);
    }

    SetDirty(false);
    return;
  }

  SetSelection(hit.node);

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
    mMoveRecorded = false;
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
    const GraphDocument::Position next{mDragOrigin.x + (worldX - mGrabX),
                                       mDragOrigin.y + (worldY - mGrabY)};
    const GraphDocument::Position current = mDocument.NodePosition(mDragNode);

    if (next.x != current.x || next.y != current.y)
    {
      const bool firstMove = !mMoveRecorded;

      if (firstMove)
      {
        if (OnBeforeEdit)
          OnBeforeEdit("move:" + std::to_string(mDragNode));

        mMoveRecorded = true;
      }

      mDocument.SetNodePosition(mDragNode, next);
      ClampPan();

      if (firstMove && OnNodeMoved)
        OnNodeMoved(mDragNode);

      SetDirty(false);
    }
  }
  else if (mDrag == Drag::Wire)
  {
    mWireX = worldX;
    mWireY = worldY;
    SetDirty(false);
  }
  else if (mDrag == Drag::ControlWire)
  {
    mControlX = worldX;
    mControlY = worldY;
    SetDirty(false);
  }
  else if (mDrag == Drag::FileWire)
  {
    mFileX = worldX;
    mFileY = worldY;
    SetDirty(false);
  }
  else if (mDrag == Drag::ActionWire)
  {
    mActionX = worldX;
    mActionY = worldY;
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
  else if (mDrag == Drag::ControlWire)
  {
    const Hit hit = HitTest(worldX, worldY);
    bool changed = false;

    if (hit.controlNode != 0 && !hit.controlOutput)
    {
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

      changed = mDocument.ConnectControl(mControlFromNode, mControlFromParameter,
                                          hit.controlNode, hit.controlParameter);
    }

    if (changed && OnStructureChanged)
      OnStructureChanged();

    mControlFromNode = 0;
    mControlFromParameter.clear();
  }
  else if (mDrag == Drag::FileWire)
  {
    const Hit hit = HitTest(worldX, worldY);
    bool changed = false;

    if (hit.fileNode != 0 && !hit.fileOutput)
    {
      const NodeDesc* target = FindNode(hit.fileNode);
      const NodeTypeInfo* info = target != nullptr ? mCatalog.Find(target->typeId) : nullptr;
      const std::string slot =
        !hit.fileSlot.empty() ? hit.fileSlot
                              : ((info != nullptr && info->fileSlot) ? std::string("file")
                                                                     : std::string());

      if (!slot.empty())
      {
        if (OnBeforeEdit)
          OnBeforeEdit("graph");

        changed = mDocument.ConnectFile(mFileFromNode, hit.fileNode, slot);
      }
    }

    if (changed && OnStructureChanged)
      OnStructureChanged();

    mFileFromNode = 0;
  }
  else if (mDrag == Drag::ActionWire)
  {
    const Hit hit = HitTest(worldX, worldY);
    bool changed = false;

    if (hit.actionNode != 0 && !hit.actionOutput && !hit.actionSlot.empty())
    {
      if (OnBeforeEdit)
        OnBeforeEdit("graph");

      changed = mDocument.ConnectAction(mActionFromNode, hit.actionNode, hit.actionSlot);
    }

    if (changed && OnStructureChanged)
      OnStructureChanged();

    mActionFromNode = 0;
  }

  mDrag = Drag::None;
  mDragNode = 0;
  mMoveRecorded = false;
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
  const GraphDesc& graph = mDocument.Description();
  constexpr float kHoverDistance = 14.f;

  int hoverWire = hit.wire;
  int hoverControlWire = hit.controlWire;
  int hoverBoundary = hit.boundary;
  int hoverFileWire = hit.fileWire;
  int hoverActionWire = hit.actionWire;

  if (hoverWire < 0 && hoverControlWire < 0 && hoverBoundary == 0 && hoverFileWire < 0 &&
      hoverActionWire < 0 && hit.node == 0)
  {
    float nearest = kHoverDistance;

    for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
    {
      const Wire& wire = graph.wires[static_cast<std::size_t>(index)];
      const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
      const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

      if (from == 0 || to == 0)
        continue;

      const WirePath path =
        RouteWire(AudioEnd(from, wire.fromPort, true), AudioEnd(to, wire.toPort, false));
      const float distance = WireDistance(path, worldX, worldY);

      if (distance < nearest)
      {
        nearest = distance;
        hoverWire = index;
        hoverControlWire = -1;
        hoverBoundary = 0;
        hoverFileWire = -1;
        hoverActionWire = -1;
      }
    }

    for (int index = 0; index < static_cast<int>(graph.controlWires.size()); ++index)
    {
      const ControlWire& wire = graph.controlWires[static_cast<std::size_t>(index)];
      const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
      const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);
      const auto fromPoint = ParameterSocketCenter(from, wire.fromParameter, true);
      const auto toPoint = ParameterSocketCenter(to, wire.toParameter, false);

      if ((fromPoint.first == 0.f && fromPoint.second == 0.f) ||
          (toPoint.first == 0.f && toPoint.second == 0.f))
        continue;

      const WirePath path = RouteWire(ControlEnd(from, wire.fromParameter, true),
                                      ControlEnd(to, wire.toParameter, false));
      const float distance = WireDistance(path, worldX, worldY);

      if (distance < nearest)
      {
        nearest = distance;
        hoverWire = -1;
        hoverControlWire = index;
        hoverBoundary = 0;
        hoverFileWire = -1;
        hoverActionWire = -1;
      }
    }

    for (int index = 0; index < static_cast<int>(graph.fileWires.size()); ++index)
    {
      const FileWire& wire = graph.fileWires[static_cast<std::size_t>(index)];
      const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
      const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

      if (from == 0 || to == 0)
        continue;

      const WirePath path = RouteWire(FileEnd(from, true), FileEnd(to, false, wire.toSlot));
      const float distance = WireDistance(path, worldX, worldY);

      if (distance < nearest)
      {
        nearest = distance;
        hoverWire = -1;
        hoverControlWire = -1;
        hoverBoundary = 0;
        hoverFileWire = index;
        hoverActionWire = -1;
      }
    }

    for (int index = 0; index < static_cast<int>(graph.actionWires.size()); ++index)
    {
      const ActionWire& wire = graph.actionWires[static_cast<std::size_t>(index)];
      const std::uint64_t from = mDocument.NodeIdAt(wire.fromNode);
      const std::uint64_t to = mDocument.NodeIdAt(wire.toNode);

      if (from == 0 || to == 0)
        continue;

      const WirePath path = RouteWire(ActionEnd(from, true), ActionEnd(to, false, wire.toSlot));
      const float distance = WireDistance(path, worldX, worldY);

      if (distance < nearest)
      {
        nearest = distance;
        hoverWire = -1;
        hoverControlWire = -1;
        hoverBoundary = 0;
        hoverFileWire = -1;
        hoverActionWire = index;
      }
    }

    for (int boundary = 1; boundary <= 2; ++boundary)
    {
      const bool output = boundary == 2;
      const IRECT button = BoundaryDeleteBounds(output);

      if (button.W() <= 0.f)
        continue;

      WirePath path;

      if (output)
      {
        const GraphEndpoint& endpoint = graph.outputs.front();
        const std::uint64_t from = mDocument.NodeIdAt(endpoint.node);
        path = RouteWire(AudioEnd(from, endpoint.port, true),
                         AudioEnd(GraphDocument::kGraphOutputId, 0, false));
      }
      else
      {
        const GraphEndpoint& endpoint = graph.inputs.front();
        const std::uint64_t to = mDocument.NodeIdAt(endpoint.node);
        path = RouteWire(AudioEnd(GraphDocument::kGraphInputId, 0, true),
                         AudioEnd(to, endpoint.port, false));
      }

      const float distance = WireDistance(path, worldX, worldY);

      if (distance < nearest)
      {
        nearest = distance;
        hoverWire = -1;
        hoverControlWire = -1;
        hoverBoundary = boundary;
        hoverFileWire = -1;
        hoverActionWire = -1;
      }
    }
  }

  if (hoverTrash != mHoverTrash || hoverWire != mHoverWire ||
      hoverBoundary != mHoverBoundary || hoverControlWire != mHoverControlWire ||
      hoverFileWire != mHoverFileWire || hoverActionWire != mHoverActionWire)
  {
    mHoverTrash = hoverTrash;
    mHoverWire = hoverWire;
    mHoverBoundary = hoverBoundary;
    mHoverControlWire = hoverControlWire;
    mHoverFileWire = hoverFileWire;
    mHoverActionWire = hoverActionWire;
    SetDirty(false);
  }
}

void GraphCanvasControl::OnMouseOut()
{
  ::iplug::igraphics::IControl::OnMouseOut();

  if (mHoverTrash != 0 || mHoverWire >= 0 || mHoverBoundary != 0 || mHoverControlWire >= 0 ||
      mHoverFileWire >= 0 || mHoverActionWire >= 0)
  {
    mHoverTrash = 0;
    mHoverWire = -1;
    mHoverBoundary = 0;
    mHoverControlWire = -1;
    mHoverFileWire = -1;
    mHoverActionWire = -1;
    SetDirty(false);
  }
}

void GraphCanvasControl::OnTextEntryCompletion(const char* str, int /*valIdx*/)
{
  if (mActiveNameNode != 0)
  {
    ApplyNodeName(str != nullptr ? str : "");
  }
  else if (mActiveExposureNode != 0 && mActiveExposureField >= 0)
  {
    ApplyExposureText(str != nullptr ? str : "");
    mActiveExposureNode = 0;
    mActiveExposureField = -1;
  }
  else if (mActiveField != nullptr)
  {
    mActiveField->CompleteText(str);
    mActiveField = nullptr;
  }

  SetDirty(false);
}

void GraphCanvasControl::OpenContextMenu(float x, float y, const Hit& hit)
{
  const NodeDesc* node = hit.node != 0 ? FindNode(hit.node) : nullptr;

  if (node == nullptr)
    return;

  if (galah::IsExposedNodeType(node->typeId))
  {
    OpenSyncExposedMenu(x, y, node->id);
    return;
  }

  std::string parameterId;

  if (hit.controlNode != 0 && !hit.controlParameter.empty())
  {
    parameterId = hit.controlParameter;
  }
  else if (hit.parameter >= 0)
  {
    const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(*node);

    if (hit.parameter < static_cast<int>(parameters.size()))
      parameterId = parameters[static_cast<std::size_t>(hit.parameter)].id;
  }

  if (!parameterId.empty())
    OpenExposeParameterMenu(x, y, node->id, parameterId);
}

void GraphCanvasControl::OpenExposeParameterMenu(float x, float y, std::uint64_t nodeId,
                                                 const std::string& parameterId)
{
  const NodeDesc* node = FindNode(nodeId);

  if (node == nullptr)
    return;

  const std::vector<galah::ParameterDesc>& parameters = mCatalog.Parameters(*node);
  const auto parameter = std::find_if(
    parameters.begin(), parameters.end(),
    [&parameterId](const galah::ParameterDesc& desc) { return desc.id == parameterId; });

  if (parameter == parameters.end())
    return;

  const bool outputParameter =
    galah::HasFlag(parameter->flags, galah::ParameterFlags::Output);
  const int nodeIndex = mDocument.IndexOf(nodeId);
  std::uint64_t existingExposed = 0;
  bool replacedSource = false;
  const galah::GraphDesc& graph = mDocument.Description();

  for (const galah::ControlWire& wire : graph.controlWires)
  {
    if (outputParameter)
    {
      if (wire.fromNode != nodeIndex || wire.fromParameter != parameterId ||
          wire.toParameter != "value")
        continue;

      const NodeDesc* destination = mDocument.Node(mDocument.NodeIdAt(wire.toNode));

      if (destination != nullptr && destination->typeId == "exposed_output" &&
          destination->id != nodeId)
      {
        existingExposed = destination->id;
        break;
      }
    }
    else if (wire.toNode == nodeIndex && wire.toParameter == parameterId)
    {
      const NodeDesc* source = mDocument.Node(mDocument.NodeIdAt(wire.fromNode));

      if (source != nullptr && wire.fromParameter == "value" &&
          source->typeId == "exposed_value" && source->id != nodeId)
      {
        existingExposed = source->id;
      }
      else
      {
        replacedSource = true;
      }

      break;
    }
  }

  IGraphics* ui = GetUI();

  if (ui == nullptr)
    return;

  std::string label;
  ContextAction action;

  if (existingExposed != 0)
  {
    label = outputParameter ? "Select exposed output" : "Select exposed parameter";
    action = ContextAction::SelectNode;
  }
  else
  {
    label = outputParameter ? "Expose as output"
                            : (replacedSource ? "Expose parameter (replace wire)"
                                              : "Expose parameter");
    action = ContextAction::ExposeParameter;
  }

  mContextMenu = std::make_unique<IPopupMenu>();
  mContextMenu->AddItem(new IPopupMenu::Item(label.c_str(), IPopupMenu::Item::kNoFlags, 1));
  mContextAction = action;
  mContextNode = action == ContextAction::SelectNode ? existingExposed : nodeId;
  mContextParameter = action == ContextAction::ExposeParameter ? parameterId : std::string();
  ui->CreatePopupMenu(*this, *mContextMenu, IRECT(x, y, x + 1.f, y + 1.f), 0);
}

void GraphCanvasControl::OpenSyncExposedMenu(float x, float y, std::uint64_t exposedId)
{
  const NodeDesc* node = FindNode(exposedId);

  if (node == nullptr || !galah::IsExposedNodeType(node->typeId))
    return;

  const int exposedIndex = mDocument.IndexOf(exposedId);
  bool wired = false;

  for (const galah::ControlWire& wire : mDocument.Description().controlWires)
  {
    if (node->typeId == "exposed_value")
    {
      if (wire.fromNode == exposedIndex && wire.fromParameter == "value" &&
          mDocument.NodeIdAt(wire.toNode) != 0)
      {
        wired = true;
        break;
      }
    }
    else if (wire.toNode == exposedIndex && wire.toParameter == "value" &&
             mDocument.NodeIdAt(wire.fromNode) != 0)
    {
      wired = true;
      break;
    }
  }

  if (!wired)
    return;

  IGraphics* ui = GetUI();

  if (ui == nullptr)
    return;

  mContextMenu = std::make_unique<IPopupMenu>();
  mContextMenu->AddItem(new IPopupMenu::Item("Sync from target parameter",
                                             IPopupMenu::Item::kNoFlags, 1));
  mContextAction = ContextAction::SyncExposedNode;
  mContextNode = exposedId;
  mContextParameter.clear();
  ui->CreatePopupMenu(*this, *mContextMenu, IRECT(x, y, x + 1.f, y + 1.f), 0);
}

void GraphCanvasControl::OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int /*valIdx*/)
{
  if (mContextAction != ContextAction::None)
  {
    const ContextAction action = mContextAction;
    const std::uint64_t node = mContextNode;
    const std::string parameter = mContextParameter;
    mContextAction = ContextAction::None;
    mContextNode = 0;
    mContextParameter.clear();
    mContextMenu.reset();
    const bool chosen =
      pSelectedMenu != nullptr && pSelectedMenu->GetChosenItem() != nullptr;

    if (chosen)
    {
      if (action == ContextAction::SelectNode)
        SetSelection(node);
      else if (action == ContextAction::ExposeParameter && OnExposeParameter)
        OnExposeParameter(node, parameter);
      else if (action == ContextAction::SyncExposedNode && OnSyncExposedNode)
        OnSyncExposedNode(node);
    }

    SetDirty(false);
    return;
  }

  if (mActiveDefaultNode != 0)
  {
    std::string chosen;

    if (pSelectedMenu != nullptr)
    {
      IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

      if (item != nullptr && item->GetTag() > 0)
      {
        const int index = item->GetTag() - 1;

        if (index >= 0 && index < static_cast<int>(mDefaultChoices.size()))
          chosen = mDefaultChoices[static_cast<std::size_t>(index)];
      }
    }

    const std::uint64_t node = mActiveDefaultNode;
    mActiveDefaultNode = 0;
    mDefaultChoices.clear();
    mDefaultMenu.reset();

    if (OnDefaultFileChosen)
      OnDefaultFileChosen(node, chosen);

    SetDirty(false);
    return;
  }

  if (mActiveExposureNode != 0 && mActiveExposureField == 8)
  {
    if (pSelectedMenu != nullptr)
    {
      IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

      if (item != nullptr)
        ApplyExposureKind(item->GetTag());
    }

    mActiveExposureNode = 0;
    mActiveExposureField = -1;
    mExposureMenu.reset();
  }
  else if (mActivePickerField != nullptr)
  {
    mActivePickerField->CompleteMenu(pSelectedMenu);
    mActivePickerField = nullptr;
  }
  else if (mActiveField != nullptr)
  {
    mActiveField->CompleteMenu(pSelectedMenu);
    mActiveField = nullptr;
  }

  SetDirty(false);
}
} // namespace galah::iplug
