#pragma once

#include <cstddef>
#include <string>
#include <vector>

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
    std::vector<std::string> lines;
    std::size_t start = 0;

    while (start < mBody.size())
    {
      const std::size_t end = mBody.find('\n', start);
      const std::string source =
        mBody.substr(start, end == std::string::npos ? std::string::npos : end - start);
      WrapLine(g, bodyText, source, line.W(), lines);

      if (end == std::string::npos)
        break;

      start = end + 1;
    }

    for (const std::string& row : lines)
    {
      if (line.B > mPanelBounds.B - 44.f)
        break;

      g.DrawText(bodyText, row.c_str(), line);
      line.Translate(0.f, lineHeight);
    }
  }

private:
  /** Greedy word wrap of one source line into lines that fit width. */
  static void WrapLine(::iplug::igraphics::IGraphics& g,
                       const ::iplug::igraphics::IText& text, const std::string& source,
                       float width, std::vector<std::string>& lines)
  {
    if (source.empty())
    {
      lines.push_back("");
      return;
    }

    // Keep a line's leading indent on its first wrapped row.
    std::size_t indent = 0;

    while (indent < source.size() && source[indent] == ' ')
      ++indent;

    std::string current;
    std::size_t start = 0;

    while (start < source.size())
    {
      const std::size_t space = source.find(' ', start);
      const std::string word =
        source.substr(start, space == std::string::npos ? std::string::npos : space - start);
      const std::string candidate = current.empty() ? word : current + " " + word;
      ::iplug::igraphics::IRECT measured;
      g.MeasureText(text, candidate.c_str(), measured);

      if (measured.W() > width && !current.empty())
      {
        lines.push_back(current);
        current = word;
      }
      else
      {
        current = candidate;
      }

      if (space == std::string::npos)
        break;

      start = space + 1;
    }

    if (!current.empty())
      lines.push_back(current);
  }

  const Theme& mTheme;
  std::string mTitle;
  std::string mBody;
};
} // namespace galah::iplug
