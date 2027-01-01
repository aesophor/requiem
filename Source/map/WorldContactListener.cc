// Copyright (c) 2018-2024 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "WorldContactListener.h"

#include <algorithm>
#include <limits>

#include <axmol.h>

#include "CallbackManager.h"
#include "Constants.h"
#include "Projectile.h"
#include "character/Character.h"
#include "character/Player.h"
#include "character/Npc.h"
#include "item/Item.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/Logger.h"
#include "util/MathUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

// Whether the feet are on top of a one-way ground, rather than on their way
// up or down through it.
bool isOnTopOfOneWayGround(const b2Fixture& feetFixture, const b2Fixture& groundFixture) {
  // How deep the feet may be in the ground. Resting and landing take less than
  // a centimeter; being caught deeper than this would visibly push them out.
  constexpr float kMaxDepth = .02f;
  // Faster than this, the character is still rising away from the ground.
  constexpr float kMaxRisingSpeed = .3f;

  if (reinterpret_cast<const Character*>(feetFixture.GetUserData().pointer)->isDroppingDown()) {
    return false;
  }

  const auto circle = static_cast<const b2CircleShape*>(feetFixture.GetShape());
  const auto edge = static_cast<const b2EdgeShape*>(groundFixture.GetShape());
  const b2Body* body = feetFixture.GetBody();

  const b2Vec2 a = groundFixture.GetBody()->GetWorldPoint(edge->m_vertex1);
  const b2Vec2 b = groundFixture.GetBody()->GetWorldPoint(edge->m_vertex2);
  b2Vec2 normal = b2Cross(1.0f, b - a);
  normal.Normalize();
  if (normal.y < 0) {
    normal = -normal;
  }

  const b2Vec2 center = body->GetWorldPoint(circle->m_p);
  if (b2Dot(center - a, normal) <= 0) {
    return false;
  }

  // Measure from the edge itself, as the feet may be resting on one of its ends.
  const float t = b2Clamp(b2Dot(center - a, b - a) / b2DistanceSquared(a, b), 0.0f, 1.0f);
  if (b2Distance(center, a + t * (b - a)) < circle->m_radius - kMaxDepth) {
    return false;
  }

  const b2Vec2& velocity = body->GetLinearVelocity();
  return velocity.y <= 0 || b2Dot(velocity, normal) <= kMaxRisingSpeed;
}

}  // namespace

