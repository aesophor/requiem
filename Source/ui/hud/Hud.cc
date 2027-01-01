// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Hud.h"

#include "Assets.h"
#include "Constants.h"
#include "character/Player.h"
#include "item/Equipment.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"

#define HUD_X 75
#define HUD_Y ax::Director::getInstance()->getWinSize().height - 40

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

Hud::Hud()
    : _layer{Layer::create()},
      _healthBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kHealthBar, _kBarLength)},
      _magickaBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kMagickaBar, _kBarLength)},
      _staminaBar{make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kStaminaBar, _kBarLength)},
      _equippedWeaponBg{ui::ImageView::create(string{kEquippedWeaponBg})},
      _equippedWeapon{ui::ImageView::create()},
      _equippedWeaponDescBg{ui::ImageView::create(string{kEquippedWeaponDescBg})},
      _equippedWeaponDesc{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)},
      _mealIcon{ui::ImageView::create(string{kMealIcon})},
      _mealName{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)} {
  _equippedWeaponBg->setPosition({-20, -15});
  _equippedWeaponDescBg->setPosition({33, -25});

  _equippedWeaponDesc->getFontAtlas()->setAliasTexParameters();
  _equippedWeaponDesc->setAnchorPoint({0, 0});
  _equippedWeaponDesc->setPosition({5.0f, -30.f});

  _mealIcon->setPosition({75.0f, -24.0f});
  _mealIcon->setVisible(false);
  ax_util::setAliasTexParameters(_mealIcon);

  _mealName->getFontAtlas()->setAliasTexParameters();
  _mealName->setAnchorPoint({0, 0});
  _mealName->setPosition({83.0f, -30.0f});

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
    _equippedWeapon->setScale(1.5);
    // Update weapon desc label
    _equippedWeaponDesc->setString(weapon->getItemProfile().name);
  } else {
    _equippedWeapon->loadTexture(string{assets::kEmptyImage});
    _equippedWeaponDesc->setString("");
  }
}

void Hud::updateStatusBars() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  Character::Profile& profile = gmMgr->getPlayer()->getCharacterProfile();

  _healthBar->update(profile.health, profile.fullHealth);
  _magickaBar->update(profile.magicka, profile.fullMagicka);
  _staminaBar->update(profile.stamina, profile.fullStamina);
}

void Hud::updateMeal() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  const auto& meal = gmMgr->getPlayer()->getMeal();

  _mealIcon->setVisible(meal.has_value());
  _mealName->setString(meal ? meal->name : "");
}

}  // namespace requiem
