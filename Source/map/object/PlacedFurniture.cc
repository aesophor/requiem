// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PlacedFurniture.h"

#include "Constants.h"
#include "character/Player.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/AxUtil.h"
#include "util/B2BodyBuilder.h"

using namespace std;
using namespace requiem::category_bits;
USING_NS_AX;

namespace requiem {

namespace {

constexpr int kNumAnimations = 0;
constexpr int kNumFixtures = 1;

}  // namespace

PlacedFurniture::PlacedFurniture(const string& itemJsonFilePath)
    : DynamicActor{kNumAnimations, kNumFixtures},
      _furniture{itemJsonFilePath} {
  _bodySprite = Sprite::create(_furniture.getSpritePath().native());
  _bodySprite->getTexture()->setAliasTexParameters();
  _bodySprite->setAnchorPoint({0, 0});
  _node->addChild(_bodySprite);
}

bool PlacedFurniture::showOnMap(float x, float y) {
  if (_isShownOnMap) {
    return false;
  }

  _isShownOnMap = true;
  setPosition(x, y);

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  ax_util::addChildWithParentCameraMask(gmMgr->getLayer(), _node, z_order::kFloorFurniture);
  return true;
}

void PlacedFurniture::setPosition(float x, float y) {
  _bodySprite->setPosition(x, y);
}

void PlacedFurniture::createBody(float floorY) {
  if (_body || _furniture.getFurnitureProfile().interactCmds.empty()) {
    return;
  }

  // Characters notice things with their feet, so reach down to the floor even from the wall.
  const Vec2& pos = _bodySprite->getPosition();
  const Size size = getSize();
  const float height = pos.y + size.height - floorY;

  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  B2BodyBuilder bodyBuilder(gmMgr->getWorld());

  _body = bodyBuilder.type(b2BodyType::b2_staticBody)
    .position(pos.x + size.width / 2, floorY + height / 2, kPpm)
    .buildBody();

  _fixtures[0] = bodyBuilder.newRectangleFixture(size.width / 2, height / 2, kPpm)
    .categoryBits(kInteractable)
    .maskBits(kFeet)
    .setSensor(true)
    .setUserData(static_cast<Interactable*>(this))
    .buildFixture();
}

void PlacedFurniture::setFlipped(bool isFlipped) {
  _bodySprite->setFlippedX(isFlipped);
}

void PlacedFurniture::setZOrder(int zOrder) {
  // Unlike setLocalZOrder(), this also puts it in front of those with the same z-order.
  if (auto parent = _node->getParent()) {
    parent->reorderChild(_node, zOrder);
  }
}

Size PlacedFurniture::getSize() const {
  return _bodySprite->getContentSize();
}

void PlacedFurniture::onInteract(Character* user) {
  if (!dynamic_cast<Player*>(user)) {
    return;
  }

  auto console = SceneManager::the().getCurrentScene<GameScene>()->getConsole();
  for (const auto& cmd : _furniture.getFurnitureProfile().interactCmds) {
    console->executeCmd(cmd);
  }
}

void PlacedFurniture::showHintUI() {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->insert({EventKeyboard::KeyCode::KEY_CAPITAL_E}, _furniture.getFurnitureProfile().interactHint);
}

void PlacedFurniture::hideHintUI() {
  auto controlHints = SceneManager::the().getCurrentScene<GameScene>()->getControlHints();
  controlHints->remove({EventKeyboard::KeyCode::KEY_CAPITAL_E});
}

}  // namespace requiem