void WorldContactListener::BeginContact(b2Contact* contact) {
  b2Fixture* fixtureA = contact->GetFixtureA();
  b2Fixture* fixtureB = contact->GetFixtureB();

  int cDef = fixtureA->GetFilterData().categoryBits | fixtureB->GetFilterData().categoryBits;
  switch (cDef) {
    // When a character lands on the ground, make following changes.
    case category_bits::kFeet | category_bits::kGround: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* groundFixture = GetTargetFixture(category_bits::kGround, fixtureA, fixtureB);

      // Bumping into the ground from below isn't landing. Neither is passing through a one-way ground, see PreSolve().
      if (feetFixture && groundFixture &&
          (!GameMap::isOneWayGround(*groundFixture) || isOnTopOfOneWayGround(*feetFixture, *groundFixture)) &&
          Character::isSupportedByContact(*contact, *feetFixture)) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        c->landOnGround();

        b2EdgeShape* shape = dynamic_cast<b2EdgeShape*>(groundFixture->GetShape());
        if (shape) {
          const optional<float> slope = math_util::getSlope(shape->m_vertex1, shape->m_vertex2);
          if (slope.has_value()) {
            const float degree = math_util::rad2Deg(std::atan(*slope));
            c->setGroundAngle(degree);
          }
        }
      }
      break;
    }
    // When a character lands on a platform, make following changes.
    case category_bits::kFeet | category_bits::kPlatform: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      if (feetFixture && feetFixture->GetBody()->GetLinearVelocity().y < -.01f) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        c->landOnPlatform();
      }
      break;
    }
    // When a player bumps into an enemy, the enemy will inflict damage to the player and knock it back.
    case category_bits::kPlayer | category_bits::kEnemy: {
      b2Fixture* playerFixture = GetTargetFixture(category_bits::kPlayer, fixtureA, fixtureB);
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);

      if (playerFixture && enemyFixture) {
        Character* player = reinterpret_cast<Character*>(playerFixture->GetUserData().pointer);
        Character* enemy = reinterpret_cast<Character*>(enemyFixture->GetUserData().pointer);
        player->onBodyContactWithEnemyBody(enemy);
      }
      break;
    }
    // When an ally Npc bumps into an enemy, the enemy will inflict damage to the ally and knock it back.
    case category_bits::kNpc | category_bits::kEnemy: {
      b2Fixture* npcFixture = GetTargetFixture(category_bits::kNpc, fixtureA, fixtureB);
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);

      if (npcFixture && enemyFixture) {
        Character* npc = reinterpret_cast<Character*>(npcFixture->GetUserData().pointer);
        Character* enemy = reinterpret_cast<Character*>(enemyFixture->GetUserData().pointer);
        npc->onBodyContactWithEnemyBody(enemy);
      }
      break;
    }

    case category_bits::kEnemy | category_bits::kPivotMarker: {
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);
      if (enemyFixture) {
        Npc* npc = reinterpret_cast<Npc*>(enemyFixture->GetUserData().pointer);
        npc->onTouchingPivotMarker();
      }
      break;
    }

    // Set enemy as player's current target (so player can inflict damage to enemy).
    case category_bits::kMeleeWeapon | category_bits::kEnemy: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);

      if (weaponFixture && enemyFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* enemy = reinterpret_cast<Character*>(enemyFixture->GetUserData().pointer);
        attacker->getInRangeTargets().insert(enemy);
        attacker->onMeleeWeaponContactWithEnemyBody(enemy);
      }
      break;
    }
    // Set player as enemy's current target (so enemy can inflict damage to player).
    case category_bits::kMeleeWeapon | category_bits::kPlayer: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* playerFixture = GetTargetFixture(category_bits::kPlayer, fixtureA, fixtureB);

      if (weaponFixture && playerFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* player = reinterpret_cast<Character*>(playerFixture->GetUserData().pointer);
        attacker->getInRangeTargets().insert(player);
        attacker->onMeleeWeaponContactWithEnemyBody(player);
      }
      break;
    }
    // Set Npc as enemy's current target (so enemy can inflict damage to the Npc).
    case category_bits::kMeleeWeapon | category_bits::kNpc: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* npcFixture = GetTargetFixture(category_bits::kNpc, fixtureA, fixtureB);

      if (weaponFixture && npcFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* npc = reinterpret_cast<Character*>(npcFixture->GetUserData().pointer);
        attacker->getInRangeTargets().insert(npc);
        attacker->onMeleeWeaponContactWithEnemyBody(npc);
      }
      break;
    }
    // Add the item to character's _inRangeItems set (so they can pick them up).
    case category_bits::kFeet | category_bits::kItem: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* itemFixture = GetTargetFixture(category_bits::kItem, fixtureA, fixtureB);

      if (feetFixture && itemFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        Item* i = reinterpret_cast<Item*>(itemFixture->GetUserData().pointer);
        c->getInRangeItems().insert(i);
      }
      break;
    }
    // When a character gets close to a portal, register it to the character.
    case category_bits::kFeet | category_bits::kPortal: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* portalFixture = GetTargetFixture(category_bits::kPortal, fixtureA, fixtureB);

      if (feetFixture && portalFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        GameMap::Portal* p = reinterpret_cast<GameMap::Portal*>(portalFixture->GetUserData().pointer);
        c->setPortal(p);

        if (p->willInteractOnContact()) {
          CallbackManager::the().runAfter([c, p](const CallbackManager::CallbackId) {
            c->interact(p);
          }, .1f);
        } else if (!p->willInteractOnContact() && dynamic_cast<Player*>(c)) {
          p->showHintUI();
        }
      }
      break;
    }
    // When a character gets close to an interactable object or NPC, register it to the character.
    case category_bits::kFeet | category_bits::kInteractable: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* interactableFixture = GetTargetFixture(category_bits::kInteractable, fixtureA, fixtureB);

      if (feetFixture && interactableFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        Interactable* i = reinterpret_cast<Interactable*>(interactableFixture->GetUserData().pointer);

        if (i->willInteractOnContact()) {
          CallbackManager::the().runAfter([c, i](const CallbackManager::CallbackId) {
            c->interact(i);
          }, .1f);
        }

        list<Interactable*>& interactables = c->getInRangeInteractables();
        // Those which are activated on contact don't need the interact key,
        // so they must not get in the way of those which do.
        auto it = interactables.end();
        if (!i->willInteractOnContact()) {
          it = std::find_if(interactables.begin(), interactables.end(),
                            [](const Interactable* other) { return other->willInteractOnContact(); });
        }
        interactables.insert(it, i);

        if (auto player = dynamic_cast<Player*>(c)) {
          player->updateInteractableHint();
        }
      }
      break;
    }
    // When a project tile hits the player, play onHitAnimation and inflict damage.
    case category_bits::kProjectile | category_bits::kPlayer: {
      b2Fixture* projectileFixture = GetTargetFixture(category_bits::kProjectile, fixtureA, fixtureB);
      b2Fixture* playerFixture = GetTargetFixture(category_bits::kPlayer, fixtureA, fixtureB);

      if (projectileFixture && playerFixture) {
        DynamicActor* p = reinterpret_cast<DynamicActor*>(projectileFixture->GetUserData().pointer);
        Character* c = reinterpret_cast<Character*>(playerFixture->GetUserData().pointer);

        Projectile* missile = dynamic_cast<Projectile*>(p);
        if (missile->getUser() == c ||
            c->getParty()->hasMember(missile->getUser()->getCharacterProfile().jsonFilePath)) {
          contact->SetEnabled(false);
          return;
        }

        missile->onHit(c);
      }
      break;
    }
    // When a project tile hits an enemy, play onHitAnimation and inflict damage.
    case category_bits::kProjectile | category_bits::kEnemy: {
      b2Fixture* projectileFixture = GetTargetFixture(category_bits::kProjectile, fixtureA, fixtureB);
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);

      if (projectileFixture && enemyFixture) {
        DynamicActor* p = reinterpret_cast<DynamicActor*>(projectileFixture->GetUserData().pointer);
        Character* c = reinterpret_cast<Character*>(enemyFixture->GetUserData().pointer);

        Projectile* missile = dynamic_cast<Projectile*>(p);
        if (missile->getUser() == c) {
          contact->SetEnabled(false);
          return;
        }
        missile->onHit(c);
      }
      break;
    }
    case category_bits::kProjectile | category_bits::kGround: {
      b2Fixture* projectileFixture = GetTargetFixture(category_bits::kProjectile, fixtureA, fixtureB);
      b2Fixture* groundFixture = GetTargetFixture(category_bits::kGround, fixtureA, fixtureB);

      if (projectileFixture && groundFixture) {
        DynamicActor* p = reinterpret_cast<DynamicActor*>(projectileFixture->GetUserData().pointer);
        Projectile* missile = dynamic_cast<Projectile*>(p);
        if (missile) {
          missile->onHit(nullptr);
        }
      }
      break;
    }
    case category_bits::kProjectile | category_bits::kWall: {
      b2Fixture* projectileFixture = GetTargetFixture(category_bits::kProjectile, fixtureA, fixtureB);
      b2Fixture* wallFixture = GetTargetFixture(category_bits::kWall, fixtureA, fixtureB);

      if (projectileFixture && wallFixture) {
        DynamicActor* p = reinterpret_cast<DynamicActor*>(projectileFixture->GetUserData().pointer);
        Projectile* missile = dynamic_cast<Projectile*>(p);
        if (missile) {
          missile->onHit(nullptr);
        }
      }
      break;
    }
    default:
      break;
  }
}

