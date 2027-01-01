// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "GameScene.h"

#include <algorithm>

#include "Assets.h"
#include "Audio.h"
#include "CallbackManager.h"
#include "Constants.h"
#include "character/Npc.h"
#include "character/Player.h"
#include "gameplay/ExpPointTable.h"
#include "gameplay/GameState.h"
#include "scene/SceneManager.h"
#include "skill/Skill.h"
#include "quest/Quest.h"
#include "util/CameraUtil.h"
#include "util/KeyCodeUtil.h"
#include "util/RandUtil.h"
#include "util/Logger.h"
#include "util/StringUtil.h"

using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr char kRiversideMapDir[] = "Map/Riverside/";
constexpr char kRiversideInnMap[] = "Map/Riverside/Inn.tmx";
constexpr char kJoannaJson[] = "Data/character/joanna.json";

constexpr float kCameraDialogueLerpFactor = .07f;
constexpr float kCameraDialogueMarginBottom = 8.0f;  // between the dialogue and the ones who are talking
constexpr float kCameraDialogueCharacterHeight = 65.0f;  // including the speech bubble

}  // namespace

GameScene::~GameScene() {
  // The application may be closed without quitting the game first.
  if (_gameMapManager && _gameMapManager->getGameMap()) {
    quit();
  }
}

