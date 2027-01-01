// Copyright (c) 2023-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "NpcController.h"

#include <cmath>

#include "Constants.h"
#include "character/Npc.h"
#include "combat/CombatMotion.h"
#include "combat/ComboSystem.h"
#include "map/GameMap.h"
#include "map/GameMapManager.h"
#include "scene/GameScene.h"
#include "scene/SceneManager.h"
#include "util/RandUtil.h"

using namespace std;
USING_NS_AX;

namespace requiem {

namespace {

constexpr float kAllyTeleportDist = 2.5f;
constexpr float kAllyFollowDist = .75f;
constexpr float kMoveDestFollowDist = .2f;
constexpr float kJumpCheckInterval = .5f;
constexpr float kActivateRandomSkillInterval = 3.0f;

// Navigation
constexpr float kUnreachableTeleportDelay = 3.0f;
constexpr float kMinTeleportSafeTime = .1f;
constexpr float kTeleportHeight = .05f;
constexpr float kStandingStillMaxSpeed = .05f;
constexpr float kMinReplanInterval = .25f;
constexpr float kUnreachableReplanInterval = 1.0f;
constexpr int kMaxStepFailures = 3;
constexpr float kBlockedStepDuration = 5.0f;
constexpr float kSameStepTolerance = .1f;
constexpr float kApproachTimeoutFactor = 2.0f;
constexpr float kApproachTimeoutSlack = 2.0f;
constexpr float kMinAssumedMoveSpeed = .05f;
constexpr float kAirTimeoutFactor = 1.5f;
constexpr float kAirTimeoutSlack = 1.0f;
constexpr float kMinAirTime = .1f;
constexpr float kLandedMaxSpeedY = .5f;
constexpr float kLandedConfirmTime = .05f;
constexpr float kMinStandTime = .1f;
constexpr float kMaxUnplannedAirTime = 2.0f;
constexpr float kWalkOffTolerance = .15f;
constexpr float kWaitMargin = .1f;
constexpr float kLedgeStopDist = .15f;  // how far characters slide on after they stop walking
constexpr float kWalkStraightMinDist = .2f;
constexpr float kFacingDeadzone = .05f;
constexpr float kTargetSurfaceDebounceTime = .1f;
// A jump() that wasn't refused leaves us with at least this much of the jump speed.
constexpr float kJumpedSpeedRatio = .5f;
// Nobody moves this far within a frame, unless teleported (or it's somebody else).
constexpr float kTeleportDetectDist = 1.0f;
constexpr float kTargetJumpDetectDist = .5f;
// The world is stepped by this much per update() no matter how long the
// frame took (see GameScene::update()), so that's how fast anything that is
// measured against the physics (air time, timeouts of a step) must tick.
constexpr float kNavTimeStep = 1.0f / kFps;

bool isSameStep(const PathFinder::Step& lhs, const PathFinder::Step& rhs) {
  return lhs.action == rhs.action && lhs.from == rhs.from && lhs.to == rhs.to &&
         std::abs(lhs.takeoff.x - rhs.takeoff.x) <= kSameStepTolerance;
}

// The lowest point of the feet fixture, which is what PathFinder works with.
b2Vec2 getFeetPos(Character& character) {
  const b2Vec2& pos = character.getBody()->GetPosition();
  return {pos.x, pos.y - character.getCharacterProfile().bodyHeight / 2.f / kPpm};
}

// Whether the feet really rest on ground or on a platform. Unlike
// PathFinder::locateSurface() this isn't fooled by passing through a
// platform, and unlike Character's flags it can't be stale.
bool isFeetOnSurface(Character& character) {
  const b2Body* body = character.getBody();
  const b2Fixture* feetFixture = character.getFixtures()[Character::FixtureType::FEET];
  if (!body || !feetFixture || character.isDroppingDown()) {
    return false;
  }

  for (const b2ContactEdge* edge = body->GetContactList(); edge; edge = edge->next) {
    const b2Contact* contact = edge->contact;
    if (!contact->IsTouching() || !contact->IsEnabled()) {
      continue;
    }

    const b2Fixture* fixtureA = contact->GetFixtureA();
    const b2Fixture* fixtureB = contact->GetFixtureB();
    const b2Fixture* other = (fixtureA == feetFixture) ? fixtureB : (fixtureB == feetFixture) ? fixtureA : nullptr;
    if (!other) {
      continue;
    }

    const auto categoryBits = other->GetFilterData().categoryBits;
    if (categoryBits == category_bits::kPlatform ||
        (categoryBits == category_bits::kGround && Character::isSupportedByContact(*contact, *feetFixture))) {
      return true;
    }
  }
  return false;
}

void walk(Character& character, const bool towardsRight) {
  (towardsRight) ? character.moveRight() : character.moveLeft();
}

}  // namespace

// This Npc may perform one of the following actions:
// (1) Has `_lockedOnTarget` and `_lockedOnTarget` is not dead yet:
//     a. target is within attack range -> attack()
//     b. target not within attack range -> moveToTarget()
// (2) Has `_lockedOnTarget` but `_lockedOnTarget` is dead:
//     a. target belongs to a party -> try to select other member as new _lockedOnTarget
//     b. target doesnt belong to any party -> clear _lockedOnTarget
// (3) If too far away from the party leader, or there has been no way to
//     the leader for a while, teleport to the leader.
// (4) Has a target destination (_moveDest) to travel to
// (5) Is following another Character -> moveToTarget()
// (6) Sandboxing (just moving around wasting its time) -> moveRandomly()
void NpcController::update(const float delta) {
  // The navigation state is only good while moveToTarget() drives it every
  // frame. Once that stops (attacking, target in range, sandboxing...), the
  // plan and any half-done step are worthless.
  const bool wasNavTicked = _isNavTicked;
  _isNavTicked = false;
  if (!wasNavTicked && _nav.isActive) {
    resetNavigation(/*shouldForgetFailedStep=*/false);
  }
  _blockedStepTimer = std::max(0.f, _blockedStepTimer - delta);
  _replanCooldown = std::max(0.f, _replanCooldown - delta);

  const auto party = _npc.getParty();
  const bool isTeleportSafe = party && party->getLeader()->getBody() && isSafeToTeleportTo(party->getLeader());
  _teleportSafeTimer = isTeleportSafe ? _teleportSafeTimer + kNavTimeStep : 0;

  if (_npc.isKilled() || _npc.isSetToKill() || _npc.isAttacking()) {
    return;
  }

  Character* lockedOnTarget = _npc.getLockedOnTarget();
  if (lockedOnTarget && !lockedOnTarget->isSetToKill()) {
    auto& skillbook = _npc.getSkillBook()[Skill::Type::MAGIC];
    if (skillbook.size() && _activateSkillTimer >= kActivateRandomSkillInterval) {
      Skill* skill = skillbook.front();
      _npc.activateSkill(skill);
      _activateSkillTimer = 0;
    } else if (_npc.getInRangeTargets().contains(lockedOnTarget)) {
      const optional<Character::State> attackState = _npc.getCombatSystem().determineNextAttackState();
      if (!attackState.has_value()) {
        _npc.attack();
        return;
      }
      if (!handleCombatMotion(_npc, *attackState)) {
        VGLOG(LOG_ERR, "Failed to handle combat motion, character: [%s], attackState: [%d]",
              _npc.getCharacterProfile().jsonFilePath.c_str(), *attackState);
      }
    } else if (!_npc.isUsingSkill()) {
      moveToTarget(delta, lockedOnTarget, _npc.getCharacterProfile().attackRange / kPpm, NavTarget::LOCKED_ON);
    }
    _activateSkillTimer += delta;
  } else if (lockedOnTarget && lockedOnTarget->isSetToKill()) {
    Character* killedTarget = lockedOnTarget;
    _npc.setLockedOnTarget(nullptr);
    findNewLockedOnTargetFromParty(killedTarget);
  } else if (_npc.getParty() &&
             !_npc.isWaitingForPartyLeader() &&
             (isTooFarAwayFromTarget(_npc.getParty()->getLeader()) ||
              _nav.unreachableTimer > kUnreachableTeleportDelay) &&
             _teleportSafeTimer >= kMinTeleportSafeTime) {
    clearMoveDest();
    resetNavigation();
    _npc.teleportToTarget(getTeleportPos(_npc.getParty()->getLeader()));
    _npc.getBody()->SetLinearVelocity({0, 0});
    _npc.getBody()->SetAwake(true);
  } else if (_moveDest.x || _moveDest.y) {
    moveToTarget(delta, _moveDest, kMoveDestFollowDist, NavTarget::MOVE_DEST);
  } else if (_npc.getParty() && !_npc.isWaitingForPartyLeader()) {
    moveToTarget(delta, _npc.getParty()->getLeader(), kAllyFollowDist, NavTarget::PARTY_LEADER);
  } else if (_isSandboxing) {
    moveRandomly(delta, 0, 5, 0, 5);
  }
}

void NpcController::setMoveDest(const b2Vec2& targetPos, function<void()> onArrivalAtTarget) {
  _moveDest = targetPos;
  _onArrivalAtMoveDest = std::move(onArrivalAtTarget);
}

void NpcController::findNewLockedOnTargetFromParty(const Character* killedTarget) {
  if (!killedTarget->getParty()) {
    return;
  }

  for (auto member : killedTarget->getParty()->getLeaderAndMembers()) {
    if (!member->isSetToKill() && member->getBody()) {
      _npc.setLockedOnTarget(member);
      return;
    }
  }
}

// Not while `target` is mid-air (we may end up in the spikes that it's jumping
// over), or while it's standing in a trap itself.
bool NpcController::isSafeToTeleportTo(Character* target) const {
  const PathFinder* pathFinder = getPathFinder();
  if (!pathFinder || pathFinder->getNumSurfaces() == 0) {
    return true;
  }

  const b2Vec2 feetPos = getFeetPos(*target);
  if (pathFinder->isTouchingHazard(feetPos, target->getCharacterProfile().bodyWidth / 2.f / kPpm)) {
    return false;
  }

  const optional<PathFinder::SurfaceId> surface = pathFinder->locateSurface(feetPos);
  if (!surface) {
    // Not somewhere that the graph knows, e.g. on top of a wall, so it has to
    // be standing still. Otherwise it's mid-air, or stepping off a ledge.
    return target->getBody()->GetLinearVelocity().Length() < kStandingStillMaxSpeed;
  }
  return isFeetOnSurface(*target) && !pathFinder->isHazardous(*surface);
}

// Next to `target`, but not at the very end of what it stands on: we'd fall off.
b2Vec2 NpcController::getTeleportPos(Character* target) const {
  b2Vec2 pos = target->getBody()->GetPosition();
  const PathFinder* pathFinder = getPathFinder();
  const optional<PathFinder::SurfaceId> surface =
      pathFinder ? pathFinder->locateSurface(getFeetPos(*target)) : std::nullopt;
  if (!surface) {
    return pos;
  }

  float minX = pathFinder->getSurfaceMinX(*surface) + kWaitMargin;
  float maxX = pathFinder->getSurfaceMaxX(*surface) - kWaitMargin;
  if (minX > maxX) {
    minX = maxX = (minX + maxX) / 2;
  }
  const float x = std::clamp(pos.x, minX, maxX);
  if (x != pos.x) {
    // A bit above the surface, as a circle rests higher on a slope.
    pos = {x, pathFinder->getSurfaceY(*surface, x) + _npc.getCharacterProfile().bodyHeight / 2.f / kPpm + kTeleportHeight};
  }
  return pos;
}

bool NpcController::isTooFarAwayFromTarget(const Character* target) const {
  const b2Vec2& thisPos = _npc.getBody()->GetPosition();
  const b2Vec2& targetPos = target->getBody()->GetPosition();

  return std::hypotf(targetPos.x - thisPos.x, targetPos.y - thisPos.y) > kAllyTeleportDist;
}

void NpcController::moveToTarget(const float delta, Character* target, const float followDist,
                                 const NavTarget targetKind) {
  if (!target->getBody()) {
    VGLOG(LOG_WARN, "Unable to move to target: %s (b2body missing)",
                    target->getCharacterProfile().name.c_str());
    return;
  }

  moveToTargetImpl(delta, target->getBody()->GetPosition(), followDist, target, targetKind);
}

void NpcController::moveToTarget(const float delta, const b2Vec2& targetPos, const float followDist,
                                 const NavTarget targetKind) {
  moveToTargetImpl(delta, targetPos, followDist, /*target=*/nullptr, targetKind);
}

// `target` is only used during this call (to tell whether it's mid-air).
void NpcController::moveToTargetImpl(const float delta, const b2Vec2& targetPos, const float followDist,
                                     Character* target, const NavTarget targetKind) {
  const b2Body* body = _npc.getBody();
  if (!body) {
    return;
  }

  PathFinder* pathFinder = getPathFinder();
  beginNavigationTick(pathFinder, targetPos, targetKind);

  // Finish an in-progress jump, fall or drop first: there's nothing else to
  // decide mid-air, and replanning there would leave us without a surface.
  if (pathFinder && _nav.phase == NavPhase::AIRBORNE) {
    updateAirborneStep(*pathFinder);
    return;
  }

  // Once we're rolling over a ledge there's no way back either: stopping there
  // would make us fall straight down instead of to where we've planned to land.
  const bool isWalkingOff = pathFinder && _nav.hasPlan && _nav.hasReachedTakeoff;

  const b2Vec2& thisPos = body->GetPosition();
  if (!isWalkingOff && std::hypotf(targetPos.x - thisPos.x, targetPos.y - thisPos.y) <= followDist) {
    const function<void()> onArrival = std::move(_onArrivalAtMoveDest);
    clearMoveDest();
    _nav.hasPlan = false;
    _nav.isUnreachable = false;
    _nav.unreachableTimer = 0;

    if (onArrival) {
      onArrival();
      // It may have removed us from the map, e.g. to wait for the leader elsewhere.
      if (!_npc.getBody()) {
        return;
      }
    }
    if (pathFinder) {
      stopBeforeLedge(*pathFinder);
    }
    return;
  }

  // Same surface, or no navigation data: walk straight towards the target.
  if (!pathFinder || !navigate(delta, *pathFinder, targetPos, target)) {
    walkStraightTowards(delta, targetPos, /*shouldJumpIfStucked=*/true);
  }
}

void NpcController::walkStraightTowards(const float delta, const b2Vec2& targetPos, const bool shouldJumpIfStucked) {
  const b2Vec2& thisPos = _npc.getBody()->GetPosition();
  if (std::abs(targetPos.x - thisPos.x) > kWalkStraightMinDist) {
    const bool isTargetOnTheRight = targetPos.x > thisPos.x;
    if (isHazardAhead(isTargetOnTheRight)) {
      _npc.getBody()->SetLinearVelocity({0, _npc.getBody()->GetLinearVelocity().y});
      _npc.setFacingRight(isTargetOnTheRight);
      return;
    }
    walk(_npc, isTargetOnTheRight);
  }

  // Sometimes when two Npcs are too close to each other,
  // they will stuck in the same place, unable to attack each other.
  // This is most likely because they are facing at the wrong direction.
  _npc.setFacingRight(targetPos.x > thisPos.x);

  if (shouldJumpIfStucked) {
    jumpIfStucked(delta, kJumpCheckInterval);
  }
}

// Like walkStraightTowards(), but stays on `surface`. A target that has just
// jumped off it still counts as being on it until it lands. Going after it in
// a straight line would make us walk off the ledge, e.g. into spikes.
void NpcController::walkWithinSurface(const float delta, const PathFinder& pathFinder,
                                      const PathFinder::SurfaceId surface, const b2Vec2& targetPos,
                                      const bool canJumpIfStucked) {
  float minX = pathFinder.getSurfaceMinX(surface) + kWaitMargin;
  float maxX = pathFinder.getSurfaceMaxX(surface) - kWaitMargin;
  if (minX > maxX) {
    minX = maxX = (minX + maxX) / 2;
  }

  const float x = std::clamp(targetPos.x, minX, maxX);
  const bool isTargetWithin = x == targetPos.x;
  walkStraightTowards(delta, {x, targetPos.y}, /*shouldJumpIfStucked=*/canJumpIfStucked && isTargetWithin);
  _npc.setFacingRight(targetPos.x > _npc.getBody()->GetPosition().x);
}

// Whether we're about to walk into a trap. False if we're already in one, so
// that we get out of it.
bool NpcController::isHazardAhead(const bool towardsRight) const {
  const PathFinder* pathFinder = getPathFinder();
  if (!pathFinder) {
    return false;
  }
  const b2Vec2 feetPos = getFeetPos(_npc);
  const b2Vec2 nextPos{feetPos.x + (towardsRight ? kLedgeStopDist : -kLedgeStopDist), feetPos.y};
  const float feetRadius = _npc.getCharacterProfile().bodyWidth / 2.f / kPpm;
  return pathFinder->isTouchingHazard(nextPos, feetRadius) && !pathFinder->isTouchingHazard(feetPos, feetRadius);
}

// Characters slide on for a bit after they stop walking, in particular on
// platforms. Don't let that carry us over a ledge.
void NpcController::stopBeforeLedge(const PathFinder& pathFinder) {
  b2Body* body = _npc.getBody();
  const float velocityX = body->GetLinearVelocity().x;
  const optional<PathFinder::SurfaceId> surface = pathFinder.locateSurface(getFeetPos(_npc));
  if (velocityX == 0 || !surface || !isFeetOnSurface(_npc)) {
    return;
  }

  const float x = body->GetPosition().x;
  const float dist = velocityX > 0 ? pathFinder.getSurfaceMaxX(*surface) - x : x - pathFinder.getSurfaceMinX(*surface);
  if (dist < kLedgeStopDist) {
    body->SetLinearVelocity({0, body->GetLinearVelocity().y});
  }
}

PathFinder* NpcController::getPathFinder() const {
  auto gmMgr = SceneManager::the().getCurrentScene<GameScene>()->getGameMapManager();
  GameMap* gameMap = gmMgr ? gmMgr->getGameMap() : nullptr;
  return gameMap ? &gameMap->getPathFinder() : nullptr;
}

void NpcController::resetNavigation(const bool shouldForgetFailedStep) {
  _nav = Navigation{};

  if (shouldForgetFailedStep) {
    _hasFailedStep = false;
    _numStepFailures = 0;
    _blockedStepTimer = 0;
    _replanCooldown = 0;
  }
}

// Drops whatever the navigation state can no longer rely on.
void NpcController::beginNavigationTick(const PathFinder* pathFinder, const b2Vec2& targetPos,
                                        const NavTarget targetKind) {
  const b2Vec2 thisPos = _npc.getBody()->GetPosition();

  if (!pathFinder) {
    resetNavigation();
    _navGeneration = 0;
  } else if (pathFinder->getGeneration() != _navGeneration) {
    // Another map (or a rebuilt one): surface ids mean something else now.
    resetNavigation();
    _navGeneration = pathFinder->getGeneration();
  } else if (_nav.hasLastPos && (thisPos - _nav.lastPos).Length() > kTeleportDetectDist) {
    resetNavigation();
  }

  // What we remember about the previous target doesn't apply to another one.
  const bool isSameTarget = _nav.isActive && _nav.targetKind == targetKind && _nav.hasLastPos &&
      (targetPos - _nav.lastTargetPos).Length() <= kTargetJumpDetectDist;
  if (!isSameTarget) {
    _nav.targetSurface.reset();
    _nav.targetSurfaceCandidate.reset();
    _nav.unreachableTimer = 0;
  }

  _isNavTicked = true;
  _nav.isActive = true;
  _nav.targetKind = targetKind;
  _nav.hasLastPos = true;
  _nav.lastPos = thisPos;
  _nav.lastTargetPos = targetPos;
}

// Returns false if the caller should just walk straight towards the target.
bool NpcController::navigate(const float delta, PathFinder& pathFinder, const b2Vec2& targetPos, Character* target) {
  if (pathFinder.getNumSurfaces() == 0 || _npc.getBody()->GetGravityScale() <= 0) {
    return false;
  }

  const b2Vec2 feetPos = getFeetPos(_npc);
  const optional<PathFinder::SurfaceId> srcSurface = pathFinder.locateSurface(feetPos);
  const optional<PathFinder::SurfaceId> dstSurface = locateTargetSurface(pathFinder, targetPos, target);

  if (!srcSurface) {
    _nav.standingTimer = 0;

    // WALK_OFF: we've just walked past the end of the surface.
    if (_nav.hasPlan && _nav.stepIdx < _nav.path.size()) {
      const PathFinder::Step& step = _nav.path[_nav.stepIdx];
      if (step.action == PathFinder::Action::WALK_OFF &&
          (_nav.hasReachedTakeoff || std::abs(step.takeoff.x - feetPos.x) <= kWalkOffTolerance)) {
        beginAirborneStep();
        return true;
      }

      // Mid-air without having planned it. If that wasn't a knock-back, it
      // was jumpIfStucked() making us jump on the way to the takeoff point,
      // which will happen again next time: count it against the step, so that
      // we give up on it eventually.
      // (Still touching the ground: just a gap between two surfaces.)
      if (!isFeetOnSurface(_npc)) {
        if (!_npc.isMovementDisallowed()) {
          recordFailedStep(step);
        }
        _nav.hasPlan = false;
      }
    }

    // We're either mid-air, or standing on something the graph doesn't know.
    // Replan after landing; until then do what we used to do, but don't let
    // jumpIfStucked() fire during a plain fall. If we've just jumped, come
    // back down to where we were rather than off its ledge.
    _nav.offGraphTimer += kNavTimeStep;
    if (_nav.offGraphTimer > kMaxUnplannedAirTime) {
      _nav.hasPlan = false;
    }
    if (_nav.lastSurface && _nav.offGraphTimer <= kMaxUnplannedAirTime && !isFeetOnSurface(_npc)) {
      walkWithinSurface(delta, pathFinder, *_nav.lastSurface, targetPos, /*canJumpIfStucked=*/false);
    } else {
      walkStraightTowards(delta, targetPos, _npc.isOnGround() || _nav.offGraphTimer > kMaxUnplannedAirTime);
    }
    return true;
  }
  _nav.standingTimer += kNavTimeStep;
  _nav.offGraphTimer = 0;
  _nav.lastSurface = srcSurface;

  if (!dstSurface || *srcSurface == *dstSurface) {
    _nav.hasPlan = false;
    _nav.isUnreachable = false;
    _nav.unreachableTimer = 0;
    walkWithinSurface(delta, pathFinder, *srcSurface, targetPos, /*canJumpIfStucked=*/true);
    return true;
  }

  bool isPlanStale = false;  // still executable, but leads to the wrong surface
  if (_nav.hasPlan) {
    // A WALK step is done once we're on its `to`.
    while (_nav.stepIdx < _nav.path.size() &&
           _nav.path[_nav.stepIdx].from != *srcSurface &&
           _nav.path[_nav.stepIdx].to == *srcSurface) {
      onStepCompleted(_nav.path[_nav.stepIdx]);
      _nav.stepIdx++;
      beginStep();
    }

    // Knocked off, missed a landing, pushed onto a neighbouring surface...
    if (_nav.stepIdx >= _nav.path.size() || _nav.path[_nav.stepIdx].from != *srcSurface) {
      _nav.hasPlan = false;
    } else if (_nav.dstSurface != *dstSurface) {
      isPlanStale = true;
    }
  }

  // Can't get to the takeoff point?
  if (_nav.hasPlan && !_npc.isMovementDisallowed()) {
    _nav.stepTimer += kNavTimeStep;
    if (_nav.stepTimer > _nav.stepTimeout) {
      recordFailedStep(_nav.path[_nav.stepIdx]);
      _nav.hasPlan = false;
    }
  }

  if ((!_nav.hasPlan || isPlanStale) && _replanCooldown <= 0) {
    planPath(pathFinder, *srcSurface, feetPos.x, *dstSurface, targetPos.x);
  }

  // A step that we keep failing counts as unreachable for a while.
  if (_nav.hasPlan && isBlockedStep(_nav.path[_nav.stepIdx])) {
    _nav.hasPlan = false;
    _nav.isUnreachable = true;
    _replanCooldown = std::max(_replanCooldown, kUnreachableReplanInterval);
  }

  if (!_nav.hasPlan) {
    if (_nav.isUnreachable) {
      // The graph knows no way off this surface at all, so waiting on it
      // would strand us here. Walk straight towards the target like before.
      if (!pathFinder.hasLinksFrom(*srcSurface, getAbility())) {
        return false;
      }
      waitForPath(delta, pathFinder, *srcSurface, targetPos);
    } else {
      _npc.setFacingRight(targetPos.x > feetPos.x);  // will replan in a moment
      stopBeforeLedge(pathFinder);
    }
    return true;
  }
  _nav.isUnreachable = false;
  _nav.unreachableTimer = 0;

  executeStep(delta, pathFinder);
  return true;
}

optional<PathFinder::SurfaceId> NpcController::locateTargetSurface(const PathFinder& pathFinder,
                                                                   const b2Vec2& targetPos, Character* target) {
  if (!target) {
    // A plain position: most likely where a body center should end up.
    const float bodyHalfHeight = _npc.getCharacterProfile().bodyHeight / 2.f / kPpm;
    optional<PathFinder::SurfaceId> surface = pathFinder.locateSurface({targetPos.x, targetPos.y - bodyHalfHeight});
    if (!surface) {
      surface = pathFinder.locateSurface(targetPos);
    }
    if (!surface) {
      surface = pathFinder.findSurfaceBelow(targetPos);
    }
    _nav.targetSurface = surface;
    return surface;
  }

  const b2Vec2 targetFeetPos = getFeetPos(*target);
  const optional<PathFinder::SurfaceId> surface = pathFinder.locateSurface(targetFeetPos);
  if (!surface) {
    // Mid-air (e.g. the player is jumping): it's probably coming back down
    // to where it was, so don't chase the surface below it.
    _nav.targetSurfaceCandidate.reset();
    if (!_nav.targetSurface) {
      _nav.targetSurface = pathFinder.findSurfaceBelow(targetFeetPos);
    }
  } else if (!_nav.targetSurface || *_nav.targetSurface == *surface) {
    _nav.targetSurfaceCandidate.reset();
    _nav.targetSurface = surface;
  } else {
    // Jumping up through a platform looks like standing on it for a frame
    // or two, so only believe a new surface once the target stays on it.
    if (_nav.targetSurfaceCandidate != surface) {
      _nav.targetSurfaceCandidate = surface;
      _nav.targetSurfaceCandidateTimer = 0;
    }
    _nav.targetSurfaceCandidateTimer += kNavTimeStep;
    if (_nav.targetSurfaceCandidateTimer >= kTargetSurfaceDebounceTime) {
      _nav.targetSurfaceCandidate.reset();
      _nav.targetSurface = surface;
    }
  }
  return _nav.targetSurface;
}

void NpcController::planPath(PathFinder& pathFinder, const PathFinder::SurfaceId srcSurface, const float srcX,
                             const PathFinder::SurfaceId dstSurface, const float dstX) {
  optional<PathFinder::Step> currentStep;
  if (_nav.hasPlan && _nav.stepIdx < _nav.path.size()) {
    currentStep = _nav.path[_nav.stepIdx];
  }

  optional<PathFinder::Path> path = pathFinder.findPath(srcSurface, srcX, dstSurface, dstX, getAbility());
  // (An empty path means "same surface", which we never ask for.)
  if (!path || path->empty() || path->front().from != srcSurface) {
    _nav.hasPlan = false;
    _nav.isUnreachable = true;
    _replanCooldown = kUnreachableReplanInterval;
    return;
  }

  _nav.hasPlan = true;
  _nav.path = std::move(*path);
  _nav.stepIdx = 0;
  _nav.dstSurface = dstSurface;
  _replanCooldown = kMinReplanInterval;

  // Keep the progress of the current step if the new path begins with it.
  if (!currentStep || !isSameStep(*currentStep, _nav.path.front())) {
    beginStep();
  }
}

// There's no way to the target: wait as close to it as this surface allows,
// instead of jumping in place.
void NpcController::waitForPath(const float delta, const PathFinder& pathFinder,
                                const PathFinder::SurfaceId srcSurface, const b2Vec2& targetPos) {
  // Only followers get teleported for this, and only to their leader.
  if (_nav.targetKind == NavTarget::PARTY_LEADER) {
    _nav.unreachableTimer += delta;
  }

  const float thisX = _npc.getBody()->GetPosition().x;
  float minX = pathFinder.getSurfaceMinX(srcSurface) + kWaitMargin;
  float maxX = pathFinder.getSurfaceMaxX(srcSurface) - kWaitMargin;
  if (minX > maxX) {
    minX = maxX = (minX + maxX) / 2;
  }

  const float waitX = std::clamp(targetPos.x, minX, maxX);
  if (std::abs(waitX - thisX) > kWaitMargin) {
    walk(_npc, waitX > thisX);
  } else {
    stopBeforeLedge(pathFinder);
  }
  _npc.setFacingRight(targetPos.x > thisX);
}

void NpcController::beginStep() {
  _nav.phase = NavPhase::APPROACH;
  _nav.hasReachedTakeoff = false;
  _nav.hasDoubleJumped = false;
  _nav.stepTimer = 0;
  _nav.landedTimer = 0;
  _nav.stepTimeout = kApproachTimeoutSlack;

  if (_nav.stepIdx < _nav.path.size()) {
    const float dist = std::abs(_nav.path[_nav.stepIdx].takeoff.x - _npc.getBody()->GetPosition().x);
    const float moveSpeed = std::max(_npc.getCharacterProfile().moveSpeed, kMinAssumedMoveSpeed);
    _nav.stepTimeout += kApproachTimeoutFactor * dist / moveSpeed;
  }
}

// On the ground, on the current step's `from`. See PathFinder::Step.
void NpcController::executeStep(const float delta, const PathFinder& pathFinder) {
  const PathFinder::Step& step = _nav.path[_nav.stepIdx];
  const float thisX = _npc.getBody()->GetPosition().x;
  const float dx = step.takeoff.x - thisX;
  const bool isAtTakeoff = std::abs(dx) <= PathFinder::kTakeoffTolerance;

  switch (step.action) {
    case PathFinder::Action::WALK: {
      float dir = dx;
      if (isAtTakeoff) {
        // Keep going until we're actually on `to`.
        dir = step.landing.x - step.takeoff.x;
        if (std::abs(dir) <= PathFinder::kTakeoffTolerance) {
          dir = (pathFinder.getSurfaceMinX(step.to) + pathFinder.getSurfaceMaxX(step.to)) / 2 - thisX;
        }
      }
      walk(_npc, dir > 0);
      jumpIfStucked(delta, kJumpCheckInterval);
      break;
    }
    case PathFinder::Action::JUMP: {
      if (!isAtTakeoff) {
        walk(_npc, dx > 0);
      } else if (tryJump()) {
        beginAirborneStep();
      }
      break;
    }
    case PathFinder::Action::WALK_OFF: {
      if (isAtTakeoff) {
        _nav.hasReachedTakeoff = true;
      }
      float dir = dx;
      if (_nav.hasReachedTakeoff) {
        dir = step.landing.x - step.takeoff.x;
        if (dir == 0) {
          // Straight down: the takeoff point is at one end of `from`.
          dir = step.takeoff.x - (pathFinder.getSurfaceMinX(step.from) + pathFinder.getSurfaceMaxX(step.from)) / 2;
        }
      }
      walk(_npc, dir > 0);
      break;
    }
    case PathFinder::Action::DROP_THROUGH: {
      if (!isAtTakeoff) {
        walk(_npc, dx > 0);
      } else if (tryJumpDown(pathFinder, step)) {
        beginAirborneStep();
      }
      break;
    }
  }
}

void NpcController::beginAirborneStep() {
  const PathFinder::Step& step = _nav.path[_nav.stepIdx];
  _nav.phase = NavPhase::AIRBORNE;
  _nav.hasDoubleJumped = false;
  _nav.stepTimer = 0;
  _nav.landedTimer = 0;
  _nav.standingTimer = 0;  // the next takeoff must wait until we stand again
  _nav.stepTimeout = step.duration * kAirTimeoutFactor + kAirTimeoutSlack;

  steerAirborne(step);
}

void NpcController::updateAirborneStep(const PathFinder& pathFinder) {
  if (!_nav.hasPlan || _nav.stepIdx >= _nav.path.size()) {
    _nav.hasPlan = false;
    _nav.phase = NavPhase::APPROACH;
    return;
  }

  // Copied, because finishing the step may drop the path.
  const PathFinder::Step step = _nav.path[_nav.stepIdx];
  b2Body* body = _npc.getBody();
  const float velocityY = body->GetLinearVelocity().y;
  const optional<PathFinder::SurfaceId> surface = pathFinder.locateSurface(getFeetPos(_npc));

  // Standing on a surface again? Being level with one isn't enough: we pass
  // through platforms on the way up (also near the apex, where we're slow),
  // and through `from` while dropping. The feet must really rest on it.
  _nav.stepTimer += kNavTimeStep;
  if (_nav.stepTimer >= kMinAirTime && surface && std::abs(velocityY) < kLandedMaxSpeedY && isFeetOnSurface(_npc)) {
    _nav.landedTimer += kNavTimeStep;
  } else {
    _nav.landedTimer = 0;
  }

  const bool hasLanded = _nav.landedTimer >= kLandedConfirmTime;
  if (hasLanded && *surface == step.to) {
    onStepCompleted(step);
    _nav.stepIdx++;
    beginStep();
    if (_nav.stepIdx >= _nav.path.size()) {
      _nav.hasPlan = false;
    }
    return;
  }
  if (hasLanded || _nav.stepTimer > _nav.stepTimeout) {
    // Missed. Replan from wherever we are (once we're on a surface).
    recordFailedStep(step);
    _nav.hasPlan = false;
    _nav.phase = NavPhase::APPROACH;
    return;
  }
  if (_nav.landedTimer > 0) {
    return;  // touching down: hands off, we only steer mid-air
  }

  steerAirborne(step);

  if (step.action == PathFinder::Action::JUMP && step.needsDoubleJump && !_nav.hasDoubleJumped && velocityY <= 0) {
    const float jumpSpeed = getAbility().jumpSpeed;
    _npc.jump();
    // jump() can be refused, e.g. while stunned. Then try again next frame.
    _nav.hasDoubleJumped = body->GetLinearVelocity().y > kJumpedSpeedRatio * jumpSpeed;
  }
}

// moveLeft() and moveRight() apply impulses, which do next to nothing while
// falling fast and overshoot otherwise (there's no friction mid-air), so set
// the horizontal speed directly. The path finder simulated exactly this.
void NpcController::steerAirborne(const PathFinder::Step& step) {
  if (_npc.isMovementDisallowed()) {
    return;  // e.g. being knocked back
  }

  b2Body* body = _npc.getBody();
  const float moveSpeed = std::abs(_npc.getCharacterProfile().moveSpeed);
  const float dx = step.landing.x - body->GetPosition().x;
  const float velocityX = std::clamp(dx * PathFinder::kAirSteerGain, -moveSpeed, moveSpeed);
  body->SetLinearVelocity({velocityX, body->GetLinearVelocity().y});

  // We're moving on purpose, though not through moveLeft() or moveRight().
  // Otherwise Character::avoidSlidingDownSlope() takes us for standing idle
  // as soon as there's ground not far below, and freezes us in the air.
  _npc.markTryingToMove();

  if (std::abs(dx) > kFacingDeadzone) {
    _npc.setFacingRight(dx > 0);
  }
}

void NpcController::onStepCompleted(const PathFinder::Step& step) {
  if (_hasFailedStep && isSameStep(step, _failedStep)) {
    _hasFailedStep = false;
    _numStepFailures = 0;
    _blockedStepTimer = 0;
  }
}

void NpcController::recordFailedStep(const PathFinder::Step& step) {
  if (_hasFailedStep && isSameStep(step, _failedStep)) {
    _numStepFailures++;
  } else {
    _hasFailedStep = true;
    _failedStep = step;
    _numStepFailures = 1;
  }

  // Once the block expires, a single further failure blocks it again.
  if (_numStepFailures >= kMaxStepFailures) {
    _blockedStepTimer = kBlockedStepDuration;
  }
}

bool NpcController::isBlockedStep(const PathFinder::Step& step) const {
  return _hasFailedStep && _blockedStepTimer > 0 && isSameStep(step, _failedStep);
}

// Returns true if this character has really left the ground.
bool NpcController::tryJump() {
  const float jumpSpeed = getAbility().jumpSpeed;
  if (jumpSpeed <= 0 || _npc.isMovementDisallowed() || _nav.standingTimer < kMinStandTime) {
    return false;
  }

  // We've been standing on a surface for a while, so if these are still set
  // they're stale (landing on a platform doesn't always clear them), and
  // jump() would refuse or count this as the double jump.
  _npc.setJumping(false);
  _npc.setDoubleJumping(false);

  // Take off from rest, like the path finder assumed. Walking up or down a
  // slope would otherwise change how high we get.
  b2Body* body = _npc.getBody();
  body->SetLinearVelocity({0, 0});
  _npc.jump();
  return body->GetLinearVelocity().y > kJumpedSpeedRatio * jumpSpeed;
}

// Returns true if the Npc is really dropping through the platform.
bool NpcController::tryJumpDown(const PathFinder& pathFinder, const PathFinder::Step& step) {
  const b2Fixture* feetFixture = _npc.getFixtures()[Character::FixtureType::FEET];
  // If it's still dropping because of an earlier jumpDown(), wait for that to
  // end, or we wouldn't get the full duration.
  if (!feetFixture || _npc.isDroppingDown() || _nav.standingTimer < kMinStandTime ||
      !pathFinder.isPlatform(step.from)) {
    return false;
  }

  // The graph knows that we're on a platform, even when the contact listener
  // hasn't flagged it (e.g. after a teleport).
  _npc.setOnPlatform(true);
  _npc.jumpDown();
  return _npc.isDroppingDown();
}

// The real numbers of this character's body, see Character::jump(),
// Character::jumpDown() and Character::redefineFeetFixture().
PathFinder::Ability NpcController::getAbility() const {
  const Character::Profile& profile = _npc.getCharacterProfile();
  const b2Body* body = _npc.getBody();
  const b2Fixture* feetFixture = _npc.getFixtures()[Character::FixtureType::FEET];
  const float mass = body->GetMass();

  PathFinder::Ability ability{};
  // jump() applies `jumpHeight` as an upward impulse.
  ability.jumpSpeed = (mass > 0 && profile.jumpHeight > 0) ? profile.jumpHeight / mass : 0;
  ability.canDoubleJump = profile.canDoubleJump;
  ability.gravity = -body->GetWorld()->GetGravity().y * body->GetGravityScale();
  ability.moveSpeed = profile.moveSpeed;
  ability.feetRadius = feetFixture ? feetFixture->GetShape()->m_radius : (profile.bodyWidth / 2) / kPpm;
  ability.bodyHalfHeight = profile.bodyHeight / 2.f / kPpm;
  ability.dropThroughDuration = Character::kJumpDownDuration;
  ability.platformLandingOffset = kPlatformLandingOffset;
  return ability;
}

void NpcController::moveRandomly(const float delta,
                                 const int minMoveDuration, const int maxMoveDuration,
                                 const int minWaitDuration, const int maxWaitDuration) {
  // If the character has finished moving and waiting, regenerate random values for
  // _moveDuration and _waitDuration within the specified range.
  if (_moveTimer >= _moveDuration && _waitTimer >= _waitDuration) {
    _isMovingRight = static_cast<bool>(rand_util::randInt(0, 1));
    _moveDuration = rand_util::randInt(minMoveDuration, maxMoveDuration);
    _waitDuration = rand_util::randInt(minWaitDuration, maxWaitDuration);
    _moveTimer = 0;
    _waitTimer = 0;
  }

  if (_moveTimer >= _moveDuration) {
    _waitTimer += delta;
  } else {
    _moveTimer += delta;
    (_isMovingRight) ? _npc.moveRight() : _npc.moveLeft();
    jumpIfStucked(delta, /*checkInterval=*/.5f);
  }
}

void NpcController::jumpIfStucked(const float delta, const float checkInterval) {
  // If we haven't reached checkInterval yet, add delta to the timer
  // and return at once.
  if (_calculateDistanceTimer <= checkInterval) {
    _calculateDistanceTimer += delta;
    return;
  }

  // We've reached checkInterval, so we can make this character jump
  // if it hasn't moved at all, and then reset the timer.
  if (std::abs(_npc.getBody()->GetPosition().x - _lastStoppedPosition.x) == 0) {
    _npc.jump();
  }

  _lastStoppedPosition = {_npc.getBody()->GetPosition().x, _npc.getBody()->GetPosition().y};
  _calculateDistanceTimer = 0;
}

}  // namespace requiem
