// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Player.h"

#include <string>
#include <utility>
#include <vector>

#include "Assets.h"
#include "Audio.h"
#include "CallbackManager.h"
#include "Constants.h"
#include "character/Party.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "skill/Skill.h"
#include "skill/ForwardSlash.h"
#include "skill/MagicalMissile.h"
#include "quest/KillTargetObjective.h"
#include "quest/InteractWithTargetObjective.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"
#include "util/CameraUtil.h"
#include "util/StringUtil.h"

namespace fs = std::filesystem;
using namespace std;
using namespace requiem::category_bits;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kPlayerBodyCategoryBits = kPlayer;
constexpr auto kPlayerBodyMaskBits = kFeet | kEnemy | kMeleeWeapon | kProjectile;
constexpr auto kPlayerFeetMaskBits = kGround | kPlatform | kWall | kItem | kNpc | kPortal | kInteractable;
constexpr auto kPlayerWeaponMaskBits = kEnemy;

// The player remembers his name at the end of this quest.
constexpr char kNameRememberedQuest[] = "Data/quest/main/01_a_near_escape.json";

constexpr char kGameOverText[] = "You died.";

// e.g. "Peach", "Peach x3" or "15 gold".
string getItemText(const Item& item, const int amount) {
  return item.isGold() ? string_util::format("%d gold", amount)
                       : Notifications::toItemText(item.getName(), amount);
}

bool isDrink(const Consumable& consumable) {
  const string id = fs::path{consumable.getItemProfile().jsonFilePath}.stem().string();
  return id == "milk" || id.ends_with("_potion");
}

}  // namespace

Player::Player(const fs::path& jsonFilePath)
    : Character{jsonFilePath},
      _playerController{*this} {
  // The player has a party (team) with no other members by default.
  _party = std::make_shared<Party>(this);
}

template <typename Action>
void Player::withoutAnnouncingItems(const Action& action) {
  const bool wasAnnouncing = std::exchange(_isAnnouncingItems, false);
  action();
  _isAnnouncingItems = wasAnnouncing;
}

void Player::update(const float delta) {
  Character::update(delta);
  updatePickupHint();
}

bool Player::showOnMap(float x, float y) {
  if (!Character::showOnMap(x, y)) {
    return false;
  }

  defineBody(b2BodyType::b2_dynamicBody, x, y,
             kPlayerBodyCategoryBits,
             kPlayerBodyMaskBits,
             kPlayerFeetMaskBits,
             kPlayerWeaponMaskBits);

  defineTexture(_characterProfile.textureResDirPath, x, y);

  _node->removeAllChildren();
  _node->addChild(_bodySpritesheet, z_order::kPlayerBody);

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  ax_util::addChildWithParentCameraMask(gmMgr->getLayer(), _node, z_order::kPlayerBody);

  return true;
}

void Player::onKilled() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto gameMap = gmMgr->getGameMap();
  const bool isGameOver = !gameMap->isInBossFight() || gameMap->isGameOverOnPlayerKilled();

  Character::onKilled();
  gameMap->onCharacterKilled(this);
  if (isGameOver) {
    auto scene = SceneManager::the().getCurrentScene<GameScene>();
    scene->getShade()->showText(kGameOverText);
    scene->setActive(false);
  }
}

bool Player::inflictDamage(Character* target, int damage) {
  const bool wasSetToKill = target && target->isSetToKill();
  if (!Character::inflictDamage(target, damage)) {
    VGLOG(LOG_ERR, "Failed to inflict damage to target: [%p].", target);
    return false;
  }

  if (!wasSetToKill && target->isSetToKill()) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show(string_util::format("Got %d exp.", target->getCharacterProfile().exp));

    updateKillTargetObjectives(target);
  }

  camera_util::shake(4, .1f);
  return true;
}

bool Player::receiveDamage(Character* source, int damage) {
  constexpr float kNumSecCantMove = 5.0f;
  if (!Character::receiveDamage(source, damage, kNumSecCantMove)) {
    VGLOG(LOG_ERR, "Failed to receive damage from source: [%p].", source);
    return false;
  }

  _isInvincible = true;
  runAfter([this](const CallbackManager::CallbackId){
    _isInvincible = false;
  }, 1.0f);

  auto hud = SceneManager::the().getCurrentScene<GameScene>()->getHud();
  hud->updateStatusBars();

  camera_util::shake(8, .1f);
  return true;
}

bool Player::addItem(shared_ptr<Item> item, int amount) {
  // `item` is moved.
  const string itemText = item ? getItemText(*item, amount) : "";
  if (!Character::addItem(std::move(item), amount)) {
    VGLOG(LOG_ERR, "Failed to add item to player.");
    return false;
  }

  if (_isAnnouncingItems) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show("Got " + itemText + ".");
  }

  _questBook.update(Quest::Objective::Type::COLLECT);
  return true;
}

