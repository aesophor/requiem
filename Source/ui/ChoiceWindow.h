// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_CHOICE_WINDOW_H_
#define REQUIEM_UI_CHOICE_WINDOW_H_

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ui/ListView.h"
#include "ui/Window.h"

namespace requiem {

// A small window that lets the player pick one of a few choices.
// It closes itself before the chosen action runs, so the action may open another window.
// Push it with WindowManager::push(). ESC closes it without choosing anything.
class ChoiceWindow final : public Window {
 public:
  struct Choice final {
    std::string text;
    std::function<void ()> onChosen = []() {};
  };

  ChoiceWindow(const std::string& title, std::vector<Choice> choices);
  virtual ~ChoiceWindow() override = default;

  virtual void update(const float) override {}  // Window
  virtual void handleInput() override;  // Window
  virtual void setVisible(bool visible) override;  // Window

  inline const std::vector<Choice>& getChoices() const { return _choices; }
  inline const Choice* getSelectedChoice() const { return _choiceListView->getSelectedObject(); }

 private:
  class ChoiceListView final : public ListView<const Choice*> {
   public:
    explicit ChoiceListView(const std::vector<Choice>& choices);
    virtual ~ChoiceListView() override = default;

    virtual void confirm() override {}  // ListView<const Choice*>, see ChoiceWindow::confirm()
  };

  void confirm();

  const std::vector<Choice> _choices;
  std::unique_ptr<ChoiceListView> _choiceListView;
  bool _wereControlHintsVisible{};
};

}  // namespace requiem

#endif  // REQUIEM_UI_CHOICE_WINDOW_H_