bool GameScene::init() {
  if (!Scene::init()) {
    return false;
  }

  _isActive = true;
  _isTerminating = false;

  // Initialize requiem's exp point table.
  exp_point_table::import(kExpPointTable);

  // Initialize InputManager.
  // InputManager keep tracks of which keys are pressed.
  InputManager::the().activate(this);

  // Initialize HotkeyManager.
  _hotkeyManager = std::make_unique<HotkeyManager>();

  // Initialize CallbackManager.
  CallbackManager::the().setScene(this);

  // Initialize requiem's utils.
  requiem::keycode_util::init();
  requiem::rand_util::init();

  // Camera note:
  // DEFAULT (orthographic): unused
  // USER1 (orthographic): used to render parallax background images
  // USER2 (orthographic): used to render tilemaps/game objects
  // USER3 (orthographic): used to render hud/ui elements
  const auto& winSize = Director::getInstance()->getWinSize();
  auto defaultCamera = getDefaultCamera();
  defaultCamera->initOrthographic(winSize.width, winSize.height, camera::kNearPlane, camera::kFarPlane);
  defaultCamera->setPosition(winSize.width / 2, winSize.height / 2);

  // Initialize Parallax camera.
  const Vec3& eyePosOld = defaultCamera->getPosition3D();
  const Vec3 eyePos = {eyePosOld.x, eyePosOld.y, eyePosOld.z};
  _parallaxCamera = Camera::createOrthographic(winSize.width, winSize.height, camera::kNearPlane, camera::kFarPlane);
  _parallaxCamera->setDepth(0);
  _parallaxCamera->setCameraFlag(camera::kParallaxCameraFlag);
  _parallaxCamera->setPosition3D(eyePos);
  _parallaxCamera->lookAt(eyePos);
  _parallaxCamera->setPosition(winSize / 2);
  addChild(_parallaxCamera);

  // Initialize game camera.
  _gameCamera = Camera::createOrthographic(winSize.width, winSize.height, camera::kNearPlane, camera::kFarPlane);
  _gameCamera->setDepth(1);
  _gameCamera->setCameraFlag(camera::kGameCameraFlag);
  _gameCamera->setPosition3D(eyePos);
  _gameCamera->lookAt(eyePos);
  _gameCamera->setPosition(winSize / 2);
  addChild(_gameCamera);

  // Initialize hud camera.
  _hudCamera = Camera::createOrthographic(winSize.width, winSize.height, camera::kNearPlane, camera::kFarPlane);
  _hudCamera->setDepth(2);
  _hudCamera->setCameraFlag(camera::kHudCameraFlag);
  _hudCamera->setPosition3D(eyePos);
  _hudCamera->lookAt(eyePos);
  _hudCamera->setPosition(winSize / 2);
  addChild(_hudCamera);

  _belowGameMap = LayerColor::create(Color4B::BLACK, winSize.width * 2, winSize.height);
  _belowGameMap->setCameraMask(camera::kGameCameraMask);
  _belowGameMap->setVisible(false);
  addChild(_belowGameMap);

  // Initialize shade.
  _shade = std::make_unique<Shade>();
  _shade->getImageView()->setCameraMask(camera::kHudCameraMask);
  addChild(_shade->getImageView(), z_order::kShade);

  // Initialize HUD.
  _hud = std::make_unique<Hud>();
  _hud->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_hud->getLayer(), z_order::kHud);

  // Initialize TimeLocationInfo.
  _timeLocationInfo = std::make_unique<TimeLocationInfo>();
  _timeLocationInfo->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_timeLocationInfo->getLayer(), z_order::kTimeLocationInfo);

  // Initialize console.
  _console = std::make_unique<Console>();
  _console->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_console->getLayer(), z_order::kConsole);

  // Initialize notifications.
  _notifications = std::make_unique<Notifications>();
  _notifications->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_notifications->getLayer(), z_order::kNotification);

  // Initialize quest hints.
  _questHints = std::make_unique<QuestHints>();
  _questHints->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_questHints->getLayer(), z_order::kQuestHint);

  // Initialize floating damages.
  _floatingDamages = std::make_unique<FloatingDamages>();
  _floatingDamages->getLayer()->setCameraMask(camera::kGameCameraMask);
  addChild(_floatingDamages->getLayer(), z_order::kFloatingDamage);

  // Initialize control hints.
  _controlHints = std::make_unique<ControlHints>();
  _controlHints->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_controlHints->getLayer(), z_order::kControlHints);

  // Initialize dialogue manager.
  _dialogueManager = std::make_unique<DialogueManager>();
  _dialogueManager->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_dialogueManager->getLayer(), z_order::kDialogue);

  // Initialize window manager.
  _windowManager = std::make_unique<WindowManager>();
  _windowManager->setCameraMask(camera::kHudCameraMask);
  _windowManager->setScene(this);

  // Initialize GameMapManager.
  // b2World is created when GameMapManager's ctor is called.
  _gameMapManager = std::make_unique<GameMapManager>(b2Vec2{0, kGravity});
  _gameMapManager->getParallaxLayer()->setCameraMask(camera::kParallaxCameraMask);
  _gameMapManager->getLayer()->setCameraMask(camera::kGameCameraMask);
  addChild(_gameMapManager->getParallaxLayer());
  addChild(_gameMapManager->getLayer());

  // Initialize FxManager.
  _fxManager = std::make_unique<FxManager>();

  // Initialize AfterImageFxManager.
  _afterImageFxManager = std::make_unique<AfterImageFxManager>();

  // Initialize Pause Menu.
  _pauseMenu = std::make_unique<PauseMenu>();
  _pauseMenu->getLayer()->setCameraMask(camera::kHudCameraMask);
  addChild(_pauseMenu->getLayer(), z_order::kPauseMenu);

  // Initialize in-game time.
  _inGameTime = std::make_unique<InGameTime>();

  // Initialize room rental tracker.
  _roomRentalTracker = std::make_unique<RoomRentalTracker>();

  // Initialize story flags.
  _storyFlags = std::make_unique<StoryFlags>();
  _storyFlags->setVirtualFlagResolver([this](const string& name) { return resolveVirtualFlag(name); });

  // Initialize friendship.
  _friendship = std::make_unique<Friendship>();

  // Initialize rest manager.
  _restManager = std::make_unique<RestManager>();

  // Initialize home storage.
  _homeStorage = std::make_unique<HomeStorage>();

  // Initialize home decor.
  _homeDecor = std::make_unique<HomeDecor>();

  // Initialize home music.
  _homeMusic = std::make_unique<HomeMusic>();

  // Initialize box2d debug draw.
  uint32 flags = 0;
  flags += 1 * b2Draw::e_shapeBit;
  flags += 1 * b2Draw::e_jointBit;
  flags += 0 * b2Draw::e_aabbBit;
  flags += 1 * b2Draw::e_centerOfMassBit;
  _debugDraw.SetFlags(flags);
  _debugDraw.mRatio = kPpm;
  _debugDraw.debugNodeOffset = {0, 0};
  _gameMapManager->getWorld()->SetDebugDraw(&_debugDraw);
  _drawBox2D = _debugDraw.GetDrawNode();
  _drawBox2D->setOpacity(100);
  _drawBox2D->setCameraMask(camera::kGameCameraMask);
  _drawBox2D->setVisible(false);
  addChild(_drawBox2D);

  // Tick the box2d world.
  schedule(AX_SCHEDULE_SELECTOR(GameScene::update));

  return true;
}

