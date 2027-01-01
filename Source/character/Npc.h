// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_CHARACTER_NPC_H_
#define REQUIEM_CHARACTER_NPC_H_

#include <optional>
#include <string>
#include <unordered_map>

#include <axmol.h>

#include "Interactable.h"
#include "character/Character.h"
#include "character/NpcController.h"
#include "gameplay/DialogueTree.h"
#include "ui/hud/StatusBar.h"

namespace requiem {

// Npc: Non-player character
// i.e., enemies and allies are all npcs.
class Npc final : public Character, public Interactable {
 public:
  // In addition to Character::FixtureType, the new version defined in Npc.h
  // has the fourth fixture type.
  enum FixtureType {
    BODY,
    FEET,
    WEAPON,
    INTERACTABLE,  // used in player's interaction with Npcs (with FEET fixture)
    FIXTURE_SIZE
  };

  // The "disposition" of an Npc means its "friendliness" toward the player.
  enum class Disposition {
    ALLY,
    ENEMY,
    SIZE
  };

  struct Profile final {
    explicit Profile(const std::filesystem::path& jsonFilePath);

    struct DroppedItemData {
      int chance;
      int minAmount;
      int maxAmount;
    };
    // <json, {chance, minAmount, maxAmount}>
    std::unordered_map<std::string, DroppedItemData> droppedItems;

    std::string dialogueTreeJsonFile;
    std::string friendshipId;  // empty if it's impossible to befriend this npc. See Friendship.h
    Npc::Disposition disposition;
    bool isRespawnable;
    bool isEssential;  // a party member that the story needs: never dies for good, see recoverFromKnockout()
    bool isRecruitable;
    bool isTradable;
    bool shouldSandbox;
    bool canTurnAround;  // false if the sprite includes furniture, e.g. the chair this npc sits on
  };

  explicit Npc(const std::filesystem::path& jsonFilePath);
  virtual ~Npc() override = default;

  virtual bool showOnMap(float x, float y) override;  // Character
  virtual bool removeFromMap() override;  // Character
  virtual void update(const float delta) override;  // Character
  virtual void import(const std::filesystem::path& jsonFilePath) override;  // Character

  virtual void onSetToKill() override;  // Character
  virtual void onKilled() override;  // Character
  virtual void beforeMapChanged() override;  // Character

  virtual bool inflictDamage(Character* target, int damage) override;  // Character
  virtual bool receiveDamage(Character* source, int damage) override;  // Character
  virtual void interact(Interactable* target) override;  // Character

  virtual void onInteract(Character* source) override;  // Interactable
  virtual bool willInteractOnContact() const override;  // Interactable
  virtual void showHintUI() override;  // Interactable
  virtual void hideHintUI() override;  // Interactable


  // An essential party member whose health has dropped to 0 stays down only until the map
  // changes or the player sleeps. This does nothing if it isn't down.
  void recoverFromKnockout();

  void act(const float delta) { _npcController.update(delta); }
  void onTouchingPivotMarker();
  void dropItems();

  void updateDialogueTreeIfNeeded();
  void onDialogueBegin();
  void onDialogueEnd();
  void beginDialogue();
  void beginTrade();
  void beginGiving();

  bool isPlayerLeaderOfParty() const;
  bool isWaitingForPartyLeader() const;
  bool isWaitingForPlayer() const;

  inline Npc::Profile& getNpcProfile() { return _npcProfile; }
  inline DialogueTree& getDialogueTree() { return _dialogueTree; }
  inline Npc::Disposition getDisposition() const { return _disposition; }
  inline NpcController& getNpcController() { return _npcController; }
  void setDisposition(Npc::Disposition disposition);

  inline bool isSandboxing() const { return _npcController.isSandboxing(); }
  inline void setSandboxing(const bool sandboxing) { _npcController.setSandboxing(sandboxing); }

  // The hours (e.g. [18, 23), or past midnight [20, 5)) in which this npc is on the map.
  // They replace setShowDuring*() as long as `condition` holds, see StoryFlags.h
  void setRoutine(const int beginHour, const int endHour, const std::string& condition) {
    _routine = Routine{beginHour, endHour, condition};
  }
  // Villagers can't walk, so they fade in and out when they come and go.
  inline bool isFading() const { return _isShownOnMap && _opacity > 0.0f && _opacity < 1.0f; }
  // Whether there's nothing left to fade out.
  inline bool isOutOfSight() const { return !_isShownOnMap || _isKilled || _opacity <= 0.0f; }

  inline void setShowDuringDawn(const bool showDuringDawn) { _shouldShowDuringDawn = showDuringDawn; }
  inline void setShowDuringDay(const bool showDuringDay) { _shouldShowDuringDay = showDuringDay; }
  inline void setShowDuringDusk(const bool showDuringDusk) { _shouldShowDuringDusk = showDuringDusk; }
  inline void setShowDuringNight(const bool showDuringNight) { _shouldShowDuringNight = showDuringNight; }

 private:
  virtual void defineBody(b2BodyType bodyType,
                          float x,
                          float y,
                          short bodyCategoryBits=0,
                          short bodyMaskBits=0,
                          short feetMaskBits=0,
                          short weaponMaskBits=0) override;  // Character

  virtual void createHintBubbleFx() override;  // Interactable
  virtual void removeHintBubbleFx() override;  // Interactable

  struct Routine final {
    int beginHour{};
    int endHour{};
    std::string condition;
  };

  void updatePresence(const float delta);
  bool shouldShowAtCurrentInGameTime(const InGameTime& inGameTime) const;
  // Whether nothing keeps this npc from leaving the map right now.
  bool canLeave() const;
  void enable();
  void disable();

  Npc::Profile _npcProfile;
  DialogueTree _dialogueTree;
  Npc::Disposition _disposition;
  NpcController _npcController;
  // Which way this npc looked before it turned to the player to talk.
  std::optional<bool> _wasFacingRightBeforeDialogue;

  bool _isEnabled;
  bool _isPresenceInitialized{};  // false until the first update on the current map
  float _opacity{1.0f};
  bool _shouldShowDuringDawn;
  bool _shouldShowDuringDay;
  bool _shouldShowDuringDusk;
  bool _shouldShowDuringNight;
  std::optional<Routine> _routine;

  ax::Sprite* _hintBubbleFxSprite{};
  std::unique_ptr<StatusBar> _floatingHealthBar;
};

}  // namespace requiem

#endif  // REQUIEM_CHARACTER_NPC_H_
