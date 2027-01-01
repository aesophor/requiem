// Copyright (c) 2027 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_MAP_OBJECT_PLACED_FURNITURE_H_
#define REQUIEM_MAP_OBJECT_PLACED_FURNITURE_H_

#include <string>

#include <axmol.h>

#include "DynamicActor.h"
#include "Interactable.h"
#include "item/Furniture.h"

namespace requiem {

// A piece of furniture that stands in the player's house. It never blocks the way.
// Unlike other actors, its position is the bottom left corner of its sprite, in pixels.
class PlacedFurniture final : public DynamicActor, public Interactable {
 public:
  explicit PlacedFurniture(const std::string& itemJsonFilePath);
  virtual ~PlacedFurniture() override = default;

  virtual bool showOnMap(float x, float y) override;  // DynamicActor
  virtual void setPosition(float x, float y) override;  // DynamicActor
  virtual void update(const float) override {}  // DynamicActor

  virtual void onInteract(Character* user) override;  // Interactable
  virtual bool willInteractOnContact() const override { return false; }  // Interactable
  virtual void showHintUI() override;  // Interactable
  virtual void hideHintUI() override;  // Interactable

  // Make it interactable for those who stand in front of it (if it does anything at all).
  // Call destroyBody() to undo this.
  void createBody(float floorY);

  void setFlipped(bool isFlipped);
  void setZOrder(int zOrder);
  ax::Size getSize() const;
  inline const Furniture& getFurniture() const { return _furniture; }

 protected:
  virtual void createHintBubbleFx() override {}  // Interactable
  virtual void removeHintBubbleFx() override {}  // Interactable

 private:
  const Furniture _furniture;
};

}  // namespace requiem

#endif  // REQUIEM_MAP_OBJECT_PLACED_FURNITURE_H_