bool Player::removeItem(Item* item, int amount) {
  if (!item) {
    VGLOG(LOG_ERR, "Failed to remove item from player, item: [nullptr].");
    return false;
  }

  // Gold is only ever lost by paying, e.g. for a room.
  const string message = (item->isGold() ? "Paid " : "Lost ") + getItemText(*item, amount) + ".";
  if (!Character::removeItem(item, amount)) {
    VGLOG(LOG_ERR, "Failed to remove item from player.");
    return false;
  }

  if (_isAnnouncingItems) {
    SceneManager::the().getCurrentScene<GameScene>()->getNotifications()->show(message);
  }
  return true;
}

void Player::useItem(Consumable* consumable) {
  // The item is destroyed if it's the last one.
  const char* action = isDrink(*consumable) ? "Drank" : "Ate";
  const string message = string_util::format("%s %s.", action, consumable->getName().c_str());
  SceneManager::the().getCurrentScene<GameScene>()->getNotifications()->show(message);

  withoutAnnouncingItems([&]() { Character::useItem(consumable); });
}

void Player::discardItem(Item* item, int amount) {
  const string message = "Dropped " + getItemText(*item, amount) + ".";
  withoutAnnouncingItems([&]() { Character::discardItem(item, amount); });
  SceneManager::the().getCurrentScene<GameScene>()->getNotifications()->show(message);
}

void Player::equip(Equipment* equipment, bool audio) {
  // This may unequip another one first.
  withoutAnnouncingItems([&]() { Character::equip(equipment, audio); });

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  scene->getNotifications()->show(string_util::format("Equipped %s.", equipment->getName().c_str()));
  _questBook.update(Quest::Objective::Type::COLLECT);
  scene->getHud()->updateEquippedWeapon();
}

void Player::unequip(Equipment::Type equipmentType, bool audio) {
  const Equipment* equipment = _equipmentSlots[equipmentType];
  Character::unequip(equipmentType, audio);

  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  if (equipment) {
    if (_isAnnouncingItems) {
      scene->getNotifications()->show(string_util::format("Unequipped %s.", equipment->getName().c_str()));
      _questBook.update(Quest::Objective::Type::COLLECT);
    }
  }
  scene->getHud()->updateEquippedWeapon();
}

void Player::interact(Interactable* target) {
  Character::interact(target);

  if (auto targetCharacter = dynamic_cast<Character*>(target)) {
    for (auto quest : _questBook.getInProgressQuests()) {
      auto to = dynamic_cast<InteractWithTargetObjective*>(quest->getCurrentStage().objective.get());
      if (to && to->getTargetProfileJsonFilePath() == targetCharacter->getCharacterProfile().jsonFilePath) {
        to->setCompleted(true);
      }
    }
    _questBook.update(Quest::Objective::Type::INTERACT_WITH);
  }
}

void Player::addExp(const int exp) {
  int originalLevel = _characterProfile.level;
  Character::addExp(exp);

  if (_characterProfile.level > originalLevel) {
    auto notifications = SceneManager::the().getCurrentScene<GameScene>()->getNotifications();
    notifications->show(string_util::format("Level up! You are now level %d.", _characterProfile.level),
                        colorscheme::kGold);
  }
}

void Player::handleInput() {
  _playerController.handleInput();
}

Interactable* Player::getAvailableInteractable() const {
  for (auto interactable : _inRangeInteractables) {
    if (interactable->isAvailable()) {
      return interactable;
    }
  }
  return nullptr;
}

void Player::updateInteractableHint() {
  for (auto interactable : _inRangeInteractables) {
    interactable->hideHintUI();
  }
  if (auto interactable = getAvailableInteractable()) {
    interactable->showHintUI();
  }
}

void Player::updatePickupHint() const {
  static const vector<EventKeyboard::KeyCode> kKeys = {EventKeyboard::KeyCode::KEY_CAPITAL_Z};

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  const bool isShown = controlHints->isShown(kKeys);
  if (!isShown && !_inRangeItems.empty()) {
    controlHints->insert(kKeys, "Pick up");
  } else if (isShown && _inRangeItems.empty()) {
    controlHints->remove(kKeys);
  }
}

void Player::restoreFully() {
  _characterProfile.health = _characterProfile.fullHealth;
  _characterProfile.stamina = _characterProfile.fullStamina;
  _characterProfile.magicka = _characterProfile.fullMagicka;

  auto hud = SceneManager::the().getCurrentScene<GameScene>()->getHud();
  hud->updateStatusBars();
}

bool Player::isNameKnown() {
  const auto quest = _questBook.getQuest(kNameRememberedQuest);
  return !quest.has_value() || (*quest)->isCompleted();
}

bool Player::placeFurniture(Furniture* furniture) {
  return SceneManager::the().getCurrentScene<GameScene>()->getHomeDecor()->startPlacing(*furniture);
}

void Player::updateKillTargetObjectives(Character* killedCharacter) {
  if (!killedCharacter->isSetToKill()) {
    return;
  }

  for (auto quest : _questBook.getInProgressQuests()) {
    auto ko = dynamic_cast<KillTargetObjective*>(quest->getCurrentStage().objective.get());
    if (ko && ko->getTargetProfileJsonFilePath() == killedCharacter->getCharacterProfile().jsonFilePath) {
      ko->incrementCurrentAmount();
    }
  }
  _questBook.update(Quest::Objective::Type::KILL);
}

}  // namespace requiem
