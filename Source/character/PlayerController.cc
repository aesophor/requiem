// Copyright (c) 2023-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PlayerController.h"

#include "character/Player.h"
#include "combat/CombatMotion.h"
#include "combat/ComboSystem.h"
#include "input/InputManager.h"
#include "scene/SceneManager.h"
#include "util/Logger.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kMoveLeftKey = EventKeyboard::KeyCode::KEY_LEFT_ARROW;
constexpr auto kMoveRightKey = EventKeyboard::KeyCode::KEY_RIGHT_ARROW;
constexpr auto kCrouchKey = EventKeyboard::KeyCode::KEY_DOWN_ARROW;
constexpr auto kJumpKey = EventKeyboard::KeyCode::KEY_LEFT_ALT;
constexpr auto kSheatheUnsheatheWeaponKey = EventKeyboard::KeyCode::KEY_R;
constexpr auto kDodgeKey = EventKeyboard::KeyCode::KEY_X;
constexpr auto kAttackKey = EventKeyboard::KeyCode::KEY_LEFT_CTRL;
constexpr auto kBlockKey = EventKeyboard::KeyCode::KEY_Q;
constexpr auto kInteractKey = EventKeyboard::KeyCode::KEY_E;
constexpr auto kPickupItemKey = EventKeyboard::KeyCode::KEY_Z;
constexpr auto kUsePortalKey = EventKeyboard::KeyCode::KEY_F;
constexpr auto kSwitchInteractableTargetKey = EventKeyboard::KeyCode::KEY_TAB;

}  // namespace

void PlayerController::handleInput() {
  if (shouldIgnoreInput()) {
    return;
  }

  if (_player.getInRangeInteractables().size() && IS_KEY_JUST_PRESSED(kSwitchInteractableTargetKey)) {
    Interactable* i = _player.getInRangeInteractables().front();
    _player.getInRangeInteractables().pop_front();
    _player.getInRangeInteractables().emplace_back(i);

    _player.updateInteractableHint();
    return;
  }

  if (_player.getInRangeInteractables().size() && IS_KEY_JUST_PRESSED(kInteractKey)) {
    if (auto interactable = _player.getAvailableInteractable()) {
      _player.interact(interactable);
    }
    return;
  }

  if (_player.getPortal() && IS_KEY_JUST_PRESSED(kUsePortalKey)) {
    _player.interact(_player.getPortal());
    return;
  }

  auto homeDecor = SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor();
  if (homeDecor->isAtHome() && IS_KEY_JUST_PRESSED(HomeDecor::kDecorateKey)) {
    homeDecor->startDecorating();
    return;
  }

  if (_player.getInRangeItems().size() && IS_KEY_JUST_PRESSED(kPickupItemKey)) {
    _player.pickupItem(*(_player.getInRangeItems().begin()));
  }

  if (IS_KEY_PRESSED(kCrouchKey)) {
    _player.crouch();
  } else if (_player.isCrouching()) {
    _player.getUpFromCrouching();
  }

  if (IS_KEY_PRESSED(kMoveLeftKey)) {
    _player.moveLeft();
  } else if (IS_KEY_PRESSED(kMoveRightKey)) {
    _player.moveRight();
  }

  if (IS_KEY_JUST_PRESSED(kDodgeKey)) {
    if (IS_KEY_PRESSED(kMoveLeftKey) || IS_KEY_PRESSED(kMoveRightKey)) {
      _player.dodgeForward();
    } else {
      _player.dodgeBackward();
    }
  }

  if (IS_KEY_JUST_PRESSED(kJumpKey)) {
    _player.isCrouching() ? _player.jumpDown() : _player.jump();
  }

  if (IS_KEY_PRESSED(kBlockKey)) {
    _player.setBlocking(true);
  } else if (_player.isBlocking()) {
    _player.setBlocking(false);
  }

  if (IS_KEY_JUST_PRESSED(kAttackKey)) {
    handleAttackInput();
    return;
  }

  /*
  if (IS_KEY_JUST_PRESSED(kSheatheUnsheatheWeaponKey)) {
    handleSheatheUnsheatheWeaponInput();
  }
  */

  handleHotkeyInput();
}

bool PlayerController::shouldIgnoreInput() const {
  return _player.isSetToKill() ||
         _player.isAttacking() ||
         _player.isUsingSkill();
}

void PlayerController::handleAttackInput() {
  if (!_player.getEquipmentSlots()[Equipment::Type::WEAPON]) {
    _player.attack();
    return;
  }

  const optional<Character::State> attackState = _player.getCombatSystem().determineNextAttackState();
  if (!attackState.has_value()) {
    _player.attack();
    return;
  }
  
  if (!handleCombatMotion(_player, *attackState)) {
    VGLOG(LOG_ERR, "Failed to handle combat motion, character: [%s], attackState: [%d]",
          _player.getCharacterProfile().jsonFilePath.c_str(), *attackState);
  }
}

void PlayerController::handleHotkeyInput() {
  auto hotkeyMgr = SceneManager::the().getCurrentScene<GameScene>()->getHotkeyManager();

  for (auto keyCode : HotkeyManager::kBindableKeys) {
    if (!IS_KEY_JUST_PRESSED(keyCode)) {
      continue;
    }

    shared_ptr<Keybindable> action = hotkeyMgr->getHotkeyAction(keyCode);
    if (!action) {
      hotkeyMgr->clearHotkeyAction(keyCode);
      continue;
    }
    if (auto skill = dynamic_pointer_cast<Skill>(action)) {
      _player.activateSkill(skill.get());
    }
    if (auto consumable = dynamic_pointer_cast<Consumable>(action)) {
      _player.useItem(consumable.get());
    }
  }
}

}  // namespace requiem
