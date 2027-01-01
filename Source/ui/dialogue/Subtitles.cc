// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "Subtitles.h"

#include <cmath>
#include <vector>

#include "Assets.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "util/AxUtil.h"
#include "util/ds/Algorithm.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kShowCharInterval = .03f;
constexpr auto kUpperLetterboxHeight = 50;
constexpr auto kNextSubtitleIconGap = 12;
constexpr auto kNextSubtitleIconFloatingSpeed = 5.0f;
constexpr auto kNextSubtitleIconFloatingDisplacement = 1.5f;
constexpr size_t kMaxSpeakerLength = 20;

// A line begins with its speaker, e.g. "Joanna: Hey.", unless it's a description.
string getSpeakerOf(const string& line) {
  const size_t i = line.find(": ");
  return i != string::npos && i <= kMaxSpeakerLength && line.front() != '(' ? line.substr(0, i) : "";
}

// The lower letterbox is as tall as a dialogue menu with one option.
float getLowerLetterboxHeight() {
  return DialogueMenu::getHeight(/*numRows=*/2);
}

}  // namespace

Subtitles::Subtitle::Subtitle(const string& text)
    : text{text},
      speaker{getSpeakerOf(text)},
      line{speaker.empty() ? text : text.substr(speaker.size() + 2)} {}

Subtitles::Subtitles()
    : _layer{Layer::create()},
      _speakerLabel{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)},
      _label{Label::createWithTTF("", string{kRegularFont}, kRegularFontSize)},
      _nextSubtitleIcon{ui::ImageView::create(string{kDialogueTriangle})},
      _upperLetterbox{ui::ImageView::create(string{kShade})},
      _lowerLetterbox{ui::ImageView::create(string{kShade})} {
  auto winSize = Director::getInstance()->getWinSize();
  _label->setAnchorPoint({0, .5f});
  _label->getFontAtlas()->setAliasTexParameters();

  _speakerLabel->setAnchorPoint({0, 1});
  _speakerLabel->setTextColor(colorscheme::kGrey);
  _speakerLabel->getFontAtlas()->setAliasTexParameters();

  _upperLetterbox->setAnchorPoint({0, 0});
  _upperLetterbox->setPositionY(winSize.height);
  _upperLetterbox->setScaleX(winSize.width);
  _upperLetterbox->setScaleY(kUpperLetterboxHeight);

  _lowerLetterbox->setAnchorPoint({0, 0});
  _lowerLetterbox->setPositionY(-getLowerLetterboxHeight());
  _lowerLetterbox->setScaleX(winSize.width);
  _lowerLetterbox->setScaleY(getLowerLetterboxHeight());
  _lowerLetterbox->setOpacity(DialogueMenu::kBgOpacity);

  _nextSubtitleIcon->setVisible(false);
  _nextSubtitleIcon->setRotation(90);  // the triangle in the image points to the right
  ax_util::setAliasTexParameters(_nextSubtitleIcon);

  _layer->addChild(_upperLetterbox);
  _layer->addChild(_lowerLetterbox);
  _layer->addChild(_speakerLabel);
  _layer->addChild(_label);
  _layer->addChild(_nextSubtitleIcon);
  _layer->setVisible(false);
}

void Subtitles::update(const float delta) {
  updateVisibility();
  updateNextSubtitleIcon(delta);

  if (!_layer->isVisible() || _label->getString().size()  == _currentSubtitle.line.size()) {
    return;
  }

  if (_timer >= kShowCharInterval) {
    int nextCharIdx = static_cast<int>(_label->getString().size());
    _label->setString(string{_label->getString()} + _currentSubtitle.line.at(nextCharIdx));
    _timer = 0;
  }
  if (_label->getString().size() == _currentSubtitle.line.size()) {
    showNextSubtitleIcon();
  }
  _timer += delta;
}

void Subtitles::handleInput() {
  if (!IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ENTER) &&
      !IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_SPACE)) {
    return;
  }

  if (_label->getString().size()  != _currentSubtitle.line.size()) {
    finishCurrentSubtitle();
  } else {
    showNextSubtitle();
  }
}

