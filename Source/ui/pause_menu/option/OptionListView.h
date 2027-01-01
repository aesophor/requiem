// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_LIST_VIEW_H_
#define REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_LIST_VIEW_H_

#include <functional>
#include <string>

#include "ui/ListView.h"

namespace requiem {

class PauseMenu;

struct Option final {
  std::string name;
  std::string desc;
  std::string question;  // asked before the handler is called
  std::string answer;    // what confirms it
  std::function<void ()> handler;
};

class OptionListView final : public ListView<Option*> {
 public:
  explicit OptionListView(PauseMenu* pauseMenu);
  virtual ~OptionListView() = default;

  virtual void confirm() override; // ListView<Option>
  virtual void selectUp() override;  // ListView<Option>
  virtual void selectDown() override;  // ListView<Option>
  void selectFirst();

 private:
  void updateDesc();

  PauseMenu* _pauseMenu;
  ax::Label* _descLabel;
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_OPTION_OPTION_LIST_VIEW_H_
