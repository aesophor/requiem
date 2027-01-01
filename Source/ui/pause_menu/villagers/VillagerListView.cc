// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "VillagerListView.h"

#include <vector>

#include "Assets.h"
#include "item/Item.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr int kVisibleItemCount = 5;
constexpr float kWidth = 290.0f;
constexpr float kHeight = 120.0f;
constexpr float kItemGapHeight = 25.0f;

constexpr float kDescLabelX = 5.0f;
constexpr float kDescLabelY = -132.0f;

constexpr float kStatusRightX = 212.0f;
constexpr float kStatusY = -2.0f;
constexpr float kHeartsX = 222.0f;
constexpr float kHeartsY = -6.0f;
constexpr float kHeartGap = 12.0f;

Friendship* getFriendship() {
  return SceneManager::the().getCurrentScene<GameScene>()->getFriendship();
}

string describeKnownGifts(const Friendship::Villager& villager,
                          const string& title,
                          const vector<string>& itemJsonFilePaths) {
  string ret;
  for (const auto& itemJsonFilePath : getFriendship()->filterKnownGifts(villager.id, itemJsonFilePaths)) {
    ret += (ret.empty() ? title + ": " : ", ") + Item::Profile{itemJsonFilePath}.name;
  }
  return ret;
}

}  // namespace

VillagerListView::VillagerListView()
    : ListView<const Friendship::Villager*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight,
                                            kItemRegular, kItemHighlighted},
      _descLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  for (const auto& listViewItem : _listViewItems) {
    Widgets& widgets = _widgets[listViewItem.get()];
    for (size_t i = 0; i < widgets.hearts.size(); i++) {
      widgets.hearts[i] = ui::ImageView::create(kHeartEmpty.native());
      ax_util::setAliasTexParameters(widgets.hearts[i]);
      listViewItem->getLayout()->addChild(widgets.hearts[i]);
      widgets.hearts[i]->setPosition({kHeartsX + kHeartGap * i, kHeartsY});
    }

    widgets.statusLabel = Label::createWithTTF("", string{kRegularFont}, kRegularFontSize);
    widgets.statusLabel->getFontAtlas()->setAliasTexParameters();
    widgets.statusLabel->setTextColor(colorscheme::kGrey);
    listViewItem->getLayout()->addChild(widgets.statusLabel);
    widgets.statusLabel->setAnchorPoint({1, 1});
    widgets.statusLabel->setPosition({kStatusRightX, kStatusY});
  }

  _setObjectCallback = [this](ListViewItem* listViewItem, const Friendship::Villager* villager) {
    listViewItem->getLabel()->setString(villager->name);

    const Widgets& widgets = _widgets.at(listViewItem);
    widgets.statusLabel->setString(generateStatus(*villager));

    const int numHearts = getFriendship()->getHearts(villager->id);
    for (int i = 0; i < static_cast<int>(widgets.hearts.size()); i++) {
      widgets.hearts[i]->loadTexture((i < numHearts ? kHeartFull : kHeartEmpty).native());
      ax_util::setAliasTexParameters(widgets.hearts[i]);
    }
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}

void VillagerListView::selectUp() {
  ListView<const Friendship::Villager*>::selectUp();
  updateDesc();
}

void VillagerListView::selectDown() {
  ListView<const Friendship::Villager*>::selectDown();
  updateDesc();
}

void VillagerListView::showMetVillagers() {
  vector<const Friendship::Villager*> villagers;
  for (const auto& villager : getFriendship()->getVillagers()) {
    if (getFriendship()->hasMet(villager.id)) {
      villagers.push_back(&villager);
    }
  }
  setObjects(villagers);
  updateDesc();
}

void VillagerListView::updateDesc() {
  const Friendship::Villager* villager = getSelectedObject();
  _descLabel->setString(villager ? generateDesc(*villager) : "Talk to people in Riverside.");
  _descLabel->setTextColor(villager ? colorscheme::kWhite : colorscheme::kGrey);
}

string VillagerListView::generateStatus(const Friendship::Villager& villager) {
  const bool hasTalked = getFriendship()->hasTalkedToday(villager.id);
  const bool hasGifted = getFriendship()->hasGiftedToday(villager.id);
  return hasTalked && hasGifted ? "Today: talk, gift" :
         hasTalked ? "Today: talk" :
         hasGifted ? "Today: gift" : "";
}

string VillagerListView::generateDesc(const Friendship::Villager& villager) {
  string ret;
  for (const auto& line : {describeKnownGifts(villager, "Loves", villager.loves),
                           describeKnownGifts(villager, "Likes", villager.likes),
                           describeKnownGifts(villager, "Dislikes", villager.dislikes)}) {
    if (!line.empty()) {
      ret += (ret.empty() ? "" : "\n") + line;
    }
  }
  return ret.empty() ? "Give gifts to learn what " + villager.name + " likes." : ret;
}

}  // namespace requiem
