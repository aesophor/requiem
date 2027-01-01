// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "HeaderPane.h"

#include <cmath>

#include "Assets.h"
#include "ui/Colorscheme.h"
#include "ui/pause_menu/PauseMenu.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

HeaderPane::HeaderPane(PauseMenu* pauseMenu) : AbstractPane{pauseMenu} {
  _layout->setLayoutType(ui::Layout::Type::RELATIVE);
  _layout->setAnchorPoint({0, 1});  // Make top-left (0, 0)

  float labelsWidth = 0;
  for (int i = 0; i < PauseMenu::Pane::SIZE; i++) {
    Label* label = Label::createWithTTF(PauseMenu::_kPaneNames[i], string{kTitleFont}, kRegularFontSize);
    label->setTextColor(colorscheme::kGrey);
    label->setAnchorPoint({0, 0.5f});
    label->getFontAtlas()->setAliasTexParameters();
    _layout->addChild(label);

    _labels.push_back(label);
    labelsWidth += label->getContentSize().width;
  }

  // Spread the labels evenly.
  const float gap = (_kWidth - labelsWidth) / (PauseMenu::Pane::SIZE - 1);
  float nextX = 0;
  for (auto label : _labels) {
    label->setPositionX(std::round(nextX));
    nextX += label->getContentSize().width + gap;
  }

  select(PauseMenu::Pane::INVENTORY);
}

void HeaderPane::update() {

}

void HeaderPane::handleInput() {

}

void HeaderPane::select(int index) {
  if (index < 0 || index >= PauseMenu::Pane::SIZE) {
    return;
  }
  _labels[_currentIndex]->setTextColor(colorscheme::kGrey);
  _labels[index]->setTextColor(colorscheme::kWhite);
  _currentIndex = index;
}

void HeaderPane::selectPrev() {
  select((_currentIndex - 1 >= 0) ? _currentIndex - 1 : PauseMenu::Pane::SIZE - 1);
}

void HeaderPane::selectNext() {
  select((_currentIndex + 1) % PauseMenu::Pane::SIZE);
}

}  // namespace requiem
