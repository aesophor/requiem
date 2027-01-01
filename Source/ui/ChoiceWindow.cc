// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "ChoiceWindow.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "input/InputManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kMinWidth = 120.0f;
constexpr float kPaddingX = 40.0f;
constexpr float kChoiceGapHeight = 16.0f;
constexpr float kTitleHeight = 26.0f;
constexpr float kMarginBottom = 8.0f;
constexpr float kTriangleOffsetY = 2.0f;
constexpr float kListViewY = 13.0f;

}  // namespace

ChoiceWindow::ChoiceWindow(const string& title, vector<Choice> choices)
    : Window{},
      _choices{std::move(choices)},
      _choiceListView{std::make_unique<ChoiceListView>(_choices)} {
  setTitle(title);

  const float contentWidth = std::max(_titleLabel->getContentSize().width,
                                      _choiceListView->getContentSize().width);
  resize(std::max(kMinWidth, contentWidth + kPaddingX),
         kTitleHeight + kChoiceGapHeight * _choices.size() + kMarginBottom);

  _contentLayout->setLayoutType(ui::Layout::Type::ABSOLUTE);
  // The list view is as far from the left edge of the window as its text is from the right edge.
  _choiceListView->getLayout()->setPosition(
      {std::floor((_size.width - kPaddingX - _choiceListView->getContentSize().width) / 2), kListViewY});
  _contentLayout->addChild(_choiceListView->getLayout());
}

void ChoiceWindow::handleInput() {
  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_UP_ARROW)) {
    _choiceListView->selectUp();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_DOWN_ARROW)) {
    _choiceListView->selectDown();
  } else if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER)) {
    confirm();
  }
}

void ChoiceWindow::setVisible(bool visible) {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  if (!isVisible() && visible) {
    controlHints->pushProfile(ControlHints::Profile::CHOICE);
    setOpaque(true);  // there's only text in this window, so nothing else should shine through
  } else if (isVisible() && !visible) {
    controlHints->popProfile();
  }

  Window::setVisible(visible);
}

void ChoiceWindow::confirm() {
  const Choice* choice = getSelectedChoice();
  if (!choice) {
    return;
  }

  const auto onChosen = choice->onChosen;
  // This window is destroyed when `self` goes out of scope.
  const auto self = SceneManager::the().getCurrentScene<GameScene>()->getWindowManager()->pop();
  onChosen();
}

ChoiceWindow::ChoiceListView::ChoiceListView(const vector<Choice>& choices)
    : ListView<const Choice*>{static_cast<int>(choices.size()), /*width=*/0, /*height=*/0, kChoiceGapHeight} {
  _setSelectedCallback = [](ListViewItem* listViewItem, bool selected) {
    listViewItem->getIcon()->loadTexture(selected ? kDialogueTriangle.native() : kEmptyImage.native());
    ax_util::setAliasTexParameters(listViewItem->getIcon());
  };
  _setObjectCallback = [](ListViewItem* listViewItem, const Choice* choice) {
    listViewItem->getLabel()->setString(choice->text);
  };

  // The triangle is placed slightly too high for the text next to it.
  for (const auto& listViewItem : _listViewItems) {
    listViewItem->getIcon()->setPositionY(listViewItem->getIcon()->getPositionY() - kTriangleOffsetY);
  }

  vector<const Choice*> objects;
  for (const auto& choice : choices) {
    objects.push_back(&choice);
  }
  setObjects(objects);
}

}  // namespace requiem