void WorldContactListener::EndContact(b2Contact* contact) {
  b2Fixture* fixtureA = contact->GetFixtureA();
  b2Fixture* fixtureB = contact->GetFixtureB();

  int cDef = fixtureA->GetFilterData().categoryBits | fixtureB->GetFilterData().categoryBits;
  switch (cDef) {
    // When a character leaves the ground, make following changes.
    case category_bits::kFeet | category_bits::kGround: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      if (feetFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        c->setOnGround(false);
        c->setGroundAngle(0.0f);
      }
      break;
    }
    // When a character leaves the platform, make following changes.
    case category_bits::kFeet | category_bits::kPlatform: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      if (feetFixture && feetFixture->GetBody()->GetLinearVelocity().y < -.5f) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        c->setOnPlatform(false);
      }
      break;
    }
    // Clear player's current target (so player cannot inflict damage to enemy from a distance).
    case category_bits::kMeleeWeapon | category_bits::kEnemy: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* enemyFixture = GetTargetFixture(category_bits::kEnemy, fixtureA, fixtureB);

      if (weaponFixture && enemyFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* enemy = reinterpret_cast<Character*>(enemyFixture->GetUserData().pointer);
        attacker->getInRangeTargets().erase(enemy);
      }
      break;
    }
    // Clear enemy's current target (so enemy cannot inflict damage to player from a distance).
    case category_bits::kMeleeWeapon | category_bits::kPlayer: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* playerFixture = GetTargetFixture(category_bits::kPlayer, fixtureA, fixtureB);

      if (weaponFixture && playerFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* player = reinterpret_cast<Character*>(playerFixture->GetUserData().pointer);
        attacker->getInRangeTargets().erase(player);
      }
      break;
    }
    // Clear enemy's current target (so enemy cannot inflict damage to npc from a distance).
    case category_bits::kMeleeWeapon | category_bits::kNpc: {
      b2Fixture* weaponFixture = GetTargetFixture(category_bits::kMeleeWeapon, fixtureA, fixtureB);
      b2Fixture* npcFixture = GetTargetFixture(category_bits::kNpc, fixtureA, fixtureB);

      if (weaponFixture && npcFixture) {
        Character* attacker = reinterpret_cast<Character*>(weaponFixture->GetUserData().pointer);
        Character* npc = reinterpret_cast<Character*>(npcFixture->GetUserData().pointer);
        attacker->getInRangeTargets().erase(npc);
      }
      break;
    }
    // Remove the item from character's _inRangeItems set.
    case category_bits::kFeet | category_bits::kItem: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* itemFixture = GetTargetFixture(category_bits::kItem, fixtureA, fixtureB);

      if (feetFixture && itemFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        Item* i = reinterpret_cast<Item*>(itemFixture->GetUserData().pointer);
        c->getInRangeItems().erase(i);
      }
      break;
    }
    // When a character leaves an interactable object, clear it from the character.
    case category_bits::kFeet | category_bits::kPortal: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* portalFixture = GetTargetFixture(category_bits::kPortal, fixtureA, fixtureB);

      if (feetFixture && portalFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        GameMap::Portal* p = reinterpret_cast<GameMap::Portal*>(portalFixture->GetUserData().pointer);
        c->setPortal(nullptr);
        p->hideHintUI();
      }
      break;
    }
    // When a character leaves an interactable object, clear it from the character.
    case category_bits::kFeet | category_bits::kInteractable: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* interactableFixture = GetTargetFixture(category_bits::kInteractable, fixtureA, fixtureB);

      if (feetFixture && interactableFixture) {
        Character* c = reinterpret_cast<Character*>(feetFixture->GetUserData().pointer);
        Interactable* i = reinterpret_cast<Interactable*>(interactableFixture->GetUserData().pointer);
        c->getInRangeInteractables().remove(i);

        // The hints are only for the player.
        if (auto player = dynamic_cast<Player*>(c)) {
          i->hideHintUI();
          player->updateInteractableHint();
        }
      }
      break;
    }
    default:
      break;
  }
}

