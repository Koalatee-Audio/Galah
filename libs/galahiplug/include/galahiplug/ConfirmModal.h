#pragma once

#include <functional>
#include <utility>

#include "galahiplug/Buttons.h"
#include "galahiplug/Modal.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Reusable confirmation dialog on the shared modal stack: a title, a body line
 * and a danger-styled confirm plus a cancel button. One instance can be
 * reused - Show() swaps the text and the callback.
 */
class ConfirmModal final : public ModalPopupControl
{
public:
  /** Which theme role colors the confirm button. */
  enum class Kind
  {
    Danger, // destructive: delete, discard
    Primary // neutral: apply, continue
  };

  ConfirmModal(const ::iplug::igraphics::IRECT& bounds,
               const ::iplug::igraphics::IRECT& panelBounds, const Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    SetAttachFunc(
      [this](::iplug::igraphics::IContainerBase*, const ::iplug::igraphics::IRECT&)
      {
        const ::iplug::igraphics::IText textStyle =
          ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                   mTheme.text)
            .WithFont(mTheme.fontBody);
        const ::iplug::igraphics::IRECT buttonRow(mPanelBounds.L + 18.f,
                                                  mPanelBounds.B - 40.f,
                                                  mPanelBounds.R - 18.f,
                                                  mPanelBounds.B - 12.f);
        const float width = 0.5f * (buttonRow.W() - 8.f);

        mConfirmButton = new ActionButtonControl(
          ::iplug::igraphics::IRECT(buttonRow.L, buttonRow.T, buttonRow.L + width, buttonRow.B),
          [this](::iplug::igraphics::IControl*)
          {
            if (mOnConfirm)
              mOnConfirm();

            Hide(true);
          },
          "OK", mTheme, mTheme.danger, textStyle);
        AddChildControl(mConfirmButton);
        AddChildControl(new ActionButtonControl(
          ::iplug::igraphics::IRECT(buttonRow.R - width, buttonRow.T, buttonRow.R, buttonRow.B),
          [this](::iplug::igraphics::IControl*) { Hide(true); }, "CANCEL", mTheme, mTheme.panel,
          textStyle));
      });
    SetEscapeAction([this]() { Hide(true); });
  }

  /** Sets the dialog text and what the confirm button runs. */
  void Show(const char* title, const char* body, const char* confirmLabel,
            std::function<void()> onConfirm, Kind kind = Kind::Danger)
  {
    mTitle.Set(title);
    mBody.Set(body);
    mOnConfirm = std::move(onConfirm);

    if (mConfirmButton != nullptr)
    {
      mConfirmButton->SetLabel(confirmLabel);
      mConfirmButton->SetColor(kind == Kind::Primary ? mTheme.accent : mTheme.danger);
    }

    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawChrome(g);
    g.DrawText(::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontDisplay),
               mTitle.Get(),
               ::iplug::igraphics::IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 18.f,
                                         mPanelBounds.R - 20.f, mPanelBounds.T + 46.f));
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                        mTheme.dimText)
                 .WithFont(mTheme.fontBody),
               mBody.Get(),
               ::iplug::igraphics::IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 50.f,
                                         mPanelBounds.R - 20.f, mPanelBounds.T + 74.f));
  }

private:
  const Theme& mTheme;
  std::function<void()> mOnConfirm;
  ActionButtonControl* mConfirmButton = nullptr; // Owned by the container.
  WDL_String mTitle;
  WDL_String mBody;
};
} // namespace galah::iplug