void GameScene::update(const float delta) {
  if (!_isActive) {
    if (_isTerminating) {
      return;
    }
    _shade->getImageView()->runAction(Sequence::create(
        FadeIn::create(Shade::kFadeInSec * 5),
        DelayTime::create(_shade->hasText() ? Shade::kHoldTextSec : 0),
        CallFunc::create([]() {
          SceneManager::the().popScene();
          Audio::the().playBgm(assets::kMainThemeBgm);
        }),
        nullptr
    ));
    _isTerminating = true;
    return;
  }

  if (!_gameMapManager->getGameMap()) {
    return;
  }

  handleInput();

  if (_pauseMenu->isVisible()) {
    return;
  }

  // The world stands still while the player is decorating the house.
  if (_homeDecor->isDecorating()) {
    updateWhileDecorating(delta);
    return;
  }

  // If there are no ongoing GameMap transitions, then step the box2d world.
  if (_shade->getImageView()->getNumberOfRunningActions() == 0) {
    _gameMapManager->getWorld()->Step(1.0f / kFps, kVelocityIterations, kPositionIterations);
  }

  _inGameTime->update(delta);
  _timeLocationInfo->update();
  _gameMapManager->update(delta);
  _afterImageFxManager->update(delta);
  _floatingDamages->update(delta);
  _notifications->update(delta);
  _questHints->update(delta);
  _dialogueManager->update(delta);
  _friendship->update();
  _console->update(delta);
  _windowManager->update(delta);
  _homeDecor->update(delta);

  if (_drawBox2D->isVisible()) {
    _drawBox2D->clear();
    _gameMapManager->getWorld()->DebugDraw();
  }

  updateCamera(delta);
}

void GameScene::updateWhileDecorating(const float delta) {
  // Nobody moves, but let them come to rest.
  auto player = _gameMapManager->getPlayer();
  player->Character::update(delta);
  for (auto ally : player->getAllies()) {
    if (ally->getBody()) {
      ally->Character::update(delta);
    }
  }

  _floatingDamages->update(delta);
  _notifications->update(delta);
  _questHints->update(delta);
  _console->update(delta);
  _homeDecor->update(delta);

  updateCamera(delta);
}

void GameScene::updateCamera(const float delta) {
  // Follow the player as if there was no dialogue.
  _gameCamera->setPositionY(_gameCamera->getPositionY() + _cameraDialogueOffset);
  camera_util::lerpToTarget(_gameCamera, _gameMapManager->getPlayer()->getBody()->GetPosition());
  camera_util::boundCamera(_gameCamera, _gameMapManager->getGameMap());

  // Once the camera has moved down, leave it there until the dialogue ends, even if fewer options are shown.
  const bool isCovered = _dialogueManager->getSubtitles()->getLowerCoveredHeight() > 0;
  _targetCameraDialogueOffset = isCovered ? std::max(_targetCameraDialogueOffset,
                                                     getCameraDialogueOffset(_gameCamera->getPositionY())) : 0;
  _cameraDialogueOffset += (_targetCameraDialogueOffset - _cameraDialogueOffset) * kCameraDialogueLerpFactor;
  _gameCamera->setPositionY(_gameCamera->getPositionY() - _cameraDialogueOffset);

  // A map which is smaller than the screen is surrounded by its background anyway.
  const auto& winSize = Director::getInstance()->getWinSize();
  _belowGameMap->setVisible(_gameMapManager->getGameMap()->getHeight() >= winSize.height);
  _belowGameMap->setPosition(_gameCamera->getPositionX() - winSize.width, -winSize.height);

  camera_util::updateShake(_gameCamera, delta);
}

float GameScene::getCameraDialogueOffset(const float cameraY) const {
  const auto& winSize = Director::getInstance()->getWinSize();
  const float screenBottom = cameraY - winSize.height / 2;
  const auto subtitles = _dialogueManager->getSubtitles();

  float lowestFeetY = winSize.height;
  float highestFeetY = 0;
  for (Character* character : {static_cast<Character*>(_gameMapManager->getPlayer()),
                               static_cast<Character*>(_dialogueManager->getTargetNpc())}) {
    if (!character || !character->getBody()) {
      continue;
    }
    const float feetY = character->getBody()->GetPosition().y * kPpm - character->getCharacterProfile().bodyHeight / 2.0f;
    const float feetYOnScreen = feetY - screenBottom;
    if (feetYOnScreen < 0 || feetYOnScreen > winSize.height) {
      continue;  // can't be seen anyway
    }
    lowestFeetY = std::min(lowestFeetY, feetYOnScreen);
    highestFeetY = std::max(highestFeetY, feetYOnScreen);
  }

  // Don't push anybody behind the upper letterbox.
  const float needed = subtitles->getLowerCoveredHeight() + kCameraDialogueMarginBottom - lowestFeetY;
  const float allowed = winSize.height - subtitles->getUpperCoveredHeight() - kCameraDialogueCharacterHeight - highestFeetY;
  return std::max(0.0f, std::min(needed, allowed));
}

