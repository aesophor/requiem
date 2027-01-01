// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_LIST_VIEW_H_
#define REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_LIST_VIEW_H_

#include <array>
#include <string>
#include <unordered_map>

#include "gameplay/Friendship.h"
#include "ui/ListView.h"

namespace requiem {

class VillagerListView final : public ListView<const Friendship::Villager*> {
 public:
  VillagerListView();
  virtual ~VillagerListView() override = default;

  virtual void confirm() override {}  // ListView<const Friendship::Villager*>
  virtual void selectUp() override;  // ListView<const Friendship::Villager*>
  virtual void selectDown() override;  // ListView<const Friendship::Villager*>

  // Show the villagers the player has talked to at least once.
  void showMetVillagers();

  // What has been done today, and which gifts the player knows to be liked or not.
  static std::string generateStatus(const Friendship::Villager& villager);
  static std::string generateDesc(const Friendship::Villager& villager);

 private:
  struct Widgets final {
    std::array<ax::ui::ImageView*, Friendship::kMaxHearts> hearts{};
    ax::Label* statusLabel{};
  };

  void updateDesc();

  std::unordered_map<const ListViewItem*, Widgets> _widgets;  // what a ListViewItem doesn't have
  ax::Label* _descLabel;
};

}  // namespace requiem

#endif  // REQUIEM_UI_PAUSE_MENU_VILLAGERS_VILLAGER_LIST_VIEW_H_