void Subtitles::addSubtitle(const string& s) {
  _subtitleQueue.push(Subtitle(s));
}

void Subtitles::beginSubtitles() {
  if (_isTransitioning || _subtitleQueue.empty()) {
    return;
  }

  // The letterboxes are already there, e.g. a dialogue executes the `narrate` cmd.
  if (_isOngoing) {
    if (_currentSubtitle.text.empty()) {
      showNextSubtitle();
    }
    return;
  }

  _isOngoing = true;
  updateVisibility();
  _isTransitioning = true;
  _layer->setVisible(true);
  _upperLetterbox->runAction(MoveBy::create(kLetterboxTransitionDuration, {0, -kUpperLetterboxHeight}));
  _lowerLetterbox->runAction(Sequence::createWithTwoActions(
    MoveBy::create(kLetterboxTransitionDuration, {0, getLowerLetterboxHeight()}),
    CallFunc::create([this]() {
      _isTransitioning = false;
      showNextSubtitle();
    })
  ));
}

void Subtitles::endSubtitles() {
  if (_isTransitioning) {
    return;
  }

  _nextSubtitleIcon->setVisible(false);
  _isTransitioning = true;
  _isEnding = true;
  _upperLetterbox->runAction(MoveBy::create(kLetterboxTransitionDuration, {0, kUpperLetterboxHeight}));
  _lowerLetterbox->runAction(Sequence::createWithTwoActions(
    MoveBy::create(kLetterboxTransitionDuration, {0, -getLowerLetterboxHeight()}),
    CallFunc::create([this]() {
      _isOngoing = false;
      _isTransitioning = false;
      _isEnding = false;
      _layer->setVisible(false);

      updateVisibility();

      auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
      auto targetNpc = dialogueMgr->getTargetNpc();
      if (targetNpc) {
        targetNpc->onDialogueEnd();
      } else {
        SceneManager::the().getCurrentScene<GameScene>()->getControlHints()->setVisible(true);

        // The cmds executed along with the narration may have changed what's available here.
        auto player = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer();
        if (player) {
          player->updateInteractableHint();
        }
      }

      // Show the subtitles added during the transition (if any).
      beginSubtitles();
    })
  ));
}

void Subtitles::reset() {
  _upperLetterbox->stopAllActions();
  _lowerLetterbox->stopAllActions();
  _upperLetterbox->setPositionY(Director::getInstance()->getWinSize().height);
  _lowerLetterbox->setPositionY(-getLowerLetterboxHeight());
  _layer->setVisible(false);

  _subtitleQueue = {};
  _currentSubtitle = Subtitle{""};
  _label->setString("");
  _speakerLabel->setString("");
  _nextSubtitleIcon->setVisible(false);
  _isOngoing = false;
  _isTransitioning = false;
  _isEnding = false;
}

float Subtitles::getLowerCoveredHeight() const {
  if (!_isOngoing || _isEnding) {
    return 0;
  }

  auto dialogueMenu = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager()->getDialogueMenu();
  return dialogueMenu->getLayer()->isVisible() ? dialogueMenu->getCurrentHeight() : getLowerLetterboxHeight();
}

float Subtitles::getUpperCoveredHeight() const {
  return _isOngoing && !_isEnding ? kUpperLetterboxHeight : 0;
}

void Subtitles::finishCurrentSubtitle() {
  if (_isTransitioning) {
    return;
  }

  _label->setString(_currentSubtitle.line);
  showNextSubtitleIcon();
}

void Subtitles::showNextSubtitleIcon() {
  const float x = _label->getPositionX() + _label->getContentSize().width + kNextSubtitleIconGap;
  _nextSubtitleIcon->setPositionX(std::round(x));
  _nextSubtitleIcon->setVisible(true);
  _nextSubtitleIconTimer = 0;
  updateNextSubtitleIcon(0);
}

