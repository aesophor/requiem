// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_PANE_H_
#define REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_PANE_H_

#include <memory>
#include <vector>

#include <ui/UIImageView.h>

#include "ui/pause_menu/AbstractPane.h"
#include "ui/pause_menu/option/OptionListView.h"

namespace requiem {

class OptionPane final : public AbstractPane {
 public:
  explicit OptionPane(PauseMenu* pauseMenu);
  virtual ~OptionPane() = default;

  virtual void update() override;
  virtual void handleInput() override;
  virtual ControlHints::Profile getControlHintsProfile() const override {  // AbstractPane
    return ControlHints::Profile::PAUSE_MENU_CONFIRM;
  }

  // Select "Save Game", so that nobody loads a game by accident.
  inline void selectFirst() { _optionListView->selectFirst(); }

 private:
  ax::ui::ImageView* _background;
  std::vector<Option> _options;
  std::unique_ptr<OptionListView> _optionListView;
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_PANE_H_
