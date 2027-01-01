// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "RestManager.h"

#include <axmol.h>

#include "character/Npc.h"
#include "character/Player.h"
#include "gameplay/GameState.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Shade.h"
#include "util/StringUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr char kHomeQuest[] = "Data/quest/main/04_a_place_to_stay.json";
constexpr int kHomeQuestSleepStage = 1;

}  // namespace

bool RestManager::sleepAtHome(const bool shouldSave) {
  auto advanceTime = []() {
    auto inGameTime = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime();
    inGameTime->fastForward(1);  // at exactly kWakeUpHour, sleep until the next morning
    inGameTime->fastForwardTo(kWakeUpHour, 0, 0);
  };

  auto onAwake = [this, shouldSave]() {
    completeFirstNightAtHome();

    auto scene = SceneManager::the().getCurrentScene<GameScene>();
    scene->getNotifications()->show(string_util::format("You slept well. It is day %d.",
                                                        scene->getInGameTime()->getDay()));
    if (shouldSave) {
      const bool isSaved = GameState(GameState::kQuickSaveFilePath).save();
      scene->getNotifications()->show(isSaved ? "Game saved." : "The game can't be saved.");
    }
  };

  return sleep(advanceTime, onAwake);
}

bool RestManager::restAtInn() {
  auto advanceTime = []() {
    SceneManager::the().getCurrentScene<GameScene>()->getInGameTime()->fastForward(kInnRestHours * 60 * 60);
  };

  auto onAwake = []() {
    SceneManager::the().getCurrentScene<GameScene>()->getNotifications()->show("You awaken feeling well rested.");
  };

  return sleep(advanceTime, onAwake);
}

bool RestManager::restUntilEvening() {
  return fadeOutAndIn([this]() {
    auto scene = SceneManager::the().getCurrentScene<GameScene>();
    // The evening may have come during the fade. Don't rest until tomorrow's.
    if (isBeforeEvening()) {
      scene->getInGameTime()->fastForwardTo(kEveningHour, 0, 0);
    }
    scene->getNotifications()->show("It is evening.");
  });
}

bool RestManager::isBeforeEvening() const {
  const int hour = SceneManager::the().getCurrentScene<GameScene>()->getInGameTime()->getHour();
  return hour >= InGameTime::kDawnBeginHour && hour < kEveningHour;
}

bool RestManager::sleep(const function<void ()>& advanceTime, const function<void ()>& onAwake) {
  return fadeOutAndIn([this, advanceTime, onAwake]() {
    advanceTime();
    onPlayerSlept();
    onAwake();
  });
}

bool RestManager::fadeOutAndIn(const function<void ()>& whileDark) {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  auto player = scene->getGameMapManager()->getPlayer();
  auto shade = scene->getShade()->getImageView();

  // The shade is also busy while entering another map.
  if (_isResting || !player || player->isSetToKill() || shade->getNumberOfRunningActions() > 0) {
    return false;
  }

  _isResting = true;
  shade->runAction(Sequence::create(
      FadeIn::create(Shade::kFadeInSec * 3),
      CallFunc::create(whileDark),
      FadeOut::create(Shade::kFadeOutSec * 3),
      CallFunc::create([this]() { _isResting = false; }),
      nullptr
  ));
  return true;
}

void RestManager::onPlayerSlept() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  auto player = scene->getGameMapManager()->getPlayer();
  player->clearMeal();
  scene->getHud()->updateMeal();
  player->restoreFully();

  player->getParty()->sendGuestBack();
  for (auto ally : player->getAllies()) {
    if (auto npc = dynamic_cast<Npc*>(ally)) {
      npc->recoverFromKnockout();
    }
  }
}

void RestManager::completeFirstNightAtHome() {
  auto player = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer();
  for (const auto quest : player->getQuestBook().getInProgressQuests()) {
    if (quest->getQuestProfile().jsonFilePath == kHomeQuest && quest->getCurrentStageIdx() == kHomeQuestSleepStage) {
      player->getQuestBook().setStage(quest, kHomeQuestSleepStage + 1);
      return;
    }
  }
}

}  // namespace requiem