// Floats up and down like an item on the ground, see Item::handleVerticalFloatingMovement().
void Subtitles::updateNextSubtitleIcon(const float delta) {
  if (!_nextSubtitleIcon->isVisible()) {
    return;
  }

  _nextSubtitleIconTimer += delta;
  const float offsetY = std::sin(_nextSubtitleIconTimer * kNextSubtitleIconFloatingSpeed) * kNextSubtitleIconFloatingDisplacement;
  _nextSubtitleIcon->setPositionY(_label->getPositionY() - 1 + offsetY);
}

void Subtitles::updateVisibility() {
  auto scene = SceneManager::the().getCurrentScene<GameScene>();
  const bool isHudVisible = !_isOngoing && scene->getWindowManager()->isEmpty();
  scene->getHud()->getLayer()->setVisible(isHudVisible);
  scene->getTimeLocationInfo()->getLayer()->setVisible(isHudVisible);

  // The dialogue menu takes the place of the lower letterbox.
  auto dialogueMenu = scene->getDialogueManager()->getDialogueMenu();
  _lowerLetterbox->setVisible(!dialogueMenu->getLayer()->isVisible());
  dialogueMenu->updateControlHints();

  // The dialogue menu, a window or the pause menu brings its own control hints.
  auto controlHints = scene->getControlHints();
  if (_isOngoing && controlHints->getCurrentProfile() == ControlHints::Profile::GAME) {
    controlHints->setVisible(false);
  }
}

void Subtitles::showNextSubtitle() {
  if (_isTransitioning) {
    return;
  }

  _nextSubtitleIcon->setVisible(false);

  if (!_subtitleQueue.empty()) {
    _currentSubtitle = _subtitleQueue.front();
    _subtitleQueue.pop();
    // The whole line is centered, and its letters stay where they appear.
    _label->setString(_currentSubtitle.line);
    _label->setPositionX(std::round((Director::getInstance()->getWinSize().width - _label->getContentSize().width) / 2));

    // Just like in the dialogue menu, the speaker is above the line.
    const bool hasSpeaker = !_currentSubtitle.speaker.empty();
    const float textHeight = _label->getLineHeight();
    const float firstRowY = DialogueMenu::getFirstRowY(hasSpeaker ? 2 : 1, textHeight);
    _speakerLabel->setString(_currentSubtitle.speaker);
    _speakerLabel->setPosition(_label->getPositionX(), firstRowY);
    _label->setPositionY(firstRowY - (hasSpeaker ? DialogueListView::kItemGapHeight : 0) - textHeight / 2);
    _label->setString("");
    _timer = 0;
    return;
  }

  _currentSubtitle = Subtitle{""};
  _label->setString("");
  _speakerLabel->setString("");

  // If all subtitles has been displayed, show DialogueMenu if possible.
  auto dialogueMgr = SceneManager::the().getCurrentScene<GameScene>()->getDialogueManager();
  Dialogue* currentDialogue = dialogueMgr->getCurrentDialogue();
  if (!currentDialogue) {
    endSubtitles();
    return;
  }

  const Npc* targetNpc = dialogueMgr->getTargetNpc();
  auto console = SceneManager::the().getCurrentScene<GameScene>()->getConsole();
  for (const auto& cmd : currentDialogue->getCmds()) {
    console->executeCmd(cmd);
  }

  // A cmd has ended this dialogue by starting a narration or another dialogue.
  if (dialogueMgr->getTargetNpc() != targetNpc) {
    return;
  }

  vector<DialogueTree::Node*> children = currentDialogue->getChildren();
  if (children.empty()) {  // end of dialogue
    endSubtitles();
    dialogueMgr->getTargetNpc()->getDialogueTree().resetCurrentNode();
  } else {  // still has children dialogue
    DialogueMenu* dialogueMenu = dialogueMgr->getDialogueMenu();
    DialogueListView* dialogueListView = dialogueMenu->getDialogueListView();
    dialogueListView->setObjects<vector>(children);
    dialogueListView->selectFirst();
    // It's the player's turn to speak.
    const auto player = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager()->getPlayer();
    dialogueMenu->setTitle(player->isNameKnown() ? player->getCharacterProfile().name : "You");
    dialogueMenu->updatePosition();
    dialogueMenu->getLayer()->setVisible(true);
  }
}

}  // namespace requiem
