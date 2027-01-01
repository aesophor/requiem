// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "OptionListView.h"

#include <cassert>

#include "character/Player.h"
#include "ui/pause_menu/PauseMenu.h"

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

}  // namespace

OptionListView::OptionListView(PauseMenu* pauseMenu)
    : ListView<Option*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _pauseMenu{pauseMenu},
      _descLabel{Label::createWithTTF("", std::string{kRegularFont}, kRegularFontSize)} {
  // _setObjectCallback is called at the end of ListView<T>::ListViewItem::setObject()
  // see ui/ListView.h
  _setObjectCallback = [](ListViewItem* listViewItem, Option* option) {
    Label* label = listViewItem->getLabel();
    label->setString(option->name);
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}

void OptionListView::confirm() {
  const auto& optionHandler = getSelectedObject()->handler;
  PauseMenuDialog* dialog = _pauseMenu->getDialog();
  dialog->reset();
  dialog->setMessage(getSelectedObject()->question);

  dialog->setOption(1, true, getSelectedObject()->answer, [this, &optionHandler]() {
    optionHandler();
    _pauseMenu->update();
  });
  dialog->setOption(2, true, "Cancel");
  dialog->show();
}

void OptionListView::selectUp() {
  ListView<Option*>::selectUp();
  updateDesc();
}

void OptionListView::selectDown() {
  ListView<Option*>::selectDown();
  updateDesc();
}

void OptionListView::selectFirst() {
  ListView<Option*>::selectFirst();
  updateDesc();
}

void OptionListView::updateDesc() {
  const Option* option = getSelectedObject();
  _descLabel->setString(option ? option->desc : "");
}

}  // namespace requiem
