#include "galahiplug/UiElementFactory.h"

#include <algorithm>
#include <utility>

#include "IControls.h"

#include "galahiplug/Buttons.h"
#include "galahiplug/ChoiceControls.h"
#include "galahiplug/DialKnobControl.h"
#include "galahiplug/FileSelectorControl.h"
#include "galahiplug/GainMeterControl.h"
#include "galahiplug/IconButtonControl.h"
#include "galahiplug/IconCatalog.h"
#include "galahiplug/Icons.h"
#include "galahiplug/PedalControls.h"
#include "galahiplug/ReadoutLabelControl.h"
#include "galahiplug/SliderControl.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/ToggleControls.h"
#include "galahiplug/TunerControl.h"

namespace galah::iplug
{
namespace
{
using namespace ::iplug::igraphics;

/** Draws one bitmap with the element's fit style. An optional canvas clip
 *  keeps an image that hangs over the canvas edge from drawing outside it. */
class UiImageControl final : public IControl
{
public:
  UiImageControl(const IRECT& bounds, const IBitmap& bitmap, int style,
                  std::optional<IRECT> clipBounds)
  : IControl(bounds)
  , mBitmap(bitmap)
  , mStyle(style)
  , mClipBounds(clipBounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    if (!mBitmap.IsValid() || mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    const auto clipToCanvas = [this, &g]()
    {
      if (mClipBounds)
        g.PathClipRegion(*mClipBounds);
    };

    // Styles 0/1 draw straight into the control; PushLayer resets the clip, so
    // the layer styles re-apply the canvas clip inside the layer and before
    // the cached layer is composited back.
    clipToCanvas();

    const float bitmapWidth = static_cast<float>(std::max(1, mBitmap.W()));
    const float bitmapHeight = static_cast<float>(std::max(1, mBitmap.H()));

    switch (mStyle)
    {
      // 0 = Fit: contain, preserving the aspect ratio (the default).
      case 0:
      {
        const float scale = std::min(mRECT.W() / bitmapWidth, mRECT.H() / bitmapHeight);
        g.DrawFittedBitmap(mBitmap,
                           mRECT.GetCentredInside(bitmapWidth * scale, bitmapHeight * scale));
        break;
      }
      // 1 = Stretch: fill the bounds, ignoring the aspect ratio.
      case 1:
        g.DrawFittedBitmap(mBitmap, mRECT);
        break;
      // 2 = Fill: cover the bounds, preserving the aspect ratio and cropping.
      case 2:
      {
        const float scale = std::max(mRECT.W() / bitmapWidth, mRECT.H() / bitmapHeight);
        const IRECT target(mRECT.MW() - bitmapWidth * scale * 0.5f,
                           mRECT.MH() - bitmapHeight * scale * 0.5f,
                           mRECT.MW() + bitmapWidth * scale * 0.5f,
                           mRECT.MH() + bitmapHeight * scale * 0.5f);
        InvalidateLayerIfClipChanged();
        if (!g.CheckLayer(mLayer))
        {
          g.StartLayer(this, mRECT);
          clipToCanvas();
          g.DrawFittedBitmap(mBitmap, target);
          mLayer = g.EndLayer();
        }
        clipToCanvas();
        g.DrawLayer(mLayer);
        break;
      }
      // 3 = Tile at the bitmap's own size.
      case 3:
      {
        InvalidateLayerIfClipChanged();
        if (!g.CheckLayer(mLayer))
        {
          g.StartLayer(this, mRECT);
          clipToCanvas();
          for (float y = mRECT.T; y < mRECT.B; y += bitmapHeight)
          {
            for (float x = mRECT.L; x < mRECT.R; x += bitmapWidth)
              g.DrawFittedBitmap(mBitmap, IRECT(x, y, x + bitmapWidth, y + bitmapHeight));
          }
          mLayer = g.EndLayer();
        }
        clipToCanvas();
        g.DrawLayer(mLayer);
        break;
      }
      default: break;
    }
  }

private:
  void InvalidateLayerIfClipChanged()
  {
    if (mClipBounds && (!mLayer || mLayerClip != *mClipBounds))
      mLayer = nullptr;

    if (mClipBounds)
      mLayerClip = *mClipBounds;
  }

  IBitmap mBitmap;
  int mStyle = 0;
  std::optional<IRECT> mClipBounds;
  IRECT mLayerClip;
  ILayerPtr mLayer;
};

/** Disabled stand-in for a live-view control whose binding or asset is
 *  missing, so the designer can still see where the element sits. */
class UiPlaceholderControl final : public IControl
{
public:
  UiPlaceholderControl(const IRECT& bounds, const Theme& theme, const UiElement& element,
                       std::string message)
  : IControl(bounds)
  , mTheme(theme)
  , mLabel(element.text.empty() ? element.id : element.text)
  , mMessage(std::move(message))
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    if (mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    g.FillRoundRect(mTheme.panel.WithOpacity(0.35f), mRECT, 4.f);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 4.f, nullptr, 1.f);
    const IRECT inner = mRECT.GetPadded(-4.f, -2.f, -4.f, -2.f);
    const IText labelText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText messageText =
      IText(std::max(8.f, mTheme.textSmall * 0.85f), EAlign::Center, mTheme.dimText)
        .WithFont(mTheme.fontBody);

