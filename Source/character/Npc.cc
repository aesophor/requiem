// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Npc.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

#include "Assets.h"
#include "CallbackManager.h"
#include "Constants.h"
#include "character/Player.h"
#include "gameplay/InGameTime.h"
#include "item/Item.h"
#include "quest/KillTargetObjective.h"
#include "quest/CollectItemObjective.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"
#include "ui/gift/GiftWindow.h"
#include "ui/trade/TradeWindow.h"
#include "util/B2BodyBuilder.h"
#include "util/JsonUtil.h"
#include "util/RandUtil.h"
#include "util/StringUtil.h"

namespace fs = std::filesystem;
using namespace std;
using namespace requiem::assets;
using namespace requiem::category_bits;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kAllyBodyCategoryBits = kNpc;
constexpr auto kAllyBodyMaskBits = kFeet | kEnemy | kMeleeWeapon | kPivotMarker | kProjectile;
constexpr auto kAllyFeetMaskBits = kGround | kPlatform | kWall | kItem | kPortal | kInteractable;
constexpr auto kAllyWeaponMaskBits = kEnemy;

constexpr auto kEnemyBodyCategoryBits = kEnemy;
constexpr auto kEnemyBodyMaskBits = kFeet | kPlayer | kNpc | kMeleeWeapon | kPivotMarker | kProjectile;
constexpr auto kEnemyFeetMaskBits = kGround | kPlatform | kWall | kItem | kInteractable;
constexpr auto kEnemyWeaponMaskBits = kPlayer | kNpc;

constexpr float kFadeDuration = 1.0f;
constexpr float kTurnToPlayerMinDist = .02f;

}  // namespace

Npc::Npc(const fs::path& jsonFilePath)
    : Character{jsonFilePath},
      _npcProfile{jsonFilePath},
      _dialogueTree{_npcProfile.dialogueTreeJsonFile, this},
      _disposition{_npcProfile.disposition},
      _npcController{*this},
      _isEnabled{true},
      _shouldShowDuringDawn{true},
      _shouldShowDuringDay{true},
      _shouldShowDuringDusk{true},
      _shouldShowDuringNight{true} {
  if (_npcProfile.shouldSandbox) {
    _npcController.setSandboxing(_npcProfile.shouldSandbox);
  }
}

void Npc::update(const float delta) {
  Character::update(delta);

  if (!_isShownOnMap || _isKilled) {
    return;
  }

  const b2Vec2& b2bodyPos = _body->GetPosition();

  // Sync the floating health bar with Npc's b2body if it exists.
  if (_floatingHealthBar->isVisible()) {
    const float floatingHealthBarX = b2bodyPos.x * kPpm - _floatingHealthBar->getMaxLength() / 2;
    const float floatingHealthBarY = b2bodyPos.y * kPpm + _characterProfile.bodyHeight / 2 + 10.0f;
    _floatingHealthBar->setPosition({floatingHealthBarX, floatingHealthBarY});
    _floatingHealthBar->update(delta);
  }

  // Sync the hint bubble fx sprite with Npc's b2body if it exists.
  if (_hintBubbleFxSprite) {
    const float hintBubbleX = b2bodyPos.x * kPpm;
    const float hintBubbleY = b2bodyPos.y * kPpm + kHintBubbleFxSpriteOffsetY;
    _hintBubbleFxSprite->setPosition(hintBubbleX, hintBubbleY);
  }

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  if (gmMgr->areNpcsAllowedToAct()) {
    act(delta);
  }
  if (!_isShownOnMap) {  // act() may remove this Npc from the map.
    return;
  }

  updatePresence(delta);
}

bool Npc::showOnMap(float x, float y) {
  if (!Character::showOnMap(x, y)) {
    return false;
  }

  // Construct b2Body and b2Fixtures.
  // The category/mask bits of each fixture are set in Npc::setDisposition()
  // based on the disposition of this npc.
  defineBody(b2BodyType::b2_dynamicBody, x, y);
  setDisposition(_disposition);

  // Load sprites, spritesheets, and animations, and then add them to GameMapManager layer.
  defineTexture(_characterProfile.textureResDirPath, x, y);

  _floatingHealthBar = make_unique<StatusBar>(kBarLeftPadding, kBarRightPadding, kHealthBar, 45.0f, 5.0f);
  _floatingHealthBar->setVisible(false);

  _node->setVisible(true);
  _isEnabled = true;
  _isPresenceInitialized = false;
  _opacity = 1.0f;

  _node->removeAllChildren();
  _node->addChild(_bodySpritesheet, z_order::kNpcBody);
  _node->addChild(_floatingHealthBar->getLayout(), z_order::kHud);

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  ax_util::addChildWithParentCameraMask(gmMgr->getLayer(), _node, z_order::kNpcBody);

  return true;
}

