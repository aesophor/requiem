// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "DialogueListView.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "Constants.h"
#include "gameplay/DialogueManager.h"
#include "gameplay/DialogueTree.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/dialogue/DialogueListView.h"
#include "util/AxUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kVisibleItemCount = 5;
constexpr auto kWidth = 0;  // The position of _scrollBar will be updated dynamically
constexpr auto kHeight = 75;
constexpr auto kItemGapHeight = DialogueListView::kItemGapHeight;
constexpr auto kMaxRight = 360.0f;  // leaves room for the scroll bar and the control hints

}  // namespace

DialogueListView::DialogueListView(DialogueMenu* dialogMenu)
    : ListView<Dialogue*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kEmptyImage, kEmptyImage},
      _dialogueMenu{dialogMenu} {

  _setSelectedCallback = [](ListView::ListViewItem* listViewItem, bool selected) {
    listViewItem->getIcon()->loadTexture((selected) ? string{kDialogueTriangle} : string{kEmptyImage});
    ax_util::setAliasTexParameters(listViewItem->getIcon());
  };

  _setObjectCallback = [](ListView::ListViewItem* listViewItem, Dialogue* dialogue) {
    listViewItem->getLabel()->setString(dialogue->getLines().front());
  };
}

void DialogueListView::confirm() {
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  auto dialogueMenu = dialogueMgr->getDialogueMenu();
  auto subtitles = dialogueMgr->getSubtitles();

  Npc* targetNpc = dialogueMgr->getTargetNpc();
  if (targetNpc && targetNpc->getDialogueTree().isGiftNode(getSelectedObject())) {
    targetNpc->beginGiving();
    return;
  }

  auto console = SceneManager::the().getCurrentScene<GameScene>()->getConsole();
  bool hasAllCmdsSucceeded = true;
  for (const auto& cmd : getSelectedObject()->getCmds()) {
    if (!console->executeCmd(cmd)) {
      hasAllCmdsSucceeded = false;
    }
  }

  // A cmd has ended this dialogue by starting a narration or another dialogue.
  if (!targetNpc || dialogueMgr->getTargetNpc() != targetNpc) {
    if (targetNpc) {
      targetNpc->getDialogueTree().update();
    }
    dialogueMenu->getLayer()->setVisible(false);
    return;
  }

  const vector<DialogueTree::Node*> children = hasAllCmdsSucceeded ? getSelectedObject()->getChildren()
                                                                   : getSelectedObject()->getChildrenOnExecFail();
  if (children.empty()) {
    subtitles->endSubtitles();
    dialogueMgr->getTargetNpc()->getDialogueTree().resetCurrentNode();
  } else {
    Dialogue* nextDialogue = children.front();
    for (const auto& line : nextDialogue->getLines()) {
      subtitles->addSubtitle(line);
    }
    subtitles->showNextSubtitle();
    dialogueMgr->setCurrentDialogue(nextDialogue);
  }

  dialogueMgr->getTargetNpc()->getDialogueTree().update();
  dialogueMenu->getLayer()->setVisible(false);
}

void DialogueListView::selectFirst() {
  _current = 0;
  _firstVisibleIndex = 0;
  showFrom(_firstVisibleIndex);

  if (!_objects.empty()) {
    _listViewItems.front()->setSelected(true);
  }
}

int DialogueListView::getVisibleItemCount() const {
  return std::min<int>(_objects.size(), kVisibleItemCount);
}

Vec2 DialogueListView::getTextPosition() const {
  const auto& item = _listViewItems.front();
  return item->getLayout()->getPosition() + item->getLabel()->getPosition();
}

float DialogueListView::getTextHeight() const {
  return _listViewItems.front()->getLabel()->getContentSize().height;
}

void DialogueListView::updatePosition() {
  auto winSize = Director::getInstance()->getWinSize();
  auto listViewSize = getContentSize();  // defined in ui/ListView.h

  // Try to re-center the DialogueListView by calculating a `newPositionX` for it.
  const float centeredX = winSize.width / 2 - listViewSize.width / 2 - 12.0f;
  const float newPositionX = std::floor(std::min(centeredX, kMaxRight - listViewSize.width));
  _layout->setPositionX(newPositionX);

  // Update the positionX of _scrollBar.
  _scrollBar->setPositionX(listViewSize.width + 15.0);

  // FIXME: See if we can get rid of the floating-point literals above.
}

}  // namespace requiem
