// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_PANE_H_
#define REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_PANE_H_

#include <memory>

#include <axmol.h>
#include <ui/UIImageView.h>

#include "ui/pause_menu/AbstractPane.h"
#include "ui/pause_menu/villagers/VillagerListView.h"

namespace requiem {

class VillagerPane final : public AbstractPane {
 public:
  explicit VillagerPane(PauseMenu* pauseMenu);
  virtual ~VillagerPane() override = default;

  virtual void update() override;  // AbstractPane
  virtual void handleInput() override;  // AbstractPane
  virtual void reset() override;  // AbstractPane

 private:
  ax::ui::ImageView* _background;
  std::unique_ptr<VillagerListView> _villagerListView;
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_PANE_H_
