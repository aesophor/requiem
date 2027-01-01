// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Hud.h"

#include <algorithm>
#include <cmath>

#include "Assets.h"
#include "Constants.h"
#include "character/Player.h"
#include "item/Equipment.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/TextShadow.h"
#include "util/AxUtil.h"

#define HUD_X 75
#define HUD_Y ax::Director::getInstance()->getWinSize().height - 40

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kDescBgX = .0f;
constexpr float kDescBgY = -25.0f;
constexpr float kDescGap = 3.0f;
constexpr float kMealNameOffsetX = 16.0f;
constexpr float kDescPadding = 5.0f;
constexpr float kWeaponIconScale = 2.0f;

// Stretch the strip behind a label so that longer texts fit in.
void fitDescBg(ui::ImageView* descBg, const Label* label, const float textOffsetX) {
  const float defaultWidth = descBg->getContentSize().width;
  const float width = std::max(defaultWidth, std::ceil(textOffsetX + label->getContentSize().width + kDescPadding));
  descBg->setScaleX(width / defaultWidth);
}

}  // namespace

Hud::Hud()
    : _layer{Layer::create()},
      _healthBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kHealthBar, _kBarLength)},
      _magickaBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kMagickaBar, _kBarLength)},
      _staminaBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kStaminaBar, _kBarLength)},
      _equippedWeaponBg{ui::ImageView::create(string{kEquippedWeaponBg})},
      _equippedWeapon{ui::ImageView::create()},
      _equippedWeaponDescBg{ui::ImageView::create(string{kEquippedWeaponDescBg})},
      _equippedWeaponDesc{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)},
      _mealDescBg{ui::ImageView::create(string{kEquippedWeaponDescBg})},
      _mealIcon{ui::ImageView::create(string{kMealIcon})},
      _mealName{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  _equippedWeaponBg->setPosition({-20, -15});
  _equippedWeaponDescBg->setAnchorPoint({0, .5f});
  _equippedWeaponDescBg->setPosition({kDescBgX, kDescBgY});
  _equippedWeaponDescBg->setVisible(false);
  for (auto image : {_equippedWeaponBg, _equippedWeaponDescBg, _mealDescBg}) {
    ax_util::setAliasTexParameters(image);
  }

  _equippedWeaponDesc->getFontAtlas()->setAliasTexParameters();
  text_shadow::add(_equippedWeaponDesc);
  _equippedWeaponDesc->setAnchorPoint({0, 0});
  _equippedWeaponDesc->setPosition({5.0f, -30.f});

  _mealDescBg->setAnchorPoint({0, .5f});
  _mealDescBg->setVisible(false);
  _mealIcon->setVisible(false);
  ax_util::setAliasTexParameters(_mealIcon);

  _mealName->getFontAtlas()->setAliasTexParameters();
  text_shadow::add(_mealName);
  _mealName->setAnchorPoint({0, 0});

  _magickaBar->getLayout()->setPositionY(_magickaBar->getLayout()->getPositionY() - 6.0f);
  _staminaBar->getLayout()->setPositionY(_staminaBar->getLayout()->getPositionY() - 12.0f);

  _layer->setPosition(HUD_X, HUD_Y);
  _layer->addChild(_equippedWeaponBg);
  _layer->addChild(_equippedWeapon);
  _layer->addChild(_healthBar->getLayout());
  _layer->addChild(_magickaBar->getLayout());
  _layer->addChild(_staminaBar->getLayout());
  _layer->addChild(_equippedWeaponDescBg);
  _layer->addChild(_equippedWeaponDesc);
  _layer->addChild(_mealDescBg);
  _layer->addChild(_mealIcon);
  _layer->addChild(_mealName);
}

void Hud::updateEquippedWeapon() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Equipment* weapon = gmMgr->getPlayer()->getEquipmentSlots()[Equipment::Type::WEAPON];

  if (weapon) {
    // Replace weapon icon
    _equippedWeapon->loadTexture(weapon->getIconPath().native());
    _equippedWeapon->setPosition(_equippedWeaponBg->getPosition());
    _equippedWeapon->setScale(kWeaponIconScale);
    ax_util::setAliasTexParameters(_equippedWeapon);
    // Update weapon desc label
    _equippedWeaponDesc->setString(weapon->getItemProfile().name);
  } else {
    _equippedWeapon->loadTexture(string{assets::kEmptyImage});
    _equippedWeaponDesc->setString("");
  }
  _equippedWeaponDescBg->setVisible(weapon);
  fitDescBg(_equippedWeaponDescBg, _equippedWeaponDesc, kDescPadding);
  updateMeal();  // it's next to the weapon
}

void Hud::updateStatusBars() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Character::Profile& profile = gmMgr->getPlayer()->getCharacterProfile();

  // The dead still regenerate until they're done falling.
  const int health = gmMgr->getPlayer()->isSetToKill() ? 0 : profile.health;
  _healthBar->update(health, profile.fullHealth);
  _magickaBar->update(profile.magicka, profile.fullMagicka);
  _staminaBar->update(profile.stamina, profile.fullStamina);
}

void Hud::updateMeal() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  const auto& meal = gmMgr->getPlayer()->getMeal();

  _mealIcon->setVisible(meal.has_value());
  _mealDescBg->setVisible(meal.has_value());
  _mealName->setString(meal ? meal->name : "");

  // Next to the name of the weapon, if there's one.
  const float weaponWidth = _equippedWeaponDescBg->getContentSize().width * _equippedWeaponDescBg->getScaleX();
  const float x = _equippedWeaponDescBg->isVisible() ? std::round(weaponWidth) + kDescGap : kDescBgX;
  _mealDescBg->setPosition({x, kDescBgY});
  _mealIcon->setPosition({x + 8.0f, kDescBgY + 1.0f});
  _mealName->setPosition({x + kMealNameOffsetX, _equippedWeaponDesc->getPositionY()});
  fitDescBg(_mealDescBg, _mealName, kMealNameOffsetX);
}

}  // namespace requiem
