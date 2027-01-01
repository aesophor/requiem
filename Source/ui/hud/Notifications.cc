// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Notifications.h"

#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/StringUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kStartingX = 10.0f;
constexpr float kStartingY = 25.0f;
constexpr int kMaxLabelCount = 10;
constexpr uint8_t kMaxLabelLifetime = 5;

bool isTelling() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  return scene->getDialogueManager()->getSubtitles()->isOngoing();
}

// A window is drawn on top of the notifications.
bool isWindowOpen() {
  return !SceneManager::the().getCurrentScene<GameScene>()->getWindowManager()->isEmpty();
}

bool isDialogueMenuOpen() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  return scene->getDialogueManager()->getDialogueMenu()->getLayer()->isVisible();
}

// The player may type into the console at any time, and wants to see the response at once.
bool isConsoleOpen() {
  return SceneManager::the().getCurrentScene<GameScene>()->getConsole()->isVisible();
}

}  // namespace

Notifications::Notifications()
    : TimedLabelService{kStartingX, kStartingY, kMaxLabelCount, kMaxLabelLifetime, TimedLabelService::TimedLabel::kLeft} {}

void Notifications::show(const string& message, const Color4B& textColor) {
  if (!_isMuted && (isWindowOpen() || (isTelling() && !isConsoleOpen()))) {
    _heldMessages.emplace_back(message, textColor);
    return;
  }
  TimedLabelService::show(message, textColor);
}

string Notifications::toItemText(const string& itemName, const int amount) {
  return amount > 1 ? string_util::format("%s x%d", itemName.c_str(), amount) : itemName;
}

void Notifications::update(const float delta) {
  // What's already shown waits behind the window, and goes on once the window is closed.
  if (isWindowOpen()) {
    _layer->setVisible(false);
    return;
  }
  _layer->setVisible(!isDialogueMenuOpen() || isConsoleOpen());

  TimedLabelService::update(delta);

  if (_heldMessages.empty() || isTelling()) {
    return;
  }
  for (const auto& [message, textColor] : _heldMessages) {
    TimedLabelService::show(message, textColor);
  }
  _heldMessages.clear();
}

}  // namespace requiem
