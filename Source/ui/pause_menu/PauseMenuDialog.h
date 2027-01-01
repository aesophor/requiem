// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_DIALOG_H_
#define REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_DIALOG_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UILayout.h>
#include <ui/UIImageView.h>

#include "ui/pause_menu/AbstractPane.h"
#include "ui/pause_menu/PauseMenu.h"
#include "ui/Window.h"

namespace requiem {

// A small window at the center of the pause menu. The rest of the menu is darkened while it is open.
class PauseMenuDialog final : public AbstractPane {
 public:
  explicit PauseMenuDialog(PauseMenu* pauseMenu);
  virtual ~PauseMenuDialog() = default;

  virtual void update() override;
  virtual void handleInput() override;
  virtual ControlHints::Profile getControlHintsProfile() const override;  // AbstractPane

  void selectLeft();
  void selectRight();
  void confirm();

  void reset();
  void setMessage(const std::string& message) const;
  void setOption(int index, bool visible, const std::string& text="", const std::function<void ()>& handler=[](){}) const;
  void show();
  void close();
  // Show a message which the player can only dismiss. An option's handler may call this.
  void showMessage(const std::string& message);

 private:
  // Only draws the frame and the message. This dialog takes care of everything else.
  class Frame final : public Window {
   public:
    Frame() = default;
    virtual ~Frame() override = default;

    virtual void update(const float) override {}  // Window
    virtual void handleInput() override {}  // Window

    inline float getMessageWidth() const { return _titleLabel->getContentSize().width; }
  };

  class Option {
   public:
    explicit Option(const std::string& text, const std::function<void ()>& handler=[](){});
    virtual ~Option() = default;

    float getTextX() const;
    float getTextWidth() const;
    void setSelected(bool selected) const;
    inline bool isVisible() const { return _layout->isVisible(); }
    inline void setVisible(bool visible) const { _layout->setVisible(visible); }
    inline ax::ui::Layout* getLayout() const { return _layout; }

    inline std::string getText() const { return std::string{_label->getString()}; }
    inline void setText(const std::string& text) const { _label->setString(text); }

    inline const std::function<void ()>& getHandler() const { return _handler; }
    inline void setHandler(const std::function<void ()>& handler) { _handler = handler; }

   private:
    static inline constexpr int _kIconLabelGap = 2;

    ax::ui::Layout* _layout;
    ax::ui::ImageView* _icon;
    ax::Label* _label;
    std::function<void ()> _handler;
  };

  // Select the closest visible option in the given direction (-1: left, 1: right), if any.
  void selectNextVisible(int step);

  // Reserved for future use. Currently there's only three options at most.
  void addOption(const std::string& text, const std::function<void ()>& handler=[](){});
  void clearOptions();

  ax::ui::ImageView* _shade;
  std::unique_ptr<Frame> _frame;
  std::vector<std::unique_ptr<PauseMenuDialog::Option>> _options;
  int _current{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_DIALOG_H_