    if (mMessage.empty())
    {
      g.DrawText(labelText, FitText(g, mLabel.c_str(), labelText, inner.W()).Get(), inner);
      return;
    }

    const IRECT first(inner.L, inner.T, inner.R, inner.MH());
    const IRECT second(inner.L, inner.MH(), inner.R, inner.B);
    g.DrawText(labelText, FitText(g, mLabel.c_str(), labelText, first.W()).Get(), first);
    g.DrawText(messageText, FitText(g, mMessage.c_str(), messageText, second.W()).Get(), second);
  }

private:
  const Theme& mTheme;
  std::string mLabel;
  std::string mMessage;
};

/** Filled or recessed panel background. */
class UiPanelControl final : public IControl
{
public:
  UiPanelControl(const IRECT& bounds, const Theme& theme, bool recessed)
  : IControl(bounds)
  , mColor(recessed ? theme.background : theme.panel)
  , mBorder(theme.panelBorder)
  , mRecessed(recessed)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mColor, mRECT, 4.f, &mBlend);

    if (!mRecessed)
      g.DrawRoundRect(mBorder, mRECT, 4.f, &mBlend, 1.f);
  }

private:
  IColor mColor;
  IColor mBorder;
  bool mRecessed = false;
};
} // namespace

bool UiElementActive(const UiElement& element, const UiBinding& binding)
{
  if (element.type == UiElementType::FileSelector)
  {
    if (element.parameter.empty())
      return false;

    const bool exists = !binding.fileBound || binding.fileBound(element.parameter);
    return exists && (!binding.fileActive || binding.fileActive(element.parameter));
  }

  if (!binding.parameterActive)
    return true;

  bool hasBound = false;

  if (!element.parameter.empty())
  {
    hasBound = true;

    const bool exists = !binding.parameterBound || binding.parameterBound(element.parameter);

    if (exists && (!binding.parameterActive || binding.parameterActive(element.parameter)))
      return true;
  }

  if (!element.parameterRight.empty())
  {
    hasBound = true;

    const bool exists =
      !binding.parameterBound || binding.parameterBound(element.parameterRight);

    if (exists && (!binding.parameterActive || binding.parameterActive(element.parameterRight)))
      return true;
  }

  // Unbound elements (labels, panels, action buttons) never disable.
  return !hasBound;
}

void UpdateUiElementDisabled(const std::vector<AttachedUiElement>& attached,
                               const UiBinding& binding)
{
  for (const AttachedUiElement& entry : attached)
  {
    if (entry.control == nullptr || entry.element == nullptr)
      continue;

    entry.control->SetDisabled(!UiElementActive(*entry.element, binding));
    entry.control->SetDirty(false);
  }
}