bool Npc::removeFromMap() {
  if (!Character::removeFromMap()) {
    return false;
  }

  _npcController.resetNavigation();
  hideHintUI();
  _floatingHealthBar->getLayout()->removeFromParentAndCleanup(true);

  // This Npc shares its control hint with whatever else the player is standing at.
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  if (auto player = gmMgr->getPlayer()) {
    player->updateInteractableHint();
  }
  return true;
}

void Npc::defineBody(b2BodyType bodyType, float x, float y,
                     short bodyCategoryBits, short bodyMaskBits,
                     short feetMaskBits, short weaponMaskBits) {
  Character::defineBody(bodyType, x, y,
                        bodyCategoryBits,
                        bodyMaskBits,
                        feetMaskBits,
                        weaponMaskBits);

  float scaleFactor = Director::getInstance()->getContentScaleFactor();
  float sideLength = std::max(_characterProfile.bodyWidth, _characterProfile.bodyHeight) * 1.2;
  b2Vec2 vertices[] = {
    {-sideLength / scaleFactor,  sideLength / scaleFactor},
    { sideLength / scaleFactor,  sideLength / scaleFactor},
    {-sideLength / scaleFactor, -sideLength / scaleFactor},
    { sideLength / scaleFactor, -sideLength / scaleFactor}
  };

  // Besides the original fixtures created in Character::defineBody(),
  // create one extra fixture which can collide with player's feetFixture,
  // but make it a sensor. This is the interactable area of this Npc.
  B2BodyBuilder bodyBuilder{_body};
  bodyBuilder.newPolygonFixture(vertices, 4, kPpm)
    .categoryBits(kInteractable)
    .maskBits(kFeet)
    .setSensor(true)
    .setUserData(static_cast<Interactable*>(this))
    .buildFixture();
}

void Npc::import(const fs::path& jsonFilePath) {
  Character::import(jsonFilePath);
  _npcProfile = Npc::Profile{jsonFilePath};
}

void Npc::onSetToKill() {
  Character::onSetToKill();

  if (!_npcProfile.isRespawnable) {
    auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
    gmMgr->setNpcAllowedToSpawn(_characterProfile.jsonFilePath, false);
  }

  dropItems();
}

void Npc::onKilled() {
  Character::onKilled();

  _npcController.resetNavigation();
  _floatingHealthBar->setVisible(false);

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  gmMgr->getGameMap()->onCharacterKilled(this);
}

void Npc::beforeMapChanged() {
  Character::beforeMapChanged();
  _npcController.clearMoveDest();
  _npcController.resetNavigation();

  recoverFromKnockout();
  if (_isKilled && _party && !_shouldRetainBodyIfKilled) {
    _party->dismiss(this, /*addToMap=*/false);
  }
}

void Npc::recoverFromKnockout() {
  // Those who retain their bodies are resurrected by the cmds of a boss fight.
  if (_isSetToKill && _party && _npcProfile.isEssential && !_shouldRetainBodyIfKilled) {
    resurrect();
  }
}

bool Npc::inflictDamage(Character* target, int damage) {
  const bool wasSetToKill = target && target->isSetToKill();
  if (!Character::inflictDamage(target, damage)) {
    VGLOG(LOG_ERR, "Failed to inflict damage to target: [%p].", target);
    return false;
  }

  // If this Npc is in the player's party, and this Npc kills an enemy,
  // then update player's quests with KillTargetObjective.
  if (_disposition == Npc::Disposition::ALLY && !wasSetToKill && target->isSetToKill() && _party) {
    auto player = dynamic_cast<Player*>(_party->getLeader());
    if (player) {
      player->updateKillTargetObjectives(target);
    }
  }

  return true;
}

