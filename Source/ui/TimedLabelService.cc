// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "TimedLabelService.h"

#include "Assets.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/TextShadow.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

bool isTelling() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  return scene->getDialogueManager()->getSubtitles()->isOngoing();
}

// A window is drawn on top of the messages.
bool isWindowOpen() {
  return !SceneManager::the().getCurrentScene<GameScene>()->getWindowManager()->isEmpty();
}

// The player may type into the console at any time, and wants to see the response at once.
bool isConsoleOpen() {
  return SceneManager::the().getCurrentScene<GameScene>()->getConsole()->isVisible();
}

bool canShowNow() {
  return !isWindowOpen() && (!isTelling() || isConsoleOpen());
}

}  // namespace

TimedLabelService::TimedLabelService(const float startingX, const float startingY,
                                     const uint8_t maxLabelCount, const uint8_t labelLifetime,
                                     const TimedLabelService::TimedLabel::Alignment alignment)
    : _layer{Layer::create()},
      _kStartingX{startingX},
      _kStartingY{startingY},
      _kMaxLabelCount{maxLabelCount},
      _kLabelLifetime{labelLifetime},
      _kAlignment{alignment} {}

void TimedLabelService::update(const float delta) {
  // What's already shown waits too, and goes on afterwards.
  _layer->setVisible(canShowNow());
  if (!_layer->isVisible()) {
    return;
  }

  for (auto& notification : _labelQueue) {
    notification.timer += delta;

    if (notification.timer >= notification.lifetime) {
      notification.label->runAction(Sequence::createWithTwoActions(
        FadeOut::create(_kFadeDuration),
        CallFunc::create([this, notification]() {
          // After the label fully fades out, remove the label from _layer.
          _layer->removeChild(notification.label);
        })
      ));
      // Also remove the notification object from _labelQueue.
      auto& q = _labelQueue;
      q.erase(std::remove(q.begin(), q.end(), notification), q.end());
      break;  // the iterators are invalid now, so the others expire during the next updates
    }
  }

  if (_heldMessages.empty() || isTelling()) {
    return;
  }
  for (const auto& [message, textColor] : _heldMessages) {
    addLabel(message, textColor);
  }
  _heldMessages.clear();
}

void TimedLabelService::show(const string& message, const Color4B& textColor) {
  if (_isMuted) {
    return;
  }
  if (!canShowNow()) {
    _heldMessages.emplace_back(message, textColor);
    return;
  }
  addLabel(message, textColor);
}

void TimedLabelService::clear() {
  _heldMessages.clear();
  _labelQueue.clear();
  _layer->removeAllChildren();
}

void TimedLabelService::addLabel(const string& message, const Color4B& textColor) {
  // If the number of notifications being displayed has surpassed _kMaxLabelCount,
  // then remove the earliest notification.
  if ((int) _labelQueue.size() > _kMaxLabelCount) {
    _layer->removeChild(_labelQueue.front().label);
    _labelQueue.pop_front();
  }

  // Move previous notifications up, including those which are fading out.
  for (auto label : _layer->getChildren()) {
    label->runAction(MoveBy::create(_kMoveUpDuration, {_kDeltaX, _kDeltaY}));
  }

  // Display the new notification.
  // Note that ax::Layer::setCameraMask() can only apply the given mask to
  // the children that are in the _layer at that moment. If we create a label/sprite
  // afterwards, the mask is the default one, even if we add it as a child of that layer.
  TimedLabel timedLabel(message, _kLabelLifetime, _kAlignment);
  timedLabel.label->setTextColor(textColor);
  timedLabel.label->setPosition(_kStartingX, _kStartingY);
  timedLabel.label->runAction(MoveBy::create(_kMoveUpDuration, {_kDeltaX, _kDeltaY}));
  _labelQueue.push_back(timedLabel);

  _layer->addChild(timedLabel.label);
  _layer->setCameraMask(_layer->getCameraMask());
}

TimedLabelService::TimedLabel::TimedLabel(const string& text, const float lifetime, const TimedLabel::Alignment alignment)
    : label{Label::createWithTTF(text, string{kRegularFont}, kRegularFontSize)},
      lifetime{lifetime} {
  label->setAnchorPoint(alignment);
  label->getFontAtlas()->setAliasTexParameters();
  text_shadow::add(label);
}

}  // namespace requiem