std::vector<AttachedUiElement> AttachUiElements(
  IGraphics& graphics, const UiSpec& spec, const Theme& theme, const UiBinding& binding,
  const std::function<IRECT(const UiElement&)>& mapBounds, float scale)
{
  std::vector<AttachedUiElement> attached;
  const auto attach = [&graphics, &attached, &binding](const UiElement& element, IControl* control)
  {
    if (control == nullptr)
      return;

    graphics.AttachControl(control);
    control->SetDisabled(!UiElementActive(element, binding));
    attached.push_back({&element, control});
  };

  const auto parameter = [&binding](const std::string& id)
  { return binding.parameterIndex ? binding.parameterIndex(id) : -1; };

  const auto labels = [&binding](const UiElement& element)
  {
    return binding.labels ? binding.labels(element) : std::vector<std::string>{};
  };

  const auto size = [scale](float value) { return value * scale; };
  const auto iconGlyph = [](const std::string& id)
  {
    const UiIconInfo* icon = FindUiIcon(id.empty() ? kDefaultToggleIcon : id.c_str());
    return icon != nullptr ? icon->glyph : kIconFauPowerswitch;
  };
  const auto iconFont = [](const std::string& id)
  {
    const UiIconInfo* icon = FindUiIcon(id.empty() ? kDefaultToggleIcon : id.c_str());
    return icon != nullptr ? icon->font : kFontaudioFont;
  };

  for (const UiElement& element : spec.elements)
  {
    const IRECT bounds = mapBounds(element);
    const auto addPlaceholder = [&](const std::string& message)
    {
      auto* control = new UiPlaceholderControl(bounds, theme, element, message);
      attach(element, control);
      control->SetDisabled(true);
    };
    const auto missingParameter = [&](const std::string& id)
    {
      return id.empty() ? std::string("No parameter") : "Missing: " + id;
    };
    const auto bound = [&parameter, &binding](const std::string& id)
    {
      if (id.empty())
        return false;

      if (binding.parameterBound)
        return binding.parameterBound(id);

      return parameter(id) >= 0;
    };

    switch (element.type)
    {
      case UiElementType::Knob:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
          attach(element,
                 new DialKnobControl(bounds, index, theme, element.text.c_str(),
                                     ::iplug::igraphics::DEFAULT_STYLE, false, false,
                                     ::iplug::igraphics::EDirection::Vertical, element.style,
                                     element.centerFill));
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::Slider:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
          attach(element,
                 new SliderControl(bounds, index, element.text.c_str(), theme, element.style));
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::Toggle:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
        {
          attach(element, new ToggleControl(
                            bounds, index, theme, element.style, element.text.c_str(),
                            iconGlyph(element.offIcon), iconGlyph(element.onIcon),
                            iconFont(element.offIcon)));
        }
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::IconToggle:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
        {
          attach(element, new IconToggleControl(
                            bounds, index, theme, iconGlyph(element.offIcon),
                            iconGlyph(element.onIcon), element.text.c_str(),
                            iconFont(element.offIcon)));
        }
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::Tab:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
          attach(element, new ChoiceStripControl(
                            bounds, index,
                            IText(size(theme.textSmall), EAlign::Center, theme.text)
                              .WithFont(theme.fontBody),
                            theme, labels(element)));
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::Meter:
      {
        if (!bound(element.parameter) && !bound(element.parameterRight))
        {
          const std::string& id =
            !element.parameter.empty() ? element.parameter : element.parameterRight;
          addPlaceholder(missingParameter(id));
          break;
        }

        const IVStyle style =
          DEFAULT_STYLE.WithShowValue(false).WithLabelText(
            IText(size(theme.textSmall), EAlign::Center, theme.dimText).WithFont(theme.fontBody));
        const ResolvedUiMeterSettings meterSettings = ResolveUiMeterSettings(spec, element);
        attach(element, new GainMeterControl(bounds, element.text.c_str(), style, theme,
                                             MeterScaleSide::Left,
                                             static_cast<float>(meterSettings.lowDb),
                                             static_cast<float>(meterSettings.highDb),
                                             static_cast<float>(meterSettings.idealLowDb),
                                             static_cast<float>(meterSettings.idealHighDb),
                                             element.style));
        break;
      }
      case UiElementType::Tuner:
      {
        if (!bound(element.parameter))
        {
          addPlaceholder(missingParameter(element.parameter));
          break;
        }

        attach(element, new TunerControl(bounds, theme, element.text.c_str()));
        break;
      }
      case UiElementType::Label:
      {
        if (element.style == 7)
        {
          attach(element, new ReadoutLabelControl(bounds, element.text.c_str(), theme));
          break;
        }

        IText text;
        EAlign align = EAlign::Center;

        if (element.style == 3 || element.style == 5)
          align = EAlign::Near;
        else if (element.style == 4 || element.style == 6)
          align = EAlign::Far;

        if (element.style == 1)
          text = IText(size(theme.textTitle), EAlign::Center, theme.text)
                   .WithFont(theme.fontDisplay);
        else if (element.style == 2 || element.style == 5 || element.style == 6)
          text = IText(size(theme.textSmall), align, theme.dimText).WithFont(theme.fontBody);
        else
          text = IText(size(theme.textNormal), align, theme.text).WithFont(theme.fontBody);

        attach(element, new ITextControl(bounds, element.text.c_str(), text));
        break;
      }
      case UiElementType::Panel:
        attach(element, new UiPanelControl(bounds, theme, element.style == 1));
        break;
      case UiElementType::Button:
      {
        const IText text = IText(size(theme.textSmall), EAlign::Center, theme.text)
                              .WithFont(theme.fontBody);

        if (!element.action.empty())
        {
          const std::string action = element.action;
          std::function<void(const std::string&)> callback = binding.action;
          attach(element,
                 new ActionButtonControl(
                   bounds,
                   [action, callback](IControl*)
                   {
                     if (callback)
                       callback(action);
                   },
                   element.text.c_str(), theme, theme.header, text));
        }
        else
        {
          addPlaceholder("No action");
        }
        break;
      }
      case UiElementType::IconButton:
      {
        if (!element.action.empty())
        {
          const std::string action = element.action;
          std::function<void(const std::string&)> callback = binding.action;
          const std::string iconId = element.icon.empty() ? kDefaultToggleIcon : element.icon;
          const UiIconInfo* icon = FindUiIcon(iconId.c_str());
          const IText text =
            IText(size(theme.textLarge), EAlign::Center, theme.text)
              .WithFont(icon != nullptr ? icon->font : kFontaudioFont);
          attach(element,
                 new IconButtonControl(
                   bounds,
                   [action, callback](IControl*)
                   {
                     if (callback)
                       callback(action);
                   },
                   icon != nullptr ? icon->glyph : kIconFauPowerswitch, text,
                   theme.accent));
        }
        else
        {
          addPlaceholder("No action");
        }
        break;
      }
      case UiElementType::Footswitch:
      {
        if (element.style == 1)
        {
          if (element.action.empty())
          {
            addPlaceholder("No action");
            break;
          }

          const std::string action = element.action;
          std::function<void(const std::string&)> callback = binding.action;
          attach(element, new FootswitchControl(
                            bounds,
                            [action, callback]()
                            {
                              if (callback)
                                callback(action);
                            },
                            theme, element.design, element.text.c_str(), element.led));
        }
        else
        {
          const int index = parameter(element.parameter);

          if (index >= 0)
            attach(element, new FootswitchControl(bounds, index, theme, element.design,
                                                  element.text.c_str(), element.led));
          else
            addPlaceholder(missingParameter(element.parameter));
        }
        break;
      }
      case UiElementType::Led:
      {
        const int index = parameter(element.parameter);

        if (index >= 0)
          attach(element, new LedControl(bounds, index, theme, /*invert*/ element.style == 1));
        else
          addPlaceholder(missingParameter(element.parameter));
        break;
      }
      case UiElementType::Image:
      {
        const IBitmap bitmap = binding.bitmap ? binding.bitmap(element.asset) : IBitmap();

        if (bitmap.IsValid())
          attach(element, new UiImageControl(bounds, bitmap, element.style, binding.clipBounds));
        else
          addPlaceholder(element.asset.empty() ? std::string("No asset")
                                               : "Missing asset: " + element.asset);
        break;
      }
      case UiElementType::FileSelector:
      {
        const bool exists = !element.parameter.empty() &&
                            (!binding.fileBound || binding.fileBound(element.parameter));

        if (exists)
        {
          const std::string path =
            binding.filePath ? binding.filePath(element.parameter) : std::string();
          const std::string id = element.parameter;
          std::function<void(const std::string&)> choose = binding.chooseFile;
          const IText textStyle = IText(size(theme.textSmall), EAlign::Center, theme.text)
                                    .WithFont(theme.fontBody);
          const std::string browseLabel =
            element.text.empty() ? "Browse..." : element.text;
          attach(element,
                 new FileSelectorControl(
                   bounds, theme, textStyle, browseLabel,
                   [id, choose]()
                   {
                     if (choose)
                       choose(id);
                   },
                   path));
        }
        else
        {
          addPlaceholder(missingParameter(element.parameter));
        }
        break;
      }
      default:
        break;
    }
  }

  return attached;
}
} // namespace galah::iplug
