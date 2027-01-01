// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "StatsPane.h"

#include "Assets.h"
#include "character/Player.h"
#include "ui/Colorscheme.h"
#include "ui/pause_menu/PauseMenu.h"
#include "util/AxUtil.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

const string kStatsPaneBg = kPauseMenuDir / "stats_bg_13_rows.png";

// The player remembers his name at the end of this quest.
constexpr char kNameRememberedQuest[] = "Data/quest/main/01_a_near_escape.json";
constexpr char kUnknownName[] = "???";

}  // namespace

StatsPane::StatsPane(PauseMenu* pauseMenu)
    : AbstractPane{pauseMenu, TableLayout::create()},  // install TableLayout to base class
      _background{ui::ImageView::create(kStatsPaneBg)},
      _name{Label::createWithTTF("Player", string{kRegularFont}, kRegularFontSize)},
      _level{Label::createWithTTF("Level 1", string{kRegularFont}, kRegularFontSize)},
      _health{Label::createWithTTF("100 / 100", string{kRegularFont}, kRegularFontSize)},
      _magicka{Label::createWithTTF("100 / 100", string{kRegularFont}, kRegularFontSize)},
      _stamina{Label::createWithTTF("100 / 100", string{kRegularFont}, kRegularFontSize)},
      _attack{Label::createWithTTF("10", string{kRegularFont}, kRegularFontSize)},
      _defense{Label::createWithTTF("0", string{kRegularFont}, kRegularFontSize)},
      _attackRange{Label::createWithTTF("5", string{kRegularFont}, kRegularFontSize)},
      _attackSpeed{Label::createWithTTF("10", string{kRegularFont}, kRegularFontSize)},
      _moveSpeed{Label::createWithTTF("100", string{kRegularFont}, kRegularFontSize)},
      _jumpHeight{Label::createWithTTF("100", string{kRegularFont}, kRegularFontSize)},
      _str{Label::createWithTTF("5", string{kRegularFont}, kRegularFontSize)},
      _dex{Label::createWithTTF("5", string{kRegularFont}, kRegularFontSize)},
      _int{Label::createWithTTF("5", string{kRegularFont}, kRegularFontSize)},
      _luk{Label::createWithTTF("5", string{kRegularFont}, kRegularFontSize)} {
  // AbstractPane::_layout is a ax::ui::Layout,
  // but we know it's a TableLayout in StatsPane
  TableLayout* layout = dynamic_cast<TableLayout*>(_layout);

  layout->setAnchorPoint({0, 1}); // Make top-left (0, 0)
  ax_util::setAliasTexParameters(_background);
  layout->addChild(_background);
  layout->setTableWidth(_background->getContentSize().width);
  layout->setRowHeight(_kRowHeight);

  // Add name and level label at the top.
  layout->addChild(_name);
  layout->align(TableLayout::Alignment::LEFT)->padLeft(_kPadLeft)->padBottom(15.0f);
  _level->setTextColor(colorscheme::kRed);
  layout->addChild(_level);
  layout->align(TableLayout::Alignment::RIGHT)->padRight(_kPadRight)->padBottom(15.0f);
  layout->row(2.0f);

  addEntry("HEALTH", _health);
  addEntry("MAGICKA", _magicka);
  addEntry("STAMINA", _stamina);
  layout->row(_kSectionHeight);

  addEntry("ATTACK", _attack);
  addEntry("DEFENSE", _defense);
  addEntry("ATTACK RANGE", _attackRange);
  addEntry("ATTACK SPEED", _attackSpeed);
  addEntry("MOVE SPEED", _moveSpeed);
  addEntry("JUMP HEIGHT", _jumpHeight);
  layout->row(_kSectionHeight);

  addEntry("STR", _str);
  addEntry("DEX", _dex);
  addEntry("INT", _int);
  addEntry("LUK", _luk);
}

void StatsPane::update() {
  const Player& player = *_pauseMenu->getPlayer();
  Character::Profile& profile = _pauseMenu->getPlayer()->getCharacterProfile();

  const auto quest = _pauseMenu->getPlayer()->getQuestBook().getQuest(kNameRememberedQuest);
  const bool isNameRemembered = !quest.has_value() || (*quest)->isCompleted();
  _name->setString(isNameRemembered ? profile.name : kUnknownName);
  _level->setString(string_util::format("Level %d", profile.level));
  _health->setString(string_util::format("%d / %d", profile.health, profile.fullHealth));
  _magicka->setString(string_util::format("%d / %d", profile.magicka, profile.fullMagicka));
  _stamina->setString(string_util::format("%d / %d", profile.stamina, profile.fullStamina));

  // Most of the attack comes from the weapon, so only point out what a meal adds.
  const auto& meal = player.getMeal();
  const bool isAttackBuffed = meal && (meal->bonus.physicalDamage > 0 || meal->bonus.strength > 0);
  _attack->setString(string_util::format("%d", player.getMeleeDamage()));
  _attack->setTextColor(isAttackBuffed ? colorscheme::kGold : colorscheme::kWhite);
  _defense->setString(string_util::format("%d", player.getDefense()));

  _attackRange->setString(string_util::format("%.2f", profile.attackRange));
  _attackSpeed->setString(string_util::format("%.2f", profile.attackTime));
  _moveSpeed->setString(string_util::format("%.2f", player.getMoveSpeed()));
  _moveSpeed->setTextColor(player.getMoveSpeed() > profile.moveSpeed ? colorscheme::kGold : colorscheme::kWhite);
  _jumpHeight->setString(string_util::format("%.2f", player.getJumpHeight()));
  _jumpHeight->setTextColor(player.getJumpHeight() > profile.jumpHeight ? colorscheme::kGold : colorscheme::kWhite);

  showStat(_str, profile.strength, player.getStrength());
  showStat(_dex, profile.dexterity, player.getDexterity());
  showStat(_int, profile.intelligence, player.getIntelligence());
  showStat(_luk, profile.luck, player.getLuck());
}

void StatsPane::showStat(Label* label, int base, int current) {
  label->setString(current == base ? string_util::format("%d", current)
                                   : string_util::format("%d (%+d)", current, current - base));
  label->setTextColor(current > base ? colorscheme::kGold : colorscheme::kWhite);
}

void StatsPane::handleInput() {

}

void StatsPane::addEntry(const string& title, Label* label) const {
  TableLayout* layout = dynamic_cast<TableLayout*>(_layout);

  // Create title label and disable antialiasing.
  Label* titleLabel = Label::createWithTTF(title, string{kRegularFont}, kRegularFontSize);
  titleLabel->setTextColor(colorscheme::kGrey);
  titleLabel->getFontAtlas()->setAliasTexParameters();
  label->getFontAtlas()->setAliasTexParameters();

  // Add title (the label on the LHS of the pane).
  layout->addChild(titleLabel);
  layout->align(TableLayout::Alignment::LEFT)->padLeft(_kPadLeft);

  // Add label (on the RHS of the pane)
  layout->addChild(label);
  layout->align(TableLayout::Alignment::RIGHT)->padRight(_kPadRight)->row();
}

}  // namespace requiem
