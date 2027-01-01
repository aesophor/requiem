// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_GAMEPLAY_HOME_DECOR_H_
#define REQUIEM_GAMEPLAY_HOME_DECOR_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <axmol.h>
#include <2d/Label.h>

#include "Controllable.h"
#include "map/object/PlacedFurniture.h"
#include "ui/hud/ControlHints.h"

namespace requiem {

class GameMap;

// The furniture that stands in the player's house, and the decorate mode in which
// the player moves it around. The world stands still in decorate mode.
//
// The room and the pieces it starts with are defined in Data/gameplay/home.json.
// All positions are in pixels, and y goes up from the bottom of the map.
class HomeDecor final : public Controllable {
 public:
  // A placed piece isn't in the player's inventory.
  struct Piece final {
    std::string itemJsonFilePath;
    float x{};  // the bottom left corner of its sprite
    float y{};
    bool isFlipped{};
  };

  enum class State {
    NONE,
    SELECTING,
    HOLDING
  };

  static inline constexpr auto kDecorateKey = ax::EventKeyboard::KeyCode::KEY_B;

  HomeDecor();
  virtual ~HomeDecor() override = default;

  virtual void handleInput() override;  // Controllable, only for decorate mode
  void update(const float delta);

  // The pieces only exist on the map while the player is at home.
  void onGameMapLoaded(const GameMap& gameMap);
  void onGameMapWillBeDestroyed();

  bool isAtHome() const;
  bool isHome(const GameMap& gameMap) const;
  inline const std::string& getTmxMapFilePath() const { return _room.tmxMapFilePath; }
  inline float getFloorY() const { return _room.floorY; }
  inline bool isDecorating() const { return _state != State::NONE; }

  // Enter decorate mode.
  // @return false if the player isn't able to do that right now
  bool startDecorating();
  // The same, but begin with holding this piece. It stays in the inventory until it's placed.
  // This may be called from the pause menu: it starts once the menu is closed.
  // @return false if the player isn't at home
  bool startPlacing(const Furniture& furniture);
  void stopDecorating();

  // Put a piece into the room right away, no matter where the player is.
  // `y` is ignored if it stands on the floor.
  bool addPiece(const std::string& itemJsonFilePath, float x, float y = 0, bool isFlipped = false);
  bool hasPiece(const std::string& itemJsonFilePath) const;

  // The starting pieces have been placed, which happens when the player enters for the first time.
  inline bool isInitialized() const { return _isInitialized; }
  inline const std::vector<Piece>& getPieces() const { return _pieces; }
  // Takes effect the next time that the home map is loaded.
  void restore(bool isInitialized, const std::vector<Piece>& pieces);

  inline State getState() const { return _state; }
  // The selected piece, or the one being held (where it is right now).
  std::optional<Piece> getCurrentPiece() const;
  bool isCurrentPieceNew() const;
  bool isCurrentPieceValid() const;

 private:
  struct Room final {
    std::string tmxMapFilePath;
    float minX{};
    float maxX{};
    float floorY{};
    std::vector<std::pair<float, float>> ceiling;  // {x, y}, from left to right
  };

  // A key that moves the held piece: one pixel at once, then continuously.
  struct Axis final {
    int direction{};
    float heldTime{};
    float remainder{};
  };

  void importRoom();
  void addMissingPieces();
  void showPiece(const Piece& piece);
  void createBodies();
  void destroyBodies();
  void updateZOrders();

  bool canStart() const;
  // Something else is going on, and it isn't about the furniture.
  bool isSceneBusy() const;
  void start();
  void setState(State state);

  void handleSelectingInput();
  void handleHoldingInput();
  void selectNext(int direction);
  void selectNearest(float x);
  void hold(const Piece& piece);
  void placeHeldPiece();
  void cancelHeldPiece();
  void putAwaySelectedPiece();
  void moveHeldPiece(const float delta);
  static int getStep(Axis& axis, int direction, const float delta);

  float getCeilingY(float x) const;
  bool isInsideRoom(const Piece& piece, const ax::Size& size) const;
  PlacedFurniture* getCurrentActor() const;

  void createCursor();
  void updateCursor();
  void updateEntryHint() const;
  void updateControlHints();

  Room _room;
  std::vector<Piece> _startingPieces;

  bool _isInitialized{};
  std::vector<Piece> _pieces;
  std::vector<std::unique_ptr<PlacedFurniture>> _actors;  // of `_pieces`, while at home

  State _state{State::NONE};
  bool _isStartRequested{};
  std::string _requestedItemJsonFilePath;  // the piece to begin with, if any

  size_t _selectedIdx{};
  Piece _heldPiece;
  std::unique_ptr<PlacedFurniture> _newActor;  // while holding a piece from the inventory
  Axis _axisX;
  Axis _axisY;

  ax::DrawNode* _cursor{};
  ax::Label* _nameLabel{};
  std::optional<ControlHints::Profile> _controlHintsProfile;
};

}  // namespace requiem

#endif  // REQUIEM_GAMEPLAY_HOME_DECOR_H_
