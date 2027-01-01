// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "GiftWindow.h"

#include <array>

#include "Assets.h"
#include "character/Npc.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"
#include "util/JsonUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

// The window has to fit in between the two letterboxes of the dialogue.
constexpr float kWindowWidth = 320.0f;
constexpr float kWindowHeight = 190.0f;

const string kGiftBg = kUIDir / "gift_bg.png";
constexpr float kContentY = 15.0f;  // right below the title
const Vec2 kListViewPos{5, kContentY - 5};

constexpr int kVisibleItemCount = 4;
constexpr float kWidth = 290.0f;
constexpr float kHeight = 95.0f;
constexpr float kItemGapHeight = 25.0f;

constexpr float kDescLabelX = 5.0f;
constexpr float kDescLabelY = -107.0f;

constexpr array<Item::Type, Item::Type::SIZE> kItemTypes{
  Item::Type::CONSUMABLE, Item::Type::MISC, Item::Type::FURNITURE, Item::Type::EQUIPMENT
};

// Items like the Homeward Bell are too useful to be given away by accident.
bool hasUseCmds(const Item* item) {
  const rapidjson::Document json = json_util::loadFromFile(item->getItemProfile().jsonFilePath);
  return json.IsObject() && json.HasMember("useCmds");
}

vector<Item*> getGiftableItems(const Player* player) {
  vector<Item*> ret;
  for (const auto type : kItemTypes) {
    // An equipment that's being worn isn't in the inventory.
    for (const auto item : player->getInventory()[type]) {
      if (item->isDisposable() && !item->isGold() && (type != Item::Type::MISC || !hasUseCmds(item))) {
        ret.push_back(item);
      }
    }
  }
  return ret;
}

}  // namespace

GiftWindow::GiftWindow(Player* player, Npc* npc)
    : Window{kWindowWidth, kWindowHeight},
      _player{player},
      _npc{npc},
      _background{ui::ImageView::create(kGiftBg)},
      _giftListView{std::make_unique<GiftListView>(getGiftableItems(player))} {
  _offsetY = 0;  // the control hints are in the lower letterbox
  setTitle("A gift for " + npc->getCharacterProfile().name);

  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _background->setAnchorPoint({0, 1});
  _background->setPosition({0, kContentY});
  ax_util::setAliasTexParameters(_background);
  _contentLayout->addChild(_background);

  _giftListView->getLayout()->setPosition(kListViewPos);
  _contentLayout->addChild(_giftListView->getLayout());
}

void GiftWindow::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _giftListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _giftListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    confirm();
  }
}

void GiftWindow::setVisible(bool visible) {
  const bool isClosing = isVisible() && !visible;

  // The control hints are hidden during a dialogue.
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  if (!isVisible() && visible) {
    _wereControlHintsVisible = controlHints->isVisible();
    controlHints->pushProfile(getItems().empty() ? ControlHints::Profile::GIFT_EMPTY : ControlHints::Profile::GIFT);
    controlHints->setVisible(true);
  } else if (isClosing) {
    controlHints->popProfile();
    controlHints->setVisible(_wereControlHintsVisible);
  }

  Window::setVisible(visible);

  if (isClosing && !_isGiven) {
    auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
    dialogueMgr->getDialogueMenu()->getLayer()->setVisible(true);
  }
}

void GiftWindow::confirm() {
  Item* item = _giftListView->getSelectedObject();
  if (!item) {
    return;
  }

  // The item is destroyed if it's the last one.
  const string itemJsonFilePath = item->getItemProfile().jsonFilePath.native();
  const string itemName = item->getName();
  // Not Player::removeItem(), which would announce it as a loss.
  if (!_player->Character::removeItem(item)) {
    return;
  }
  _isGiven = true;

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  scene->getNotifications()->show("Gave " + itemName + " to " + _npc->getCharacterProfile().name + ".");
  const string id = _npc->getNpcProfile().friendshipId;
  // This window is destroyed when `self` goes out of scope.
  const auto self = scene->getWindowManager()->pop();
  scene->getDialogueManager()->endWithReply(scene->getFriendship()->receiveGift(id, itemJsonFilePath));
}

GiftWindow::GiftListView::GiftListView(const vector<Item*>& items)
    : ListView<Item*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _descLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  _setObjectCallback = [](ListViewItem* listViewItem, Item* item) {
    listViewItem->getIcon()->loadTexture(item->getIconPath().native());
    ax_util::setAliasTexParameters(listViewItem->getIcon());
    listViewItem->getLabel()->setString(Notifications::toItemText(item->getName(), item->getAmount()));
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);

  setObjects(items);
  updateDesc();
}

void GiftWindow::GiftListView::selectUp() {
  ListView<Item*>::selectUp();
  updateDesc();
}

void GiftWindow::GiftListView::selectDown() {
  ListView<Item*>::selectDown();
  updateDesc();
}

void GiftWindow::GiftListView::updateDesc() {
  const Item* item = getSelectedObject();
  _descLabel->setString(item ? item->getDesc() : "You have nothing to give.");
  _descLabel->setTextColor(item ? colorscheme::kWhite : colorscheme::kGrey);
}

}  // namespace requiem