int GameScene::resolveVirtualFlag(const string& name) const {
  static const string kHeartsPrefix = "hearts_";
  static const string kTodayPrefix = "today_";

  if (name == "day") {
    return _inGameTime->getDay();
  } else if (name == "hour") {
    return _inGameTime->getHour();
  } else if (name == "in_riverside") {
    const auto gameMap = _gameMapManager->getGameMap();
    return gameMap && string_util::startsWith(gameMap->getTmxTiledMapFilePath(), kRiversideMapDir);
  } else if (name == "joanna_following") {
    const auto player = _gameMapManager->getPlayer();
    return player && player->getParty()->hasMember(kJoannaJson) &&
           !player->getParty()->getWaitingMemberLocationInfo(kJoannaJson);
  } else if (name == "inn_room_rented") {
    return _roomRentalTracker->hasCheckedIn(kRiversideInnMap);
  } else if (name.starts_with(kHeartsPrefix)) {
    return _friendship->getHearts(name.substr(kHeartsPrefix.size()));
  } else if (name.starts_with(kTodayPrefix)) {
    return _friendship->isMarkedToday(name.substr(kTodayPrefix.size()));
  }

  VGLOG(LOG_ERR, "Unknown virtual flag: [%s].", name.c_str());
  return 0;
}

void GameScene::handleInput() {
  // First thing first: If there is a specialOnKeyPressed Event Listener, then we should simply
  // let it do its job, and return immediately so that we won't interfere with it.
  if (InputManager::the().hasSpecialOnKeyPressed()) {
    return;
  }

  if (_restManager->isResting()) {
    return;
  }

  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_0)) {
    bool isVisible = !_drawBox2D->isVisible();
    _drawBox2D->setVisible(isVisible);
    _notifications->show(string("Debug Mode: ") + ((isVisible) ? "on" : "off"));
    return;
  }

  if (_homeDecor->isDecorating() && _windowManager->isEmpty()) {
    if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_GRAVE)) {
      _console->setVisible(true);
    } else {
      _homeDecor->handleInput();
    }
    return;
  }

  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_ESCAPE)) {
    if (!_windowManager->isEmpty()) {
      _windowManager->pop();
      return;
    }
    // A narration may have started underneath the pause menu, and it can't go on until the menu is closed.
    if (!_pauseMenu->isVisible() && _dialogueManager->getSubtitles()->isOngoing()) {
      return;
    }
    if (_gameMapManager->isLoadingGameMap()) {
      return;
    }

    bool isVisible = !_pauseMenu->isVisible();
    _pauseMenu->setVisible(isVisible);
    _pauseMenu->update();
    return;
  }

  if (IS_KEY_JUST_PRESSED(EventKeyboard::KeyCode::KEY_GRAVE)) {
    _console->setVisible(true);
    return;
  }

  if (!_windowManager->isEmpty()) {
    _windowManager->top()->handleInput();
    return;
  }

  if (_pauseMenu->isVisible()) {
    _pauseMenu->handleInput();
    return;
  }

  if (_dialogueManager->getDialogueMenu()->getLayer()->isVisible() ||
      _dialogueManager->getSubtitles()->getLayer()->isVisible()) {
    _dialogueManager->handleInput();
    return;
  }

  if (_gameMapManager->getPlayer()) {
    _gameMapManager->getPlayer()->handleInput();
  }
}

void GameScene::startNewGame() {
  _gameMapManager->loadGameMap(kNewGameInitialMap);
}

void GameScene::loadGame(const string& gameSaveFilePath) {
  _gameMapManager->loadGameMap(kNewGameInitialMap, [gameSaveFilePath](const GameMap*) {
    GameState(gameSaveFilePath).load();
  });
}

void GameScene::quit() {
  _gameMapManager->destroyGameMap();

  // The bodies of the player and the party are destroyed along with this scene. By then
  // their characters are half-destroyed, and this is no longer the current scene.
  _gameMapManager->getWorld()->SetContactListener(nullptr);
}

}  // namespace requiem
