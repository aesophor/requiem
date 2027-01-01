// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "TradeWindow.h"

#include "Assets.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "scene/SceneManager.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kMarginLeft = 10.0f;
constexpr float kMarginRight = 10.0f;
constexpr float kMarginTop = 25.0f;
constexpr float kMarginBottom = 25.0f;

}  // namespace

TradeWindow::TradeWindow(Character* buyer, Character* seller)
    : TradeWindow{buyer, seller, seller->getAllies().contains(buyer) ? Mode::ALLY : Mode::TRADE} {}

TradeWindow::TradeWindow(Character* buyer, Character* seller, const Mode mode)
    : Window{},
      _contentBackground{ui::ImageView::create(string{kTradeBg})},
      _tabView{std::make_unique<TabView>(kTabRegular, kTabHighlighted)},
      _tradeListView{std::make_unique<TradeListView>(this)},
      _mode{mode},
      _buyer{buyer},
      _seller{seller} {
  // Resize window: Make the window slightly larger than `_contentBackground`.
  auto tradeWindowSize = _contentBackground->getContentSize();
  tradeWindowSize.width += kMarginLeft + kMarginRight;
  tradeWindowSize.height += kMarginTop + kMarginBottom;
  resize(tradeWindowSize);

  _contentBackground->setAnchorPoint({0, 1});

  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  _contentLayout->setAnchorPoint({0, 1});
  _contentLayout->addChild(_contentBackground, 0);

  // Place two tabs: the first one shows Npc's inventory/goods,
  // the second one shows player's inventory.
  _tabView->getLayout()->setAnchorPoint({0, 1});
  _tabView->addTab("EQUIP");
  _tabView->addTab("USE");
  _tabView->addTab("MISC");
  _tabView->addTab("HOME");
  _tabView->selectTab(0);
  selectNonEmptyTab();
  _contentLayout->addChild(_tabView->getLayout());

  // Place trade list view.
  _tradeListView->getLayout()->setPosition({5, -5});
  _contentLayout->addChild(_tradeListView->getLayout());

  update(0);
}

void TradeWindow::update(float) {
  const bool isPlayerReceiving = dynamic_cast<Player*>(_buyer);
  Character* other = isPlayerReceiving ? _seller : _buyer;
  const char* action = "";
  switch (_mode) {
    case Mode::TRADE:
      action = isPlayerReceiving ? "Buying from" : "Selling to";
      break;
    case Mode::ALLY:
      action = isPlayerReceiving ? "Receiving from" : "Giving to";
      break;
    case Mode::STORAGE:
      action = isPlayerReceiving ? "Taking from" : "Putting into";
      break;
  }
  string title = string_util::format("%s: %s", action, other->getCharacterProfile().name.c_str());
  if (_mode == Mode::TRADE) {
    Character* player = isPlayerReceiving ? _buyer : _seller;
    title += string_util::format(" | Your gold: %d", player->getGoldBalance());
  }
  setTitle(title);

  Item::Type selectedItemType = static_cast<Item::Type>(_tabView->getSelectedTab()->getIndex());
  _tradeListView->showCharactersItemByType(_seller, selectedItemType);
}

void TradeWindow::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_Q) ||
      IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_E)) {
    toggleBuySell();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_LEFT_ARROW)) {
    _tabView->selectPrev();
    update(0);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_RIGHT_ARROW)) {
    _tabView->selectNext();
    update(0);
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _tradeListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _tradeListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    _tradeListView->confirm();
  }
}

void TradeWindow::setVisible(bool visible) {
  if (!isVisible() && visible) {
    auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
    controlHints->pushProfile(ControlHints::Profile::TRADE);
  } else if (isVisible() && !visible) {
    auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
    controlHints->popProfile();
  }

  Window::setVisible(visible);
}

void TradeWindow::toggleBuySell() {
  std::swap(_buyer, _seller);
  selectNonEmptyTab();
  update(0);
}

void TradeWindow::selectNonEmptyTab() {
  auto isEmpty = [this](const int tabIndex) {
    return _seller->getInventory()[static_cast<Item::Type>(tabIndex)].empty();
  };

  if (!isEmpty(_tabView->getSelectedTab()->getIndex())) {
    return;
  }
  for (int i = 0; i < _tabView->getTabCount(); i++) {
    if (!isEmpty(i)) {
      _tabView->selectTab(i);
      return;
    }
  }
}

}  // namespace requiem