void WorldContactListener::PreSolve(b2Contact* contact, const b2Manifold* oldManifold) {
  b2Fixture* fixtureA = contact->GetFixtureA();
  b2Fixture* fixtureB = contact->GetFixtureB();

  int cDef = fixtureA->GetFilterData().categoryBits | fixtureB->GetFilterData().categoryBits;
  switch (cDef) {
    // Allow player to pass through platforms and collide on the way down.
    case category_bits::kFeet | category_bits::kPlatform: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* platform = GetTargetFixture(category_bits::kPlatform, fixtureA, fixtureB);

      // The character has just jumped down from this platform, or from one nearby.
      if (reinterpret_cast<const Character*>(feetFixture->GetUserData().pointer)->isDroppingDown()) {
        contact->SetEnabled(false);
        break;
      }

      const auto& playerPos = feetFixture->GetBody()->GetPosition();
      const auto& platformPos = platform->GetBody()->GetPosition();

      auto platformShape = static_cast<b2PolygonShape*>(platform->GetShape());
      float platformMinX = numeric_limits<float>::max();
      float platformMaxX = numeric_limits<float>::lowest();
      for (int i = 0; i < 4; i++) {
        b2Vec2 point = platformShape->m_vertices[i];
        point.x += platformPos.x;
        point.y += platformPos.y;

        platformMinX = std::min(platformMinX, point.x);
        platformMaxX = std::max(platformMaxX, point.x);
      }

      // Enable contact if the player is about to land on the platform.
      contact->SetEnabled(playerPos.x > platformMinX &&
                          playerPos.x < platformMaxX &&
                          playerPos.y > platformPos.y + kPlatformLandingOffset);
      break;
    }
    // The same for floating stairs. Bumping into them would stop the jump and
    // shove the character sideways.
    case category_bits::kFeet | category_bits::kGround: {
      b2Fixture* feetFixture = GetTargetFixture(category_bits::kFeet, fixtureA, fixtureB);
      b2Fixture* groundFixture = GetTargetFixture(category_bits::kGround, fixtureA, fixtureB);

      if (GameMap::isOneWayGround(*groundFixture)) {
        contact->SetEnabled(isOnTopOfOneWayGround(*feetFixture, *groundFixture));
      }
      break;
    }
    default:
      break;
  }
}

void WorldContactListener::PostSolve(b2Contact* contact, const b2ContactImpulse* impulse) {

}

b2Fixture* WorldContactListener::GetTargetFixture(short targetCategoryBits, b2Fixture* f1, b2Fixture* f2) const {
  b2Fixture* targetFixture = nullptr;

  if (f1->GetFilterData().categoryBits == targetCategoryBits) {
    targetFixture = f1;
  } else if (f2->GetFilterData().categoryBits == targetCategoryBits) {
    targetFixture = f2;
  }
  return targetFixture;
}

}  // namespace requiem
