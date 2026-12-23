#pragma once

#include <cstddef>
#include <string>

#include "galahiplug/Buttons.h"
#include "galahiplug/Modal.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Read-only information dialog on the shared modal stack: a title, a
 * multi-line body and one close button. Used to explain what a node type does
 * and which parameters it has; one instance can be reused.
 */
class InfoModal final : public ModalPopupControl
{
public:
  InfoModal(const ::iplug::igraphics::IRECT& bounds,
            const ::iplug::igraphics::IRECT& panelBounds, const Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    SetAttachFunc(
      [this](::iplug::igraphics::IContainerBase*, const ::iplug::igraphics::IRECT&)
      {
        const ::iplug::igraphics::IRECT buttonRow(mPanelBounds.L + 18.f,
                                                  mPanelBounds.B - 40.f,
                                                  mPanelBounds.R - 18.f,
                                                  mPanelBounds.B - 12.f);
        AddChildControl(new ActionButtonControl(
          buttonRow, [this](::iplug::igraphics::IControl*) { Hide(true); }, "CLOSE", mTheme,
          mTheme.panel,
          ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                    mTheme.text)
            .WithFont(mTheme.fontBody)));
      });
    SetEscapeAction([this]() { Hide(true); });
  }

  /** Replaces the title and the body (lines separated by '\n'). */
  void Show(const char* title, std::string body)
  {
    mTitle = title != nullptr ? title : "";
    mBody = std::move(body);
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawChrome(g);
    g.DrawText(::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontDisplay),
               mTitle.c_str(),
               ::iplug::igraphics::IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 18.f,
                                         mPanelBounds.R - 20.f, mPanelBounds.T + 46.f));

    const float lineHeight = mTheme.textSmall * 1.4f;
    ::iplug::igraphics::IRECT line(mPanelBounds.L + 20.f, mPanelBounds.T + 54.f,
                                   mPanelBounds.R - 20.f, mPanelBounds.T + 54.f + lineHeight);
    const ::iplug::igraphics::IText bodyText =
      ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near,
                                mTheme.dimText)
        .WithFont(mTheme.fontBody);
    std::size_t start = 0;

    while (start < mBody.size() && line.B <= mPanelBounds.B - 44.f)
    {
      const std::size_t end = mBody.find('\n', start);
      const std::string row =
        mBody.substr(start, end == std::string::npos ? std::string::npos : end - start);
      g.DrawText(bodyText, row.c_str(), line);
      line.Translate(0.f, lineHeight);

      if (end == std::string::npos)
        break;

      start = end + 1;
    }
  }

private:
  const Theme& mTheme;
  std::string mTitle;
  std::string mBody;
};
} // namespace galah::iplug
