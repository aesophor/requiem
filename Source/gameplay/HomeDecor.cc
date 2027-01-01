// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "HomeDecor.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <numeric>
#include <system_error>

#include "Assets.h"
#include "Constants.h"
#include "character/Player.h"
#include "input/InputManager.h"
#include "map/GameMap.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "ui/Colorscheme.h"
#include "ui/TextShadow.h"
#include "util/AxUtil.h"
#include "util/JsonUtil.h"
#include "util/Logger.h"

namespace fs = std::filesystem;
using namespace std;
using namespace requiem::assets;
USING_NS_AX;

namespace requiem {

namespace {

constexpr auto kPrevKey = EventKeyboard::KeyCode::KEY_LEFT_ARROW;
constexpr auto kNextKey = EventKeyboard::KeyCode::KEY_RIGHT_ARROW;
constexpr auto kUpKey = EventKeyboard::KeyCode::KEY_UP_ARROW;
constexpr auto kDownKey = EventKeyboard::KeyCode::KEY_DOWN_ARROW;
constexpr auto kConfirmKey = EventKeyboard::KeyCode::KEY_ENTER;
constexpr auto kCancelKey = EventKeyboard::KeyCode::KEY_ESCAPE;
constexpr auto kFlipKey = EventKeyboard::KeyCode::KEY_F;
constexpr auto kPutAwayKey = EventKeyboard::KeyCode::KEY_X;
const vector<EventKeyboard::KeyCode> kEntryHintKeys{EventKeyboard::KeyCode::KEY_CAPITAL_B};

constexpr float kHoldDelay = .2f;  // before a held key moves the piece continuously
constexpr float kMoveSpeed = 180.0f;  // pixels per second
constexpr float kMaxDelta = .05f;
constexpr float kMaxOvershoot = 16.0f;  // how far a piece may be moved out of the room
constexpr float kDefaultWallPieceY = 165.0f;

constexpr float kCursorPadding = 2.0f;
constexpr float kCursorThickness = 2.0f;
constexpr float kNameLabelGap = 3.0f;
const Color4B kCursorColor{255, 236, 150, 255};
const Color4B kInvalidCursorColor{255, 70, 70, 255};
const Color3B kInvalidPieceColor{255, 90, 90};

GameScene* getScene() {
  return SceneManager::the().getCurrentScene<GameScene>();
}

// The piece that has just been placed or put away may be the music box.
void updateBgm() {
  getScene()->getHomeMusic()->updateBgm(*getScene()->getGameMapManager()->getGameMap());
}

}  // namespace

HomeDecor::HomeDecor() {
  importRoom();
}

void HomeDecor::importRoom() {
  const rapidjson::Document json = json_util::loadFromFile(kHomeJson);

  _room.tmxMapFilePath = json["tmxMapFilePath"].GetString();
  const auto& room = json["room"];
  _room.minX = room["minX"].GetFloat();
  _room.maxX = room["maxX"].GetFloat();
  _room.floorY = room["floorY"].GetFloat();
  _room.ceiling = json_util::extractJsonObject<vector<pair<float, float>>>(room["ceiling"]);

  for (const auto& piece : json["startingPieces"].GetArray()) {
    _startingPieces.push_back({piece["item"].GetString(), piece["x"].GetFloat(), _room.floorY});
  }
}

void HomeDecor::onGameMapLoaded(const GameMap& gameMap) {
  if (gameMap.getTmxTiledMapFilePath() != _room.tmxMapFilePath) {
    return;
  }

  addMissingPieces();
  for (const auto& piece : _pieces) {
    showPiece(piece);
  }
  updateZOrders();
  createBodies();
}

void HomeDecor::onGameMapWillBeDestroyed() {
  stopDecorating();
  for (const auto& actor : _actors) {
    actor->removeFromMap();
  }
  _actors.clear();
}

void HomeDecor::addMissingPieces() {
  for (const auto& piece : _startingPieces) {
    // The player can't live without those that are fixed, so always keep them in the room.
    if (!_isInitialized || (Furniture{piece.itemJsonFilePath}.isFixed() && !hasPiece(piece.itemJsonFilePath))) {
      _pieces.push_back(piece);
    }
  }
  _isInitialized = true;
}

void HomeDecor::showPiece(const Piece& piece) {
  auto actor = std::make_unique<PlacedFurniture>(piece.itemJsonFilePath);
  actor->showOnMap(piece.x, piece.y);
  actor->setFlipped(piece.isFlipped);
  _actors.push_back(std::move(actor));
}

void HomeDecor::createBodies() {
  for (const auto& actor : _actors) {
    actor->createBody(_room.floorY);
  }

  // Or else those who stand still wouldn't notice what has been put in front of them.
  if (auto player = getScene()->getGameMapManager()->getPlayer()) {
    player->getBody()->SetAwake(true);
  }
}

void HomeDecor::destroyBodies() {
  for (const auto& actor : _actors) {
    actor->destroyBody();
  }
}

// Wall pieces are behind floor pieces. Among these, those with a lower bottom are in front,
// and then those which have been placed later.
void HomeDecor::updateZOrders() {
  vector<size_t> order(_actors.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [this](const size_t a, const size_t b) {
    return _pieces[a].y > _pieces[b].y;
  });
  for (const size_t i : order) {
    _actors[i]->setZOrder(_actors[i]->getFurniture().isOnWall() ? z_order::kWallFurniture
                                                                : z_order::kFloorFurniture);
  }

  if (_state == State::SELECTING) {
    getCurrentActor()->setZOrder(z_order::kSelectedFurniture);
  } else if (_state == State::HOLDING) {
    getCurrentActor()->setZOrder(z_order::kHeldFurniture);
  }
}

bool HomeDecor::isAtHome() const {
  auto gmMgr = getScene()->getGameMapManager();
  return gmMgr->getGameMap() && !gmMgr->isLoadingGameMap() && isHome(*gmMgr->getGameMap());
}

bool HomeDecor::isHome(const GameMap& gameMap) const {
  return gameMap.getTmxTiledMapFilePath() == _room.tmxMapFilePath;
}

bool HomeDecor::startDecorating() {
  if (isDecorating() || !canStart()) {
    return false;
  }
  _isStartRequested = true;
  _requestedItemJsonFilePath.clear();
  return true;
}

bool HomeDecor::startPlacing(const Furniture& furniture) {
  if (!isAtHome() || isDecorating()) {
    return false;
  }
  _isStartRequested = true;
  _requestedItemJsonFilePath = furniture.getItemProfile().jsonFilePath.native();
  return true;
}

bool HomeDecor::canStart() const {
  auto scene = getScene();
  auto player = scene->getGameMapManager()->getPlayer();
  return isAtHome() && player &&
         player->isOnGround() && !player->isAttacking() && !player->isUsingSkill() && !player->isSetToKill() &&
         !isSceneBusy() &&
         scene->getControlHints()->getCurrentProfile() == ControlHints::Profile::GAME;
}

bool HomeDecor::isSceneBusy() const {
  auto scene = getScene();
  return scene->getRestManager()->isResting() ||
         scene->getDialogueManager()->getSubtitles()->isOngoing() ||
         !scene->getWindowManager()->isEmpty() ||
         scene->getShade()->getImageView()->getNumberOfRunningActions() > 0;
}

void HomeDecor::start() {
  const string itemJsonFilePath = std::move(_requestedItemJsonFilePath);
  _isStartRequested = false;
  _requestedItemJsonFilePath.clear();

  auto player = getScene()->getGameMapManager()->getPlayer();
  const float playerX = player->getBody()->GetPosition().x * kPpm;
  const auto& furniture = player->getInventory()[Item::Type::FURNITURE];
  const bool isNew = !itemJsonFilePath.empty();
  if (isNew ? std::none_of(furniture.begin(), furniture.end(), [&itemJsonFilePath](const Item* item) {
                return item->getItemProfile().jsonFilePath == itemJsonFilePath;
              })
            : _pieces.empty()) {
    return;
  }

  player->getBody()->SetLinearVelocity({0, 0});
  for (auto ally : player->getAllies()) {
    if (ally->getBody()) {
      ally->getBody()->SetLinearVelocity({0, 0});
    }
  }

  // Without them there are no hints to interact with the furniture while it's being moved.
  destroyBodies();
  createCursor();

  if (!isNew) {
    selectNearest(playerX);
    setState(State::SELECTING);
    return;
  }

  _newActor = std::make_unique<PlacedFurniture>(itemJsonFilePath);
  const Size size = _newActor->getSize();
  Piece piece{itemJsonFilePath};
  piece.x = std::round(std::clamp(playerX - size.width / 2, _room.minX, _room.maxX - size.width));
  piece.y = _room.floorY;
  if (_newActor->getFurniture().isOnWall()) {
    const float ceilingY = std::min(getCeilingY(piece.x), getCeilingY(piece.x + size.width));
    piece.y = std::max(_room.floorY, std::floor(std::min(kDefaultWallPieceY, ceilingY - size.height)));
  }
  _newActor->showOnMap(piece.x, piece.y);
  hold(piece);
}

void HomeDecor::stopDecorating() {
  _isStartRequested = false;
  _requestedItemJsonFilePath.clear();
  if (!isDecorating()) {
    return;
  }

  if (_state == State::HOLDING) {
    cancelHeldPiece();
    if (!isDecorating()) {  // it was a new one
      return;
    }
  }

  _state = State::NONE;
  updateZOrders();

  _cursor->removeFromParent();
  _cursor = nullptr;
  _nameLabel->removeFromParent();
  _nameLabel = nullptr;

  updateControlHints();
  createBodies();
}

void HomeDecor::setState(State state) {
  _state = state;
  updateZOrders();
  updateCursor();
  updateControlHints();
}

void HomeDecor::update(const float delta) {
  updateControlHints();

  if (!isDecorating()) {
    updateEntryHint();
    if (_isStartRequested && canStart()) {
      start();
    } else if (_isStartRequested && isSceneBusy()) {
      _isStartRequested = false;
      _requestedItemJsonFilePath.clear();
    }
    return;
  }

  // A delayed command may have started something else in the meantime.
  if (!isAtHome() || getScene()->getRestManager()->isResting() ||
      getScene()->getDialogueManager()->getSubtitles()->isOngoing() ||
      !getScene()->getWindowManager()->isEmpty()) {
    stopDecorating();
    return;
  }

  if (_state == State::HOLDING) {
    moveHeldPiece(std::min(delta, kMaxDelta));
  }
}

void HomeDecor::handleInput() {
  if (_state == State::SELECTING) {
    handleSelectingInput();
  } else if (_state == State::HOLDING) {
    handleHoldingInput();
  }
}

void HomeDecor::handleSelectingInput() {
  if (IS_KEY_JUST_PRESSED(kPrevKey)) {
    selectNext(-1);
  } else if (IS_KEY_JUST_PRESSED(kNextKey)) {
    selectNext(1);
  } else if (IS_KEY_JUST_PRESSED(kConfirmKey)) {
    hold(_pieces[_selectedIdx]);
  } else if (IS_KEY_JUST_PRESSED(kPutAwayKey)) {
    putAwaySelectedPiece();
  } else if (IS_KEY_JUST_PRESSED(kCancelKey) || IS_KEY_JUST_PRESSED(kDecorateKey)) {
    stopDecorating();
  }
}

void HomeDecor::handleHoldingInput() {
  if (IS_KEY_JUST_PRESSED(kFlipKey)) {
    _heldPiece.isFlipped = !_heldPiece.isFlipped;
    getCurrentActor()->setFlipped(_heldPiece.isFlipped);
  } else if (IS_KEY_JUST_PRESSED(kConfirmKey)) {
    placeHeldPiece();
  } else if (IS_KEY_JUST_PRESSED(kCancelKey)) {
    cancelHeldPiece();
  }
}

void HomeDecor::selectNext(int direction) {
  // Go through the room from left to right.
  vector<size_t> order(_pieces.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [this](const size_t a, const size_t b) {
    return _pieces[a].x + _actors[a]->getSize().width / 2 < _pieces[b].x + _actors[b]->getSize().width / 2;
  });

  const size_t pos = std::find(order.begin(), order.end(), _selectedIdx) - order.begin();
  _selectedIdx = order[(pos + order.size() + direction) % order.size()];
  setState(State::SELECTING);
}

void HomeDecor::selectNearest(float x) {
  float minDistance = std::numeric_limits<float>::max();
  for (size_t i = 0; i < _pieces.size(); i++) {
    const float distance = std::fabs(_pieces[i].x + _actors[i]->getSize().width / 2 - x);
    if (distance < minDistance) {
      minDistance = distance;
      _selectedIdx = i;
    }
  }
}

void HomeDecor::hold(const Piece& piece) {
  _heldPiece = piece;
  _axisX = {};
  _axisY = {};
  setState(State::HOLDING);
}

void HomeDecor::placeHeldPiece() {
  auto scene = getScene();
  if (!isCurrentPieceValid()) {
    scene->getNotifications()->show("It doesn't fit here.");
    return;
  }

  if (!_newActor) {
    // It has been placed later than all others now.
    _pieces.erase(_pieces.begin() + _selectedIdx);
    _pieces.push_back(_heldPiece);
    std::rotate(_actors.begin() + _selectedIdx, _actors.begin() + _selectedIdx + 1, _actors.end());
    _selectedIdx = _pieces.size() - 1;
    setState(State::SELECTING);
    return;
  }

  auto player = scene->getGameMapManager()->getPlayer();
  const auto& furniture = player->getInventory()[Item::Type::FURNITURE];
  const auto it = std::find_if(furniture.begin(), furniture.end(), [this](const Item* item) {
    return item->getItemProfile().jsonFilePath == _heldPiece.itemJsonFilePath;
  });
  if (it == furniture.end()) {
    VGLOG(LOG_ERR, "[%s] is no longer in the inventory.", _heldPiece.itemJsonFilePath.c_str());
    cancelHeldPiece();
    return;
  }
  // Not Player::removeItem(), the player can see where it went.
  player->Character::removeItem(*it, 1);

  _pieces.push_back(_heldPiece);
  _actors.push_back(std::move(_newActor));
  updateBgm();
  _selectedIdx = _pieces.size() - 1;
  setState(State::SELECTING);
  stopDecorating();
}

void HomeDecor::cancelHeldPiece() {
  if (_newActor) {
    _newActor->removeFromMap();
    _newActor = nullptr;
    _selectedIdx = 0;
    _state = State::SELECTING;
    stopDecorating();
    return;
  }

  const Piece& piece = _pieces[_selectedIdx];
  PlacedFurniture* actor = getCurrentActor();
  actor->setPosition(piece.x, piece.y);
  actor->setFlipped(piece.isFlipped);
  setState(State::SELECTING);
}

void HomeDecor::putAwaySelectedPiece() {
  const Furniture& furniture = getCurrentActor()->getFurniture();
  if (furniture.isFixed()) {
    getScene()->getNotifications()->show("This has to stay in the house.");
    return;
  }

  const Piece piece = _pieces[_selectedIdx];
  const float centerX = piece.x + getCurrentActor()->getSize().width / 2;
  getScene()->getGameMapManager()->getPlayer()->addItem(Item::create(piece.itemJsonFilePath));

  _actors[_selectedIdx]->removeFromMap();
  _actors.erase(_actors.begin() + _selectedIdx);
  _pieces.erase(_pieces.begin() + _selectedIdx);
  updateBgm();

  _selectedIdx = 0;
  if (_pieces.empty()) {
    stopDecorating();
    return;
  }
  selectNearest(centerX);
  setState(State::SELECTING);
}

void HomeDecor::moveHeldPiece(const float delta) {
  PlacedFurniture* actor = getCurrentActor();
  const Size size = actor->getSize();
  const bool isOnWall = actor->getFurniture().isOnWall();

  const int dx = getStep(_axisX, IS_KEY_PRESSED(kNextKey) - IS_KEY_PRESSED(kPrevKey), delta);
  const int dy = isOnWall ? getStep(_axisY, IS_KEY_PRESSED(kUpKey) - IS_KEY_PRESSED(kDownKey), delta) : 0;
  if (dx == 0 && dy == 0) {
    return;
  }

  float maxCeilingY = 0;
  for (const auto& [_, y] : _room.ceiling) {
    maxCeilingY = std::max(maxCeilingY, y);
  }
  _heldPiece.x = std::clamp(_heldPiece.x + dx, _room.minX - kMaxOvershoot, _room.maxX - size.width + kMaxOvershoot);
  if (isOnWall) {
    _heldPiece.y = std::clamp(_heldPiece.y + dy, _room.floorY - kMaxOvershoot, maxCeilingY - size.height + kMaxOvershoot);
  }

  actor->setPosition(_heldPiece.x, _heldPiece.y);
  updateCursor();
}

int HomeDecor::getStep(Axis& axis, int direction, const float delta) {
  if (direction != axis.direction) {
    axis = {direction};
    return direction;
  }
  if (direction == 0) {
    return 0;
  }

  axis.heldTime += delta;
  if (axis.heldTime < kHoldDelay) {
    return 0;
  }
  axis.remainder += kMoveSpeed * delta;
  const int distance = static_cast<int>(axis.remainder);
  axis.remainder -= distance;
  return direction * distance;
}

float HomeDecor::getCeilingY(float x) const {
  for (size_t i = 1; i < _room.ceiling.size(); i++) {
    const auto& [x1, y1] = _room.ceiling[i - 1];
    const auto& [x2, y2] = _room.ceiling[i];
    if (x >= x1 && x <= x2) {
      return std::lerp(y1, y2, (x - x1) / (x2 - x1));
    }
  }
  return _room.floorY;
}

bool HomeDecor::isInsideRoom(const Piece& piece, const Size& size) const {
  // The ceiling is the highest in the middle, so checking the corners will do.
  const float right = piece.x + size.width;
  const float top = piece.y + size.height;
  return piece.x >= _room.minX && right <= _room.maxX && piece.y >= _room.floorY &&
         top <= getCeilingY(piece.x) && top <= getCeilingY(right);
}

PlacedFurniture* HomeDecor::getCurrentActor() const {
  return _newActor ? _newActor.get() : _actors[_selectedIdx].get();
}

optional<HomeDecor::Piece> HomeDecor::getCurrentPiece() const {
  switch (_state) {
    case State::SELECTING:
      return _pieces[_selectedIdx];
    case State::HOLDING:
      return _heldPiece;
    default:
      return nullopt;
  }
}

bool HomeDecor::isCurrentPieceNew() const {
  return _newActor != nullptr;
}

bool HomeDecor::isCurrentPieceValid() const {
  const auto piece = getCurrentPiece();
  return piece && isInsideRoom(*piece, getCurrentActor()->getSize());
}

bool HomeDecor::addPiece(const string& itemJsonFilePath, float x, float y, bool isFlipped) {
  error_code ec;
  if (!fs::exists(itemJsonFilePath, ec)) {
    VGLOG(LOG_ERR, "No such furniture: [%s].", itemJsonFilePath.c_str());
    return false;
  }
  const auto item = Item::create(itemJsonFilePath);
  const auto furniture = dynamic_cast<const Furniture*>(item.get());
  if (!furniture) {
    VGLOG(LOG_ERR, "[%s] is not a piece of furniture.", itemJsonFilePath.c_str());
    return false;
  }

  stopDecorating();
  _pieces.push_back({itemJsonFilePath, x, furniture->isOnWall() ? y : _room.floorY, isFlipped});
  if (isAtHome()) {
    showPiece(_pieces.back());
    updateZOrders();
    createBodies();
  }
  return true;
}

bool HomeDecor::hasPiece(const string& itemJsonFilePath) const {
  return std::any_of(_pieces.begin(), _pieces.end(), [&itemJsonFilePath](const Piece& piece) {
    return piece.itemJsonFilePath == itemJsonFilePath;
  });
}

void HomeDecor::restore(bool isInitialized, const vector<Piece>& pieces) {
  stopDecorating();
  _isInitialized = isInitialized;
  _pieces.clear();

  for (const auto& piece : pieces) {
    // The save may be damaged, or mention something that no longer exists.
    const auto item = Item::create(piece.itemJsonFilePath);
    if (!dynamic_cast<const Furniture*>(item.get())) {
      VGLOG(LOG_ERR, "Failed to put [%s] into the home.", piece.itemJsonFilePath.c_str());
      continue;
    }
    _pieces.push_back(piece);
  }
}

void HomeDecor::createCursor() {
  auto layer = getScene()->getGameMapManager()->getLayer();

  _cursor = DrawNode::create();
  ax_util::addChildWithParentCameraMask(layer, _cursor, z_order::kFurnitureCursor);

  _nameLabel = Label::createWithTTF("", string{kRegularFont}, kRegularFontSize);
  _nameLabel->getFontAtlas()->setAliasTexParameters();
  _nameLabel->setAnchorPoint({.5f, 0});
  text_shadow::add(_nameLabel);
  ax_util::addChildWithParentCameraMask(layer, _nameLabel, z_order::kFurnitureCursor);
}

void HomeDecor::updateCursor() {
  const Piece piece = *getCurrentPiece();
  const PlacedFurniture* actor = getCurrentActor();
  const Size size = actor->getSize();
  const bool isValid = _state != State::HOLDING || isCurrentPieceValid();

  for (const auto& other : _actors) {
    other->getBodySprite()->setColor(Color3B::WHITE);
  }
  actor->getBodySprite()->setColor(isValid ? Color3B::WHITE : kInvalidPieceColor);

  _cursor->clear();
  _cursor->drawRect(Vec2{piece.x - kCursorPadding, piece.y - kCursorPadding},
                    Vec2{piece.x + size.width + kCursorPadding, piece.y + size.height + kCursorPadding},
                    isValid ? kCursorColor : kInvalidCursorColor, kCursorThickness);

  _nameLabel->setString(actor->getFurniture().getName());
  _nameLabel->setTextColor(isValid ? kCursorColor : kInvalidCursorColor);
  _nameLabel->setPosition(std::round(piece.x + size.width / 2),
                          piece.y + size.height + kCursorPadding + kNameLabelGap);
}

void HomeDecor::updateEntryHint() const {
  auto controlHints = getScene()->getControlHints();
  if (controlHints->getCurrentProfile() != ControlHints::Profile::GAME) {
    return;
  }

  const bool shouldShow = isAtHome() && !getScene()->getDialogueManager()->getSubtitles()->isOngoing();
  const bool isShown = controlHints->isShown(kEntryHintKeys);
  if (shouldShow && !isShown) {
    controlHints->insert(kEntryHintKeys, "Decorate");
  } else if (!shouldShow && isShown) {
    controlHints->remove(kEntryHintKeys);
  }
}

void HomeDecor::updateControlHints() {
  optional<ControlHints::Profile> profile;
  if (_state == State::SELECTING) {
    profile = getCurrentActor()->getFurniture().isFixed() ? ControlHints::Profile::DECORATE_SELECT_FIXED
                                                          : ControlHints::Profile::DECORATE_SELECT;
  } else if (_state == State::HOLDING) {
    profile = getCurrentActor()->getFurniture().isOnWall() ? ControlHints::Profile::DECORATE_HOLD_WALL
                                                           : ControlHints::Profile::DECORATE_HOLD_FLOOR;
  }
  if (profile == _controlHintsProfile) {
    return;
  }

  auto controlHints = getScene()->getControlHints();
  if (_controlHintsProfile) {
    // Something else may have been opened on top of it. Try again later.
    if (controlHints->getCurrentProfile() != *_controlHintsProfile) {
      return;
    }
    controlHints->popProfile();
    _controlHintsProfile = nullopt;
  }
  if (profile) {
    controlHints->pushProfile(*profile);
    _controlHintsProfile = profile;
  }
}

}  // namespace requiem