bool Npc::receiveDamage(Character* source, int damage) {
  constexpr float kAllyNumSecCantMove = 5.0f;
  if (_disposition == Npc::Disposition::ALLY && !Character::receiveDamage(source, damage, kAllyNumSecCantMove)) {
    VGLOG(LOG_ERR, "Failed to receive damage from source: [%p].", source);
    return false;
  } else if (!Character::receiveDamage(source, damage)) {
    VGLOG(LOG_ERR, "Failed to receive damage from source: [%p].", source);
    return false;
  }

  _isAlerted = true;

  if (!source) {
    _isInvincible = true;
    runAfter([this](const CallbackManager::CallbackId){
      _isInvincible = false;
    }, 1.0f);
  }

  if (_isSetToKill && source) {
    source->addExp(_characterProfile.exp);
  }

  _floatingHealthBar->setVisible(true);
  _floatingHealthBar->update(_characterProfile.health, _characterProfile.fullHealth);

  return true;
}

void Npc::interact(Interactable* target) {
  if (_isSetToKill || _isKilled) {
    return;
  }

  if (dynamic_cast<GameMap::Portal*>(target)) {
    return;
  }

  Character::interact(target);
}

void Npc::onInteract(Character*) {
  if (_isSetToKill || _isKilled) {
    return;
  }

  // Don't reload the dialogue tree while one of its nodes is executing its cmds.
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  auto subtitles = dialogueMgr->getSubtitles();
  if (dialogueMgr->getTargetNpc() == this && subtitles->isOngoing() && !subtitles->isTransitioning()) {
    return;
  }

  updateDialogueTreeIfNeeded();
  if (_dialogueTree.isEmpty()) {
    return;
  }

  beginDialogue();
}

bool Npc::willInteractOnContact() const {
  return false;
}

void Npc::showHintUI() {
  if (_isSetToKill || _isKilled) {
    return;
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  if (dialogueMgr->getSubtitles()->isOngoing()) {
    return;
  }

  const optional<string> latestDialogueTreeJsonFilePath = dialogueMgr->getLatestNpcDialogueTree(_characterProfile.jsonFilePath);
  if (latestDialogueTreeJsonFilePath.has_value() && latestDialogueTreeJsonFilePath.value().empty()) {
    return;
  }

  if (!latestDialogueTreeJsonFilePath.has_value() && _dialogueTree.isEmpty()) {
    return;
  }

  createHintBubbleFx();

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->insert({EventKeyboard::KeyCode::KEY_CAPITAL_E}, "Talk");
}

void Npc::hideHintUI() {
  removeHintBubbleFx();

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->remove({EventKeyboard::KeyCode::KEY_CAPITAL_E});
}

void Npc::createHintBubbleFx() {
  if (_hintBubbleFxSprite) {
    return;
  }

  auto fxMgr = SceneManager::the().getCurrentScene<GameScene>()->getFxManager();
  _hintBubbleFxSprite = fxMgr->createHintBubbleFx(_body, "dialogue_available");
}

void Npc::removeHintBubbleFx() {
  if (!_hintBubbleFxSprite) {
    return;
  }

  auto fxMgr = SceneManager::the().getCurrentScene<GameScene>()->getFxManager();
  fxMgr->removeFx(_hintBubbleFxSprite);
  _hintBubbleFxSprite = nullptr;
}

void Npc::updatePresence(const float delta) {
  auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();
  if (shouldShowAtCurrentInGameTime(*inGameTime)) {
    enable();
  } else if (!_isPresenceInitialized || canLeave()) {
    disable();
  }

  // Nobody fades while the map is being entered.
  const float targetOpacity = _isEnabled ? 1.0f : 0.0f;
  if (_isPresenceInitialized && _opacity == targetOpacity) {
    return;
  }

  const float maxChange = _isPresenceInitialized ? delta / kFadeDuration : 1.0f;
  _opacity += std::clamp(targetOpacity - _opacity, -maxChange, maxChange);
  _isPresenceInitialized = true;

  _bodySprite->setOpacity(static_cast<uint8_t>(_opacity * 255));
  _node->setVisible(_opacity > 0.0f);
}

bool Npc::canLeave() const {
  if (_lockedOnTarget) {
    return false;
  }

  // Trading and choosing a gift are parts of a dialogue too.
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  return scene->getDialogueManager()->getTargetNpc() != this ||
         (!scene->getDialogueManager()->getSubtitles()->isOngoing() && scene->getWindowManager()->isEmpty());
}

void Npc::enable() {
  if (_isEnabled) {
    return;
  }
  _body->SetEnabled(true);
  _isEnabled = true;
}

void Npc::disable() {
  if (!_isEnabled) {
    return;
  }
  _body->SetEnabled(false);
  _floatingHealthBar->setVisible(false);
  _isEnabled = false;
}

void Npc::onTouchingPivotMarker() {
  _npcController.reverseDirection();
  _npcController.ensureMinMoveDuration(1.5f);
}

void Npc::dropItems() {
  // Decide which items to drop from this NPC.
  vector<pair<string, int>> itemsToDrop;
  for (const auto& i : _npcProfile.droppedItems) {
    const fs::path& itemJsonFilePath = i.first;
    const float dropChance = i.second.chance;
    const float randChance = rand_util::randInt(0, 100);

    if (randChance <= dropChance) {
      const int amount = rand_util::randInt(i.second.minAmount, i.second.maxAmount);
      itemsToDrop.emplace_back(itemJsonFilePath, amount);
    }
  }

  // We'll use a callback to drop items since creating fixtures during collision callback
  // will cause the game to crash. Ref: https://github.com/libgdx/libgdx/issues/2730
  runAfter([this, items = std::move(itemsToDrop)](const CallbackManager::CallbackId) {
    auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
    gmMgr->getGameMap()->createItems(items, _killedPos.x * kPpm, _killedPos.y * kPpm);
  }, 0.1f);
}

void Npc::updateDialogueTreeIfNeeded() {
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  const optional<string> latestDialogueTreeJsonFilePath = dialogueMgr->getLatestNpcDialogueTree(_characterProfile.jsonFilePath);
  if (!latestDialogueTreeJsonFilePath.has_value()) {
    return;
  }

  if (latestDialogueTreeJsonFilePath.value().empty()) {
    VGLOG(LOG_INFO, "Clear dialogue tree, character: [%s]", _characterProfile.jsonFilePath.c_str());
    _dialogueTree.clear();
  } else {
    VGLOG(LOG_INFO, "Loading dialogue tree from file: [%s], character: [%s]",
          latestDialogueTreeJsonFilePath->c_str(), _characterProfile.jsonFilePath.c_str());
    _dialogueTree.clear();
    _dialogueTree.import(latestDialogueTreeJsonFilePath.value());
  }
}

void Npc::onDialogueBegin() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    VGLOG(LOG_ERR, "Failed to get player");
    return;
  }
  for (auto interactable : player->getInRangeInteractables()) {
    interactable->hideHintUI();
  }

  showHintUI();

  // Look at the player.
  _wasFacingRightBeforeDialogue.reset();
  if (_npcProfile.canTurnAround && _body && player->getBody()) {
    const float dx = player->getBody()->GetPosition().x - _body->GetPosition().x;
    if (std::abs(dx) > kTurnToPlayerMinDist) {
      _wasFacingRightBeforeDialogue = isFacingRight();
      setFacingRight(dx > 0);
    }
  }

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->setVisible(false);
}

