// Copyright (c) 2023-2025 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_CHARACTER_NPC_CONTROLLER_H_
#define REQUIEM_CHARACTER_NPC_CONTROLLER_H_

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>

#include <box2d/box2d.h>

#include "map/PathFinder.h"

namespace requiem {

class Character;
class Npc;

class NpcController final {
 public:
  explicit NpcController(Npc& npc) : _npc{npc} {}

  void update(const float delta);
  void setMoveDest(const b2Vec2& targetPos, std::function<void()> onArrivalAtTarget);

  inline void reverseDirection() { _isMovingRight = !_isMovingRight; }
  inline void ensureMinMoveDuration(const float minDuration) { _moveDuration = std::max(_moveDuration, minDuration); }
  inline bool isSandboxing() const { return _isSandboxing; }
  inline void setSandboxing(const bool sandboxing) { _isSandboxing = sandboxing; }
  inline void clearMoveDest() {
    _moveDest.SetZero();
    _onArrivalAtMoveDest = nullptr;
  }

  // Forgets the planned path, and (optionally) which step we kept failing.
  // The navigation notices a changed map or a teleport on its own; calling
  // this when the Npc leaves the map just drops the state right away.
  void resetNavigation(const bool shouldForgetFailedStep = true);

 private:
  void findNewLockedOnTargetFromParty(const Character* killedTarget);
  bool isTooFarAwayFromTarget(const Character* target) const;
  bool isSafeToTeleportTo(Character* target) const;
  b2Vec2 getTeleportPos(Character* target) const;
  // Why we're heading for a target. What we've learned about one kind of
  // target (its surface, being unreachable) says nothing about another.
  enum class NavTarget {
    LOCKED_ON,
    MOVE_DEST,
    PARTY_LEADER,
  };

  void moveToTarget(const float delta, Character* target, const float followDist, const NavTarget targetKind);
  void moveToTarget(const float delta, const b2Vec2& targetPos, const float followDist, const NavTarget targetKind);
  void moveRandomly(const float delta,
                    const int minMoveDuration, const int maxMoveDuration,
                    const int minWaitDuration, const int maxWaitDuration);
  void jumpIfStucked(const float delta, const float checkInterval);

  // Navigation: following a path planned by PathFinder.
  enum class NavPhase {
    APPROACH,  // on the ground, walking to the current step's takeoff point
    AIRBORNE,  // jumped, walked off or dropped; steering towards the landing point
  };

  // Holds no pointers: surface ids and paths are only meaningful for
  // `_navGeneration`, and are dropped as soon as the map's PathFinder differs.
  struct Navigation {
    bool isActive{};
    NavTarget targetKind{NavTarget::LOCKED_ON};

    bool hasPlan{};
    PathFinder::Path path;
    size_t stepIdx{};
    PathFinder::SurfaceId dstSurface{-1};

    NavPhase phase{NavPhase::APPROACH};
    bool hasReachedTakeoff{};  // WALK_OFF only
    bool hasDoubleJumped{};
    float stepTimer{};  // time spent in the current phase of the current step
    float stepTimeout{};
    float landedTimer{};

    std::optional<PathFinder::SurfaceId> lastSurface;  // that we stood on
    float standingTimer{};  // how long we've been on a known surface
    float offGraphTimer{};  // how long we've not been on any known surface
    bool isUnreachable{};
    float unreachableTimer{};  // PARTY_LEADER only

    std::optional<PathFinder::SurfaceId> targetSurface;  // last known
    std::optional<PathFinder::SurfaceId> targetSurfaceCandidate;
    float targetSurfaceCandidateTimer{};

    bool hasLastPos{};
    b2Vec2 lastPos{0.f, 0.f};
    b2Vec2 lastTargetPos{0.f, 0.f};
  };

  void moveToTargetImpl(const float delta, const b2Vec2& targetPos, const float followDist,
                        Character* target, const NavTarget targetKind);
  void walkStraightTowards(const float delta, const b2Vec2& targetPos, const bool shouldJumpIfStucked);
  void walkWithinSurface(const float delta, const PathFinder& pathFinder, const PathFinder::SurfaceId surface,
                         const b2Vec2& targetPos, const bool canJumpIfStucked);
  bool isHazardAhead(const bool towardsRight) const;
  void stopBeforeLedge(const PathFinder& pathFinder);
  PathFinder* getPathFinder() const;
  void beginNavigationTick(const PathFinder* pathFinder, const b2Vec2& targetPos, const NavTarget targetKind);
  bool navigate(const float delta, PathFinder& pathFinder, const b2Vec2& targetPos, Character* target);
  std::optional<PathFinder::SurfaceId> locateTargetSurface(const PathFinder& pathFinder,
                                                           const b2Vec2& targetPos, Character* target);
  void planPath(PathFinder& pathFinder, const PathFinder::SurfaceId srcSurface, const float srcX,
                const PathFinder::SurfaceId dstSurface, const float dstX);
  void waitForPath(const float delta, const PathFinder& pathFinder, const PathFinder::SurfaceId srcSurface,
                   const b2Vec2& targetPos);
  void beginStep();
  void executeStep(const float delta, const PathFinder& pathFinder);
  void beginAirborneStep();
  void updateAirborneStep(const PathFinder& pathFinder);
  void steerAirborne(const PathFinder::Step& step);
  void onStepCompleted(const PathFinder::Step& step);
  void recordFailedStep(const PathFinder::Step& step);
  bool isBlockedStep(const PathFinder::Step& step) const;
  bool tryJump();
  bool tryJumpDown(const PathFinder& pathFinder, const PathFinder::Step& step);
  PathFinder::Ability getAbility() const;

  Npc& _npc;

  bool _isSandboxing{};
  bool _isMovingRight{};
  float _moveDuration{};
  float _moveTimer{};
  float _waitDuration{};
  float _waitTimer{};
  float _calculateDistanceTimer{};
  float _activateSkillTimer{};
  b2Vec2 _moveDest{0.f, 0.f};
  b2Vec2 _lastStoppedPosition{0.f, 0.f};
  std::function<void()> _onArrivalAtMoveDest;

  Navigation _nav;
  float _teleportSafeTimer{};  // how long isSafeToTeleportTo() our leader has been true
  bool _isNavTicked{};  // whether moveToTarget() ran during the last update()

  // These outlive `_nav` being dropped whenever we stop moving to a target
  // for a frame, or an attack would make us forget a blocked step and run
  // the path finder again right away.
  uint32_t _navGeneration{};
  float _replanCooldown{};

  // The step we keep failing. Outlives replans, so that we stop retrying it.
  bool _hasFailedStep{};
  PathFinder::Step _failedStep{};
  int _numStepFailures{};
  float _blockedStepTimer{};
};

}  // namespace requiem

#endif  // REQUIEM_CHARACTER_NPC_CONTROLLER_H_
