// Copyright (c) 2018-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_CHARACTER_PLAYER_H_
#define REQUIEM_CHARACTER_PLAYER_H_

#include <memory>
#include <string>

#include <box2d/box2d.h>

#include "Assets.h"
#include "Controllable.h"
#include "character/Character.h"
#include "character/PlayerController.h"
#include "item/Equipment.h"
#include "item/Furniture.h"
#include "quest/QuestBook.h"

namespace requiem {

class Player final : public Character, public Controllable {
 public:
  explicit Player(const std::filesystem::path& jsonFilePath);
  virtual ~Player() override = default;

  virtual void update(const float delta) override;  // Character
  virtual bool showOnMap(float x, float y) override;  // Character
  virtual void onKilled() override;  // Character

  virtual bool inflictDamage(Character* target, int damage) override;  // Character
  virtual bool receiveDamage(Character* source, int damage) override;  // Character

  virtual bool addItem(std::shared_ptr<Item> item, int amount=1) override;  // Character
  virtual bool removeItem(Item* item, int amount=1) override;  // Character
  virtual void useItem(Consumable* consumable) override;  // Character
  virtual void discardItem(Item* item, int amount) override;  // Character
  virtual void equip(Equipment* equipment, bool audio = true) override;  // Character
  virtual void unequip(Equipment::Type equipmentType, bool audio = true) override;  // Character
  virtual void interact(Interactable* target) override;  // Character
  virtual void addExp(const int exp) override;  // Character

  virtual void handleInput() override;  // Controllable

  // Fill up health, stamina and magicka.
  void restoreFully();

  // Start placing a piece of furniture from the inventory.
  // @return false if the player can't place furniture here
  bool placeFurniture(Furniture* furniture);

  void updateKillTargetObjectives(Character* killedCharacter);

  // The one that the interact key and the hint are for, or nullptr if there's none.
  Interactable* getAvailableInteractable() const;
  void updateInteractableHint();

  inline QuestBook& getQuestBook() { return _questBook; }
  // False until the player remembers his own name.
  bool isNameKnown();

 private:
  // Tell the player that there's something to pick up.
  void updatePickupHint() const;

  // Run `action` without announcing the items that come and go because of it.
  template <typename Action>
  void withoutAnnouncingItems(const Action& action);

  PlayerController _playerController;
  QuestBook _questBook;
  bool _isAnnouncingItems{true};
};

}  // namespace requiem

#endif  // REQUIEM_CHARACTER_PLAYER_H_