void Npc::onDialogueEnd() {
  // Go back to what this npc was doing. Those who follow or attack the player turn around on their own.
  if (_wasFacingRightBeforeDialogue && !_party && _disposition != Npc::Disposition::ENEMY) {
    setFacingRight(*_wasFacingRightBeforeDialogue);
  }
  _wasFacingRightBeforeDialogue.reset();

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto player = gmMgr->getPlayer();
  if (!player) {
    VGLOG(LOG_ERR, "Failed to get player");
    return;
  }
  // The dialogue may have cleared this Npc's dialogue tree, so refresh its own hint too.
  if (player->getInRangeInteractables().size()) {
    hideHintUI();
    player->updateInteractableHint();
  }

  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->setVisible(true);
}

void Npc::beginDialogue() {
  onDialogueBegin();

  if (!_npcProfile.friendshipId.empty()) {
    SceneManager::the().getCurrentScene<GameScene>()->getFriendship()->onTalkedTo(_npcProfile.friendshipId);
  }

  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  dialogueMgr->setTargetNpc(this);
  _dialogueTree.resetCurrentNode();
  for (const auto& line : _dialogueTree.getGreetingLines()) {
    dialogueMgr->getSubtitles()->addSubtitle(line);
  }
  dialogueMgr->getSubtitles()->beginSubtitles();
}

void Npc::beginTrade() {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  auto wm = SceneManager::the().getCurrentScene<GameScene>()->getWindowManager();

  wm->push(std::make_unique<TradeWindow>(/*buyer=*/gmMgr->getPlayer(), /*seller=*/this));
}

