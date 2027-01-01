// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "CollectItemObjective.h"

#include "scene/GameScene.h"
#include "scene/SceneManager.h"

using namespace std;

namespace requiem {

bool CollectItemObjective::isCompleted() const {
  return getCurrentAmount() >= _amount;
}

int CollectItemObjective::getCurrentAmount() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  return gmMgr->getPlayer()->getItemAmount(_itemJsonFilePath);
}

}  // namespace requiem
