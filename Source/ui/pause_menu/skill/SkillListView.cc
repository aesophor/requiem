// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "SkillListView.h"

#include <cassert>

#include "character/Player.h"
#include "input/HotkeyManager.h"
#include "input/Keybindable.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "ui/pause_menu/PauseMenu.h"
#include "ui/pause_menu/PauseMenuDialog.h"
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

}  // namespace

SkillListView::SkillListView(PauseMenu* pauseMenu)
    : ListView<Skill*>{kVisibleItemCount, kWidth, kHeight, kItemGapHeight, kItemRegular, kItemHighlighted},
      _pauseMenu{pauseMenu},
      _descLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  // _setObjectCallback is called at the end of ListView<T>::ListViewItem::setObject()
  // see ui/ListView.h
  _setObjectCallback = [](ListViewItem* listViewItem, Skill* skill) {
    assert(skill != nullptr);

    ui::ImageView* icon = listViewItem->getIcon();
    Label* label = listViewItem->getLabel();

    icon->loadTexture(skill->getIconPath().native());
    ax_util::setAliasTexParameters(icon);
    label->setString(skill->getName());

    // Display skill hotkey (if defined).
    // Skills are Keybindable, see skill/Skill.h
    Keybindable* keybindable = dynamic_cast<Keybindable*>(skill);
    bool hasDefinedHotkey = keybindable && static_cast<bool>(keybindable->getHotkey());

    if (hasDefinedHotkey) {
      const string hotkey = HotkeyManager::getKeyName(keybindable->getHotkey());
      label->setString(string{label->getString()} + " [" + hotkey + "]");
    }
  };

  _descLabel->getFontAtlas()->setAliasTexParameters();
  _descLabel->setAnchorPoint({0, 1});
  _descLabel->setPosition({kDescLabelX, kDescLabelY});
  _descLabel->setWidth(kWidth - kDescLabelX * 2);
  _descLabel->enableWrap(true);
  _layout->addChild(_descLabel);
}

void SkillListView::confirm() {
  Skill* skill = getSelectedObject();
  if (!skill) {
    return;
  }

  PauseMenuDialog* dialog = _pauseMenu->getDialog();
  dialog->reset();
  dialog->setMessage("What would you like to do?");

  auto hotkeyMgr = SceneManager::the().getCurrentScene<GameScene>()->getHotkeyManager();
  dialog->setOption(0, true, "Assign", [=]() {
    dialog->reset();
    dialog->setMessage("Press one of the keys below.");
    dialog->show();
    hotkeyMgr->promptHotkey(skill->shared_from_this(), dialog);
  });

  if (static_cast<bool>(skill->getHotkey())) {
    dialog->setOption(1, true, "Clear", [=]() {
      hotkeyMgr->clearHotkeyAction(skill->getHotkey());
      _pauseMenu->update();
    });
  }

  dialog->setOption(2, true, "Cancel");
  dialog->show();
}

void SkillListView::selectUp() {
  ListView<Skill*>::selectUp();
  updateDesc();
}

void SkillListView::selectDown() {
  ListView<Skill*>::selectDown();
  updateDesc();
}

void SkillListView::updateDesc() {
  const Skill* skill = getSelectedObject();
  _descLabel->setString(skill ? skill->getDesc() : "Nothing here yet.");
  _descLabel->setTextColor(skill ? colorscheme::kWhite : colorscheme::kGrey);
}

void SkillListView::showSkillsByType(Skill::Type skillType) {
  // Show player skills in SkillListView.
  setObjects(_pauseMenu->getPlayer()->getSkillBook()[skillType]);
  updateDesc();
}

}  // namespace requiem