void Npc::beginGiving() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  auto friendship = scene->getFriendship();
  const string& id = _npcProfile.friendshipId;

  if (friendship->hasGiftedToday(id)) {
    scene->getDialogueManager()->endWithReply(friendship->getAlreadyGivenReply(id));
    return;
  }

  scene->getDialogueManager()->getDialogueMenu()->getLayer()->setVisible(false);
  scene->getWindowManager()->push(std::make_unique<GiftWindow>(scene->getGameMapManager()->getPlayer(), this));
}

bool Npc::isPlayerLeaderOfParty() const {
  return _party ? dynamic_cast<Player*>(_party->getLeader()) != nullptr : false;
}

bool Npc::isWaitingForPlayer() const {
  if (!_party) {
    return false;
  }

  return isPlayerLeaderOfParty() &&
    _party->getWaitingMemberLocationInfo(_characterProfile.jsonFilePath).has_value();
}

bool Npc::isWaitingForPartyLeader() const {
  if (!_party) {
    return false;
  }

  return _party->getWaitingMemberLocationInfo(_characterProfile.jsonFilePath).has_value();
}

void Npc::setDisposition(Npc::Disposition disposition) {
  _disposition = disposition;

  switch (disposition) {
    case Npc::Disposition::ALLY:
      DynamicActor::setCategoryBits(_fixtures[FixtureType::BODY], kAllyBodyCategoryBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::BODY], kAllyBodyMaskBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::FEET], kAllyFeetMaskBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::WEAPON], kAllyWeaponMaskBits);
      break;
    case Npc::Disposition::ENEMY:
      DynamicActor::setCategoryBits(_fixtures[FixtureType::BODY], kEnemyBodyCategoryBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::BODY], kEnemyBodyMaskBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::FEET], kEnemyFeetMaskBits);
      DynamicActor::setMaskBits(_fixtures[FixtureType::WEAPON], kEnemyWeaponMaskBits);
      break;
    default:
      VGLOG(LOG_ERR, "Invalid disposition for user: %s", _characterProfile.name.c_str());
      break;
  }
}

bool Npc::shouldShowAtCurrentInGameTime(const InGameTime& inGameTime) const {
  if (_party) {
    return !_party->isGuestLeaving(_characterProfile.jsonFilePath);
  }

  const auto storyFlags = SceneManager::the().getCurrentScene<GameScene>()->getStoryFlags();
  if (_routine.has_value() && storyFlags->evaluate(_routine->condition)) {
    const int hour = inGameTime.getHour();
    return _routine->beginHour <= _routine->endHour ? hour >= _routine->beginHour && hour < _routine->endHour
                                                    : hour >= _routine->beginHour || hour < _routine->endHour;
  }

  if (!_shouldShowDuringDawn && inGameTime.isDawn()) {
    return false;
  }
  if (!_shouldShowDuringDay && inGameTime.isDay()) {
    return false;
  }
  if (!_shouldShowDuringDusk && inGameTime.isDusk()) {
    return false;
  }
  if (!_shouldShowDuringNight && inGameTime.isNight()) {
    return false;
  }

  return true;
}

Npc::Profile::Profile(const fs::path& jsonFilePath) {
  rapidjson::Document json = json_util::loadFromFile(jsonFilePath);

  const auto& droppedItemsMap = json["droppedItems"].GetObject();
  if (!droppedItemsMap.ObjectEmpty()) {
    for (const auto& keyValue : droppedItemsMap) {
      const auto& droppedItemDataJson = keyValue.value.GetObject();

      DroppedItemData droppedItemData;
      droppedItemData.chance = droppedItemDataJson["chance"].GetInt();
      droppedItemData.minAmount = droppedItemDataJson["minAmount"].GetInt();
      droppedItemData.maxAmount = droppedItemDataJson["maxAmount"].GetInt();

      droppedItems.insert({keyValue.name.GetString(), droppedItemData});
    }
  }

  dialogueTreeJsonFile = json["dialogueTree"].GetString();
  if (json.HasMember("friendship")) {
    friendshipId = json["friendship"]["id"].GetString();
  }
  disposition = static_cast<Npc::Disposition>(json["disposition"].GetInt());
  isRespawnable = json["isRespawnable"].GetBool();
  isEssential = json_util::extract<bool>(json, "isEssential", false);
  isRecruitable = json["isRecruitable"].GetBool();
  isTradable = json["isTradable"].GetBool();
  shouldSandbox = json["shouldSandbox"].GetBool();
  canTurnAround = json_util::extract<bool>(json, "canTurnAround", true);
}

}  // namespace requiem
