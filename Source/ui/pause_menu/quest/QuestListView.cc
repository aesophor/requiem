// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "QuestListView.h"

#include <cassert>

#include "character/Player.h"
#include "ui/Colorscheme.h"
#include "ui/pause_menu/PauseMenu.h"
#include "ui/pause_menu/PauseMenuDialog.h"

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

}  // namespace

QuestListView::QuestListView(PauseMenu* pauseMenu)
    : ListView<Quest*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _pauseMenu{pauseMenu},
      _descLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  // _setObjectCallback is called at the end of ListView<T>::ListViewItem::setObject()
  // see ui/ListView.h
  _setObjectCallback = [this](ListViewItem* listViewItem, Quest* quest) {
    assert(quest != nullptr);

    Label* label = listViewItem->getLabel();
    const bool isMarkedAsDone = _isShowingAllQuests && quest->isCompleted();
    label->setString(quest->getQuestProfile().title + (isMarkedAsDone ? " (done)" : ""));
    label->setTextColor(isMarkedAsDone ? colorscheme::kGrey : colorscheme::kWhite);
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}

void QuestListView::confirm() {
  Quest* quest = getSelectedObject();
  if (!quest) {
    return;
  }

  /*
  PauseMenuDialog* dialog = _pauseMenu->getDialog();
  dialog->reset();
  dialog->setMessage("What would you like to do with " + skill->getName() + "?");

  dialog->setOption(0, true, "Assign", [=]() {
    dialog->reset();
    dialog->setMessage("Press a key to assign to...");
    dialog->setOption(2, true, "Cancel");
    dialog->show();
    HotkeyManager::getInstance()->promptHotkey(skill, dialog);
  });

  if (static_cast<bool>(skill->getHotkey())) {
    dialog->setOption(1, true, "Clear", [=]() {
      HotkeyManager::getInstance()->clearHotkeyAction(skill->getHotkey());
      showQuests();
    });
  }

  dialog->setOption(2, true, "Cancel");
  dialog->show();
  */
}

void QuestListView::selectUp() {
  ListView<Quest*>::selectUp();
  updateDesc();
}

void QuestListView::selectDown() {
  ListView<Quest*>::selectDown();
  updateDesc();
}

void QuestListView::updateDesc() {
  const Quest* quest = getSelectedObject();
  _descLabel->setString(quest ? generateDesc(quest) : "Nothing here yet.");
  _descLabel->setTextColor(quest ? colorscheme::kWhite : colorscheme::kGrey);
}

void QuestListView::showAllQuests() {
  _isShowingAllQuests = true;
  setObjects(_pauseMenu->getPlayer()->getQuestBook().getAllQuests());
  updateDesc();
}

void QuestListView::showInProgressQuests() {
  _isShowingAllQuests = false;
  setObjects(_pauseMenu->getPlayer()->getQuestBook().getInProgressQuests());
  updateDesc();
}

void QuestListView::showCompletedQuests() {
  _isShowingAllQuests = false;
  setObjects(_pauseMenu->getPlayer()->getQuestBook().getCompletedQuests());
  updateDesc();
}

string QuestListView::generateDesc(const Quest* q) {
  string text = q->getQuestProfile().desc;
  text += (q->isCompleted()) ? "" : "\n\n" + q->getCurrentStage().getHint();
  return text;
}

}  // namespace requiem
