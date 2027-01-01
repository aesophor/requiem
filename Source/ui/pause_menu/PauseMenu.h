// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_H_
#define REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_H_

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>
#include <ui/UIImageView.h>

#include "Controllable.h"
#include "ui/hud/ControlHints.h"
#include "ui/pause_menu/HeaderPane.h"
#include "ui/pause_menu/StatsPane.h"
#include "ui/pause_menu/PauseMenuDialog.h"
#include "ui/pause_menu/AbstractPane.h"

namespace requiem {

// Forward Declaration
class Player;
class HeaderPane;
class StatsPane;
class PauseMenuDialog;

class PauseMenu final : public Controllable {
 public:
  // To add a new pane to the pause menu, add it to the enum below,
  // as well as the string literal to the following static const std::array.
  enum Pane {
    INVENTORY,
    EQUIPMENT,
    SKILLS,
    QUESTS,
    VILLAGERS,
    OPTIONS,
    SIZE
  };
  static const inline std::array<std::string, PauseMenu::Pane::SIZE> _kPaneNames = {{
    "INVENTORY",
    "EQUIPMENT",
    "SKILLS",
    "QUESTS",
    "VILLAGERS",
    "OPTIONS"
  }};

  PauseMenu();
  virtual ~PauseMenu() override = default;

  void update();
  virtual void handleInput() override;
  void show(PauseMenu::Pane pane);

  AbstractPane* getCurrentPane() const;
  inline int getCurrentPaneIdx() const { return _headerPane->getCurrentIndex(); }
  inline ax::Layer* getLayer() const { return _layer; }
  inline PauseMenuDialog* getDialog() const { return _dialog.get(); }
  Player* getPlayer() const;

  inline bool isVisible() const { return _layer->isVisible(); }
  // Hiding it is what ESC does: if a dialog or a choice is open inside of the menu, only that is cancelled.
  void setVisible(bool visible);
  // Close the menu along with anything open inside of it.
  void close();
  // Forget which page, tabs and rows are selected, e.g. since another game has been loaded.
  void reset();
  // Show the keys of whatever receives the input at the moment.
  void updateControlHints() const;

 private:
  void initMainPane(int index, std::unique_ptr<AbstractPane> pane);

  ax::Layer* _layer;
  ax::ui::ImageView* _background;

  std::unique_ptr<HeaderPane> _headerPane;
  std::unique_ptr<StatsPane> _statsPane;
  std::unique_ptr<PauseMenuDialog> _dialog;
  std::array<std::unique_ptr<AbstractPane>, PauseMenu::Pane::SIZE> _panes;
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_PAUSE_MENU_H_
