#pragma once

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace galah
{
/** Bit flags describing how a parameter behaves. */
enum class ParameterFlags : unsigned
{
  None = 0,
  /** Integer-valued (modes, counts): do not interpolate. */
  Stepped = 1u << 0,
  /** On/off value, 0 or 1. */
  Boolean = 1u << 1,
  /** Not shown in generic UIs (still exposed to the host). */
  Hidden = 1u << 2,
  /** A change needs a new Prepare(): latency or allocation depends on it. */
  RequiresPrepare = 1u << 3,
  /**
   * Written by the processor (a meter's level) and read by the UI. It is not an
   * automation input, so a product never registers it as a host parameter; the
   * processor receives write access through SetOutputParameterValues().
   */
  Output = 1u << 4,
};

inline constexpr ParameterFlags operator|(ParameterFlags left, ParameterFlags right)
{
  return static_cast<ParameterFlags>(static_cast<unsigned>(left) | static_cast<unsigned>(right));
}

inline constexpr ParameterFlags operator&(ParameterFlags left, ParameterFlags right)
{
  return static_cast<ParameterFlags>(static_cast<unsigned>(left) & static_cast<unsigned>(right));
}

inline constexpr ParameterFlags operator~(ParameterFlags value)
{
  return static_cast<ParameterFlags>(~static_cast<unsigned>(value));
}

inline constexpr bool HasFlag(ParameterFlags value, ParameterFlags flag)
{
  return (value & flag) != ParameterFlags::None;
}

/** Declaration of one parameter of a processor type. */
struct ParameterDesc
{
  /** Stable id, unique within the processor type; append-only. */
  std::string id;
  /** Display name for UIs. */
  std::string name;
  /** The type's honest domain. Unbounded unless the type knows better. */
  double minValue = -std::numeric_limits<double>::infinity();
  double maxValue = std::numeric_limits<double>::infinity();
  double defaultValue = 0.0;
  /** Display unit ("Hz", "dB", ...), empty when there is none. */
  std::string unit;
  ParameterFlags flags = ParameterFlags::None;
  /** Optional display names for stepped values, indexed by value - minValue. */
  std::vector<std::string> valueLabels;
  /** Multiplier applied when the value is displayed (e.g. 100 for percent). */
  double displayScale = 1.0;
  /**
   * Optional sibling parameter id that sets how many stepped values are valid
   * (a switch's `select` follows its `outputs`). Editors narrow the domain for
   * display; the processor still clamps at runtime.
   */
  std::string countParameter;
  /** One-line plain-language explanation for info panels; may be empty. */
  std::string description;
};

/**
 * Narrow a stepped parameter that follows a sibling count (a switch's `select`
 * follows its `outputs`) to the valid part of its declared range. The count is
 * clamped to the labelled values; parameters without a count or labels are
 * returned unchanged.
 */
inline ParameterDesc NarrowParameterDesc(const ParameterDesc& desc, int count)
{
  if (desc.countParameter.empty() || desc.valueLabels.empty())
    return desc;

  ParameterDesc narrowed = desc;
  const int validLabels = std::clamp(count, 1, static_cast<int>(desc.valueLabels.size()));
  narrowed.valueLabels.resize(static_cast<std::size_t>(validLabels));

  if (std::isfinite(desc.minValue))
  {
    const double last = desc.minValue + static_cast<double>(validLabels - 1);

    if (!std::isfinite(narrowed.maxValue) || last < narrowed.maxValue)
      narrowed.maxValue = last;
  }

  return narrowed;
}

/**
 * Formats a numeric parameter value the same way in canvas fields, the
 * preview and host readouts: the stored value first, then the scaled value
 * with its unit when a display scale applies ("0.5 (50%)"), or the value with
 * its unit when it does not ("440 Hz"). A unit without a scale stays plain.
 */
inline std::string FormatParameterValue(double value, const std::string& unit,
                                        double displayScale)
{
  char text[96] = {};

  if (std::isfinite(displayScale) && displayScale > 0.0 && displayScale != 1.0)
  {
    std::snprintf(text, sizeof(text), "%.6g (%.6g%s)", value, value * displayScale,
                  unit.c_str());
  }
  else if (!unit.empty())
  {
    std::snprintf(text, sizeof(text), "%.6g %s", value, unit.c_str());
  }
  else
  {
    std::snprintf(text, sizeof(text), "%.6g", value);
  }

  return text;
}

/**
 * Constrain a value to a parameter's declared domain: Boolean snaps to 0/1,
 * Stepped rounds, and every value clamps to min/max. Non-finite input falls
 * back to the default (or 0 when that is non-finite too).
 */
inline double SnapToDomain(const ParameterDesc& desc, double value)
{
  if (!std::isfinite(value))
    value = desc.defaultValue;

  if (!std::isfinite(value))
    value = 0.0;

  if (HasFlag(desc.flags, ParameterFlags::Boolean))
    value = value >= 0.5 ? 1.0 : 0.0;
  else if (HasFlag(desc.flags, ParameterFlags::Stepped))
    value = std::round(value);

  if (!(desc.minValue <= desc.maxValue))
    return value;

  return std::clamp(value, desc.minValue, desc.maxValue);
}

/** One parameter in a graph's flattened namespace. */
struct ParameterInfo
{
  /** Path-based id: "n<nodeId>/<ParameterDesc::id>". */
  std::string path;
  ParameterDesc desc;
  /** Node that owns it, and its position in the node's parameter list. */
  int node = -1;
  int parameter = 0;
  /** Index into the flattened namespace (equals its position there). */
  int index = -1;
  /**
   * False when the owning node is disabled: the entry stays in the namespace
   * so indices are stable across a bypass, but its control is inactive.
   * Nested composites expose inner entries without this hint (a
   * ParameterDesc carries no active state).
   */
  bool active = true;
};

/**
 * Graph-owned parameter values: one atomic per parameter instance, indexed by
 * the flattened namespace. The UI thread writes, the audio thread reads, and
 * nothing allocates after Resize().
 */
class ParameterStore
{
public:
  ParameterStore() = default;
  ParameterStore(const ParameterStore&) = delete;
  ParameterStore& operator=(const ParameterStore&) = delete;

  /** Off the audio thread. Clears every value. */
  void Resize(int size)
  {
    mValues = size > 0 ? std::make_unique<std::atomic<double>[]>(static_cast<std::size_t>(size))
                       : nullptr;
    mSize = size;

    for (int index = 0; index < mSize; ++index)
      mValues[static_cast<std::size_t>(index)].store(0.0, std::memory_order_relaxed);
  }

  int Size() const { return mSize; }

  double Get(int index) const
  {
    assert(index >= 0 && index < mSize);
    return mValues[static_cast<std::size_t>(index)].load(std::memory_order_relaxed);
  }

  void Set(int index, double value)
  {
    assert(index >= 0 && index < mSize);
    mValues[static_cast<std::size_t>(index)].store(value, std::memory_order_relaxed);
  }

  /** Start of one node's contiguous range, for ProcessContext. */
  const std::atomic<double>* Data(int offset) const
  {
    return mValues ? mValues.get() + offset : nullptr;
  }

  /** Writable start of one node's range, for parameters flagged Output. */
  std::atomic<double>* Data(int offset)
  {
    return mValues ? mValues.get() + offset : nullptr;
  }

private:
  std::unique_ptr<std::atomic<double>[]> mValues;
  int mSize = 0;
};
} // namespace galah
