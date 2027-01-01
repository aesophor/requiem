// Copyright (c) 2023-2026 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#include "PathFinder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <queue>
#include <set>
#include <utility>

using namespace std;

namespace requiem {

namespace {

// The game steps its b2World by a fixed 1 / kFps (see GameScene::update()),
// and box2d integrates with semi-implicit Euler. The simulation below does
// the same, so that a jump rises exactly as high as it does in the game.
constexpr float kTimeStep = 1.f / 60;
constexpr float kMaxAirTime = 4.f;

// Grounds steeper than this are not walkable. The steepest slope in the maps
// that characters are meant to walk on is ~54 degrees, and the next steepest
// ground edges (~88 degrees) are walls in all but name.
constexpr float kMaxWalkableSlope = 1.74f;  // tan(60 degrees)
constexpr float kMinSurfaceLength = .03f;

constexpr float kJoinTolerance = .03f;  // points this close are the same point
// The maps are drawn by hand: where two grounds meet, there's often a step or
// a gap of a few centimeters. The feet circle rolls over these if they are
// small compared to its radius.
constexpr float kMaxStepHeight = .04f;
constexpr float kMaxStepHeightPerRadius = .7f;
constexpr float kMaxGapPerRadius = .8f;

// A solid blocks walking along a surface if it rises into the band that the
// feet circle sweeps just above the surface. Surfaces are split with a band
// that's tall enough for any character; whether the two pieces are joined by
// a WALK link is then decided with the real feet size.
constexpr float kBandBottom = .02f;
constexpr float kSplitBandTop = .4f;
constexpr float kJunctionProbeDist = .15f;

// While airborne, the feet circle must stay this far away from everything
// that it can't slide along or land on: the underside of grounds, slanted
// walls, and the ends of edges. `kTakeoffTolerance` is not part of it: every
// flight is simulated from both ends of the tolerance as well.
constexpr float kSafetyMargin = .02f;
constexpr float kTakeoffInset = PathFinder::kTakeoffTolerance + .01f;
constexpr float kLandingInset = .03f;
constexpr float kLedgeLandingInset = .015f;
constexpr float kInsetSlack = .01f;
// Stairs may end this far below the top of the platform that they lead to.
constexpr float kMaxDepthUnderPlatform = .04f;
// Only (almost) level ceilings: sliding along a slanted one holds the circle
// back by more than the landing can be off.
constexpr float kMinCeilingNormalY = .98f;  // edges up to ~11 degrees
// Walls have no friction (kWallFriction is an int, i.e. 0), and touching one
// has no side effects, so the circle slides along a vertical wall. Not so
// past the corner on top of it, if a ground ends there: the steering presses
// the circle against that end, and the ground's friction holds it there.
constexpr float kMaxWallNormalY = .2f;  // edges within ~11 degrees of vertical

// box2d keeps shapes apart by b2_polygonRadius: contacts begin this early,
// and a resting circle floats b2_linearSlop above what it stands on.
constexpr float kContactSkin = .01f;
constexpr float kRestGap = .005f;

// Character::jumpDown() ends after a real-time delay, while the physics run
// in fixed steps: the number of steps that the feet stay non-solid varies.
constexpr int kDropThroughStepsSlack = 2;

// A flight is on target if it lands this close to where it steers to. One
// that comes down early is given a target that it can get to, see resolve().
constexpr float kLandingTolerance = .05f;
// The air steering slows down as it gets close to its target, so a target has
// to be this much closer than the farthest point that can be reached.
constexpr float kSteerSettleDist = .1f;

// A platform only counts as landed on if its contact is enabled by more than
// this, see WorldContactListener::PreSolve().
constexpr float kPlatformCatchMargin = .01f;

// PreSolve() also wants the body's center to be inside of the platform's x
// range. A circle that comes down closer than this to either end of it may
// be caught or not.
constexpr float kPlatformEdgeMargin = .02f;

// How far the feet circle has to stay away from hazards.
constexpr float kHazardMargin = .02f;
// Surfaces are shared by all characters, so whether walking along one touches
// a hazard is decided for feet of this radius (the most common ones).
constexpr float kHazardFeetRadius = .06f;

// Grounds at 30 degrees or more have a friction of 0.2 instead of 2.5.
constexpr float kMinSlipperySlope = .57f;
constexpr float kSlideTime = 4 * kTimeStep;

constexpr float kSampleSpacing = .4f;
constexpr float kSlopeSampleSpacing = .1f;
constexpr int kMaxNumSamples = 7;
constexpr int kMaxNumSubsteps = 16;

// Extra cost (in seconds), so that walking is preferred when it's as fast.
constexpr float kJumpPenalty = .25f;
constexpr float kDoubleJumpPenalty = .35f;
// Grounds that are less steep than this (5 degrees) are never one-way, see GameMap::markOneWayGrounds().
constexpr float kMinFlatNormalY = .9962f;
constexpr float kDropThroughPenalty = .15f;
constexpr float kWalkOffPenalty = .05f;

// For locateSurface(), which doesn't know the size of the feet circle: on a
// slope the lowest point of the circle is r * (1 / cos(angle) - 1) above the
// surface, and the circle can hang over the end of a ground by up to r.
constexpr float kMaxFeetRadius = .2f;
constexpr float kLocateAbove = .06f;
constexpr float kLocateBelow = .05f;
constexpr float kMaxOverhang = .12f;

inline float getLineY(const b2Vec2& a, const b2Vec2& b, const float x) {
  return a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
}

// 1 / cos(angle) of the line from `a` to `b`.
inline float getSlopeFactor(const b2Vec2& a, const b2Vec2& b) {
  return (b - a).Length() / (b.x - a.x);
}

inline b2Vec2 getClosestPoint(const b2Vec2& p, const b2Vec2& a, const b2Vec2& b, float& t) {
  const b2Vec2 ab = b - a;
  const float lengthSquared = ab.LengthSquared();
  t = (lengthSquared > 0) ? std::clamp(b2Dot(p - a, ab) / lengthSquared, 0.f, 1.f) : 0;
  return a + t * ab;
}

struct HeightRange {
  float min;
  float max;
  float xAtSurface;  // where the edge is the closest to the surface
};

// How high the edge from `q1` to `q2` is above the line through `a` and `b`,
// for the part of the edge that's within [x0, x1].
optional<HeightRange> getHeightRange(const b2Vec2& a, const b2Vec2& b,
                                     const b2Vec2& q1, const b2Vec2& q2,
                                     const float x0, const float x1) {
  float t0 = 0;
  float t1 = 1;
  const float dx = q2.x - q1.x;
  if (std::abs(dx) < 1e-5f) {
    if (q1.x < x0 || q1.x > x1) {
      return std::nullopt;
    }
  } else {
    const float ta = (x0 - q1.x) / dx;
    const float tb = (x1 - q1.x) / dx;
    t0 = std::max(0.f, std::min(ta, tb));
    t1 = std::min(1.f, std::max(ta, tb));
    if (t0 > t1) {
      return std::nullopt;
    }
  }

  const b2Vec2 p0 = q1 + t0 * (q2 - q1);
  const b2Vec2 p1 = q1 + t1 * (q2 - q1);
  const float h0 = p0.y - getLineY(a, b, p0.x);
  const float h1 = p1.y - getLineY(a, b, p1.x);

  float xAtSurface = (std::abs(h0) <= std::abs(h1)) ? p0.x : p1.x;
  if ((h0 < 0) != (h1 < 0)) {
    xAtSurface = p0.x + (p1.x - p0.x) * h0 / (h0 - h1);
  }
  return HeightRange{std::min(h0, h1), std::max(h0, h1), xAtSurface};
}

}  // namespace

// Builds the links of one `Ability`.
//
// WALK links come from the geometry alone. All other links are candidates
// (takeoff, landing) that are kept only if the feet circle, moved like the
// controller described at `PathFinder::Step` would move it, lands where it
// should without touching anything else first.
class PathFinder::LinkBuilder final {
 public:
  LinkBuilder(const PathFinder& pathFinder, const Ability& ability, LinkSet& linkSet);

  void build();

 private:
  enum class Hit { NONE, LANDED, FAILED };

  struct Launch {
    Action action;
    SurfaceId from;
    b2Vec2 takeoff;   // feet position
    b2Vec2 center;    // of the feet circle
    b2Vec2 velocity;  // the horizontal part is replaced by the air steering
    bool isDoubleJump;
    int numNonSolidSteps;  // DROP_THROUGH only
    bool hasCorner;        // WALK_OFF only: the circle rolls over the end of a ground
    b2Vec2 corner;
  };

  struct Landing {
    SurfaceId surface;
    float x;
    float duration;
  };

  struct NearbySolid {
    int index;
    bool isCornerSolid;  // WALK_OFF only: the ground that it walks off, or something that hangs from its end
    b2Vec2 min;          // the circle is out of reach if its center is outside of this box
    b2Vec2 max;

    bool isWithinReach(const b2Vec2& center) const {
      return center.x >= min.x && center.x <= max.x && center.y >= min.y && center.y <= max.y;
    }
  };

  struct Contact {
    SurfaceId surface;  // if it landed
    bool isOnCorner;    // still supported by what it walks off
  };

  using LinkKey = tuple<int, int, int, int, int, bool>;

  struct Proximity {
    b2Vec2 closest;
    b2Vec2 offset;  // from `closest` to the center of the circle
    float dist;
    bool isAtEnd;
    bool isAbove;
  };

  void addWalkLinks();
  void addWalkLinksAtEnd(const SurfaceId i, const SurfaceId j);
  void addWalkLinksOntoPlatforms();
  void addWalkLinkPair(const SurfaceId i, const float xi, const SurfaceId j, const float xj);
  void addJumpLinks();
  void addJumpLink(const SurfaceId from, const float takeoffX, const SurfaceId to, const float landingX);
  void addWalkOffLinks();
  void addDropThroughLinks();
  void addLink(const Step& step);
  LinkKey makeLinkKey(const Step& step) const;

  // Simulates `launch` while steering towards `targetX`. If it lands on a
  // surface but short of the target, the target is moved to where it can land.
  optional<Step> resolve(const Launch& launch, const float targetX);
  optional<Landing> simulate(const Launch& launch, const float targetX);
  Hit collide(const Launch& launch, const b2Vec2& previousCenter, b2Vec2& center, b2Vec2& velocity,
              Contact& contact) const;
  bool isTouchingHazard(const b2Vec2& center) const;
  Launch makeJumpLaunch(const SurfaceId from, const float x, const float extraSpeedY, const bool isDoubleJump) const;
  float getPlatformEnabledBy(const Rect& platform, const float feetY) const;
  Proximity getProximity(const Solid& solid, const b2Vec2& center) const;
  void slide(const b2Vec2& closest, const b2Vec2& normal, b2Vec2& center, b2Vec2& velocity) const;
  bool isOverFloorEndingAt(const b2Vec2& center, const b2Vec2& end) const;
  bool canLandAt(const SurfaceId surface, const float x) const;
  bool isGraceEnd(const Launch& launch, const b2Vec2& end) const;

  bool isJunctionBlocked(const SurfaceId i, const int sideI, const float xi,
                         const SurfaceId j, const float xj) const;
  bool isUsable(const SurfaceId surface) const;
  bool isRightUnderPlatform(const b2Vec2& end, const Rect& platform) const;
  float getWallLipInset(const Surface& surface, const int end) const;
  float getRestFeetY(const SurfaceId surface, const float x) const;
  pair<float, float> getTakeoffRange(const SurfaceId surface) const;
  pair<float, float> getLandingRange(const SurfaceId surface) const;
  float getPlatformReachBonus(const SurfaceId surface) const;
  SurfaceId findPiece(const vector<SurfaceId>& pieces, const float x) const;

  float getMaxRise(const int numJumps) const;
  // How long a jump can stay in the air before its feet come down to `rise`
  // above the takeoff. Negative if it can't get that high.
  float getAirTime(const float rise, const int numJumps) const;
  // How long a jump takes to get `rise` above the takeoff. Negative if it can't.
  float getRiseTime(const float rise) const;

  const PathFinder& _pf;
  const Ability _ability;
  LinkSet& _linkSet;
  const float _radius;
  const float _clearance;  // the feet radius plus the safety margin
  const float _maxStepHeight;
  float _minY;

  vector<vector<SurfaceId>> _solidPieces;     // solid -> its surfaces, from left to right
  vector<vector<SurfaceId>> _platformPieces;  // platform -> its surfaces, from left to right
  vector<array<bool, 2>> _isEndJoined;        // surface -> whether its left/right end continues
  vector<array<float, 2>> _wallLipInsets;     // surface -> see getWallLipInset(), for its left/right end
  vector<bool> _isSteepWall;                  // solid -> whether the circle slides along it
  set<pair<SurfaceId, SurfaceId>> _walkPairs;
  set<LinkKey> _linkKeys;

  // Scratch buffers of simulate().
  vector<NearbySolid> _nearbySolids;
  vector<int> _nearbyPlatforms;
};

PathFinder::LinkBuilder::LinkBuilder(const PathFinder& pathFinder, const Ability& ability, LinkSet& linkSet)
    : _pf{pathFinder},
      _ability{ability},
      _linkSet{linkSet},
      _radius{ability.feetRadius},
      _clearance{ability.feetRadius + kSafetyMargin},
      _maxStepHeight{std::min(kMaxStepHeight, kMaxStepHeightPerRadius * ability.feetRadius)},
      _minY{0},
      _solidPieces(pathFinder._solids.size()),
      _platformPieces(pathFinder._geometry.platforms.size()),
      _isEndJoined(pathFinder._surfaces.size()),
      _wallLipInsets(pathFinder._surfaces.size()),
      _isSteepWall(pathFinder._solids.size()) {
  for (SurfaceId i = 0; i < _pf.getNumSurfaces(); i++) {
    const Surface& s = _pf._surfaces[i];
    if (s.isPlatform) {
      _platformPieces[s.platform].push_back(i);
    } else {
      _solidPieces[s.solid].push_back(i);
    }
    _wallLipInsets[i] = {getWallLipInset(s, 0), getWallLipInset(s, 1)};
  }

  for (const Solid& solid : _pf._solids) {
    _minY = std::min({_minY, solid.a.y, solid.b.y});
  }

  for (int w = 0; w < static_cast<int>(_pf._solids.size()); w++) {
    const Solid& wall = _pf._solids[w];
    _isSteepWall[w] = !wall.isGround && wall.normal.y <= kMaxWallNormalY;
  }
  for (const Rect& platform : _pf._geometry.platforms) {
    _minY = std::min(_minY, platform.min.y);
  }
}

void PathFinder::LinkBuilder::build() {
  _linkSet.links.clear();
  _linkSet.outLinks.assign(_pf._surfaces.size(), {});
  _linkSet.hasHazardousLinks.assign(_pf._surfaces.size(), false);

  if (_radius > 0) {
    addWalkLinks();

    if (_ability.gravity > 0 && _ability.moveSpeed > 0) {
      addJumpLinks();
      addWalkOffLinks();
      addDropThroughLinks();
    }
  }

  for (int k = 0; k < static_cast<int>(_linkSet.links.size()); k++) {
    _linkSet.outLinks[_linkSet.links[k].from].push_back(k);
  }
}

void PathFinder::LinkBuilder::addWalkLinks() {
  const float maxGap = std::max(kJoinTolerance, kMaxGapPerRadius * _radius);
  const int numSurfaces = _pf.getNumSurfaces();

  for (SurfaceId i = 0; i < numSurfaces; i++) {
    for (SurfaceId j = i + 1; j < numSurfaces; j++) {
      const Surface& si = _pf._surfaces[i];
      const Surface& sj = _pf._surfaces[j];
      if (si.a.x > sj.b.x + maxGap || sj.a.x > si.b.x + maxGap || !isUsable(i) || !isUsable(j)) {
        continue;
      }

      // Surfaces joined end to end.
      bool isJoined = false;
      for (const int endI : {0, 1}) {
        const int endJ = 1 - endI;
        const b2Vec2& pi = endI ? si.b : si.a;
        const b2Vec2& pj = endJ ? sj.b : sj.a;
        if (std::abs(pi.x - pj.x) > maxGap || std::abs(pi.y - pj.y) > _maxStepHeight) {
          continue;
        }
        isJoined = true;
        _isEndJoined[i][endI] = true;
        _isEndJoined[j][endJ] = true;
        if (!isJunctionBlocked(i, endI ? -1 : 1, pi.x, j, pj.x)) {
          addWalkLinkPair(i, pi.x, j, pj.x);
        }
      }

      if (!isJoined) {
        addWalkLinksAtEnd(i, j);
        addWalkLinksAtEnd(j, i);
      }
    }
  }

  addWalkLinksOntoPlatforms();
}

// Handles stairs that end right under the top of a platform: the platform
// catches the feet before they get to the end of the stairs, so there's no
// ledge to walk off. The way back is a walk-off from the platform's end.
void PathFinder::LinkBuilder::addWalkLinksOntoPlatforms() {
  for (SurfaceId i = 0; i < _pf.getNumSurfaces(); i++) {
    const Surface& si = _pf._surfaces[i];
    if (si.isPlatform) {
      continue;
    }

    for (const int end : {0, 1}) {
      const b2Vec2& p = end ? si.b : si.a;
      for (int k = 0; k < static_cast<int>(_pf._geometry.platforms.size()); k++) {
        const Rect& platform = _pf._geometry.platforms[k];
        if (_platformPieces[k].empty() || !isRightUnderPlatform(p, platform)) {
          continue;
        }

        // Even if the platform can't hold this character, it's too close to
        // call whether it gets in the way of walking off.
        _isEndJoined[i][end] = true;

        const SurfaceId j = findPiece(_platformPieces[k], p.x);
        const float feetY = getRestFeetY(i, p.x);
        if (_walkPairs.contains({i, j}) || !isUsable(j) ||
            getPlatformEnabledBy(platform, feetY) <= kPlatformCatchMargin ||
            isJunctionBlocked(i, end ? -1 : 1, p.x, j, p.x)) {
          continue;
        }
        addLink({Action::WALK, i, j, {p.x, feetY}, {p.x, getRestFeetY(j, p.x)}, false, 0});
        _walkPairs.insert({i, j});
      }
    }
  }
}

// Handles an end of `i` that rests on the inside of `j`, e.g. a platform
// which sticks out from a ledge. (Where a ground rises from the inside of
// another one, the lower one has been split there, so they join end to end.)
void PathFinder::LinkBuilder::addWalkLinksAtEnd(const SurfaceId i, const SurfaceId j) {
  const Surface& si = _pf._surfaces[i];
  const Surface& sj = _pf._surfaces[j];

  for (const int end : {0, 1}) {
    const b2Vec2& p = end ? si.b : si.a;
    const int side = end ? -1 : 1;  // `i` extends this way from `p`
    if (p.x <= sj.a.x + kJoinTolerance || p.x >= sj.b.x - kJoinTolerance) {
      continue;
    }

    // `i` must not come from under `j`.
    const float probeX = std::clamp(p.x + side * .1f, si.a.x, si.b.x);
    const float height = p.y - getLineY(sj.a, sj.b, p.x);
    const float probeHeight = getLineY(si.a, si.b, probeX) - getLineY(sj.a, sj.b, probeX);
    if (height > _maxStepHeight || height < -kBandBottom || probeHeight < -kBandBottom) {
      continue;
    }

    _isEndJoined[i][end] = true;
    if (!isJunctionBlocked(i, side, p.x, j, p.x)) {
      addWalkLinkPair(i, p.x, j, p.x);
    }
  }
}

void PathFinder::LinkBuilder::addWalkLinkPair(const SurfaceId i, const float xi,
                                              const SurfaceId j, const float xj) {
  const b2Vec2 pi{xi, getRestFeetY(i, xi)};
  const b2Vec2 pj{xj, getRestFeetY(j, xj)};
  addLink({Action::WALK, i, j, pi, pj, false, 0});
  addLink({Action::WALK, j, i, pj, pi, false, 0});
  _walkPairs.insert({i, j});
  _walkPairs.insert({j, i});
}

void PathFinder::LinkBuilder::addJumpLinks() {
  if (_ability.jumpSpeed <= 0) {
    return;
  }

  const int numJumps = _ability.canDoubleJump ? 2 : 1;
  const float moveSpeed = _ability.moveSpeed;
  const int numSurfaces = _pf.getNumSurfaces();
  vector<pair<float, float>> candidates;  // (takeoff x, landing x)

  for (SurfaceId i = 0; i < numSurfaces; i++) {
    const Surface& si = _pf._surfaces[i];
    const auto [takeoffMinX, takeoffMaxX] = getTakeoffRange(i);
    if (takeoffMinX > takeoffMaxX || !isUsable(i)) {
      continue;
    }

    for (SurfaceId j = 0; j < numSurfaces; j++) {
      const Surface& sj = _pf._surfaces[j];
      const auto [landingMinX, landingMaxX] = getLandingRange(j);
      if (j == i || landingMinX > landingMaxX || !isUsable(j) || _walkPairs.contains({i, j})) {
        continue;
      }

      // Skip the pairs that are out of reach in any case.
      const float minRise = std::min(sj.a.y, sj.b.y) - std::max(si.a.y, si.b.y) -
          getPlatformReachBonus(j) - kSafetyMargin;
      const float maxAirTime = getAirTime(minRise, numJumps);
      const float gap = std::max({0.f, sj.a.x - si.b.x, si.a.x - sj.b.x});
      if (maxAirTime < 0 || gap > moveSpeed * maxAirTime) {
        continue;
      }

      candidates.clear();

      // Straight up through a platform.
      const float overlapMinX = std::max(takeoffMinX, landingMinX);
      const float overlapMaxX = std::min(takeoffMaxX, landingMaxX);
      if (sj.isPlatform && overlapMinX <= overlapMaxX &&
          sj.a.y > _pf.getSurfaceY(i, (overlapMinX + overlapMaxX) / 2) + kMaxStepHeight) {
        const float width = overlapMaxX - overlapMinX;
        const int numSamples = (width < .05f) ? 1 :
            std::min(kMaxNumSamples, 3 + static_cast<int>(width / kSampleSpacing));
        for (int k = 0; k < numSamples; k++) {
          const float x = (numSamples == 1) ? overlapMinX + width / 2 : overlapMinX + width * k / (numSamples - 1);
          candidates.push_back({x, x});
        }
      }

      // Onto each end of `j`.
      for (const int side : {1, -1}) {  // `j` extends this way from the end
        const b2Vec2& end = (side > 0) ? sj.a : sj.b;
        const float landingX = (side > 0) ? landingMinX : landingMaxX;
        candidates.push_back({std::clamp(landingX, takeoffMinX, takeoffMaxX), landingX});

        // From beside a ledge. The steering heads for the landing right away,
        // so take off far enough for the feet to be above the ledge's corner
        // by the time they get there. Slow characters only just make it onto
        // the ledge from there: they have to aim further in, to keep the
        // steering from slowing them down.
        const float deepX = std::clamp(landingX + side * (moveSpeed / kAirSteerGain + .01f), landingMinX, landingMaxX);

        // From along a slope. If it descends towards the ledge, the ledge may
        // be out of reach from the slope's near end, but not from further up.
        if (std::abs(si.b.y - si.a.y) > kMaxStepHeight) {
          const float nearX = end.x - side * _clearance;
          const int numSteps = static_cast<int>((takeoffMaxX - takeoffMinX) / kSlopeSampleSpacing) + 1;
          for (int k = 0; k <= numSteps; k++) {
            const float takeoffX = takeoffMinX + (takeoffMaxX - takeoffMinX) * k / numSteps;
            const float dist = (nearX - takeoffX) * side;
            const float airTime = getAirTime(end.y - _pf.getSurfaceY(i, takeoffX) - getPlatformReachBonus(j), numJumps);
            if (dist >= 0 && airTime >= 0 && dist <= moveSpeed * airTime) {
              candidates.push_back({takeoffX, landingX});
              candidates.push_back({takeoffX, deepX});
            }
          }
        }

        const float cornerRise = end.y + kSafetyMargin - _pf.getSurfaceY(i, end.x - side * _clearance);
        const float riseTime = getRiseTime(cornerRise);
        if (riseTime < 0) {
          continue;
        }
        const float standoff = _clearance + .02f + moveSpeed * riseTime;
        for (const float extraDist : {0.f, .5f, 1.f}) {
          const float takeoffX = end.x - side * (standoff + extraDist * kTakeoffTolerance);
          if (takeoffX >= takeoffMinX && takeoffX <= takeoffMaxX) {
            candidates.push_back({takeoffX, landingX});
            if (extraDist > 0) {
              candidates.push_back({takeoffX, deepX});
            }
          }
        }

        // The farthest that still gets there from the far end of the
        // takeoff tolerance.
        const float ledgeRise = cornerRise - kSafetyMargin;
        const float airTime = (getAirTime(ledgeRise, 1) >= 0) ? getAirTime(ledgeRise, 1) : getAirTime(ledgeRise, numJumps);
        const float reach = moveSpeed * airTime - kLedgeLandingInset - kTakeoffTolerance - .005f;
        if (const float takeoffX = end.x - side * reach; takeoffX >= takeoffMinX && takeoffX <= takeoffMaxX) {
          candidates.push_back({takeoffX, deepX});
        }
      }

      // From each end of `i`.
      for (const int side : {-1, 1}) {  // away from `i`
        const float takeoffX = (side < 0) ? takeoffMinX : takeoffMaxX;
        const float maxReach = moveSpeed * maxAirTime;
        for (const float dist : {_clearance + .06f, maxReach * .5f, maxReach * .9f}) {
          const float landingX = std::clamp(takeoffX + side * dist, landingMinX, landingMaxX);
          if ((landingX - takeoffX) * side > 0) {
            candidates.push_back({takeoffX, landingX});
          }
        }
      }

      // Drop the candidates that are (almost) the same.
      for (auto& [takeoffX, landingX] : candidates) {
        takeoffX = std::clamp(std::round(takeoffX * 100) / 100, takeoffMinX, takeoffMaxX);
        landingX = std::clamp(std::round(landingX * 100) / 100, landingMinX, landingMaxX);
      }
      std::sort(candidates.begin(), candidates.end());
      candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

      for (const auto& [takeoffX, landingX] : candidates) {
        addJumpLink(i, takeoffX, j, landingX);
      }
    }
  }
}

void PathFinder::LinkBuilder::addJumpLink(const SurfaceId from, const float takeoffX,
                                          const SurfaceId to, const float landingX) {
  const Surface& s = _pf._surfaces[from];
  const float rise = getRestFeetY(to, landingX) - getRestFeetY(from, takeoffX) - getPlatformReachBonus(to);

  // Character::jump() adds to the vertical speed that the character already
  // has. On a slope that's up to this much, upwards or downwards, depending
  // on which way it was walking. The jump has to work in both cases.
  const float walkSpeedY = _ability.moveSpeed * std::abs(s.b.y - s.a.y) / (s.b - s.a).Length();
  const bool isOnSlope = walkSpeedY > .05f;

  for (int numJumps = 1; numJumps <= (_ability.canDoubleJump ? 2 : 1); numJumps++) {
    const float airTime = getAirTime(rise, numJumps);
    if (airTime < 0 || std::abs(landingX - takeoffX) > _ability.moveSpeed * airTime + .05f) {
      continue;
    }

    const bool isDoubleJump = numJumps == 2;
    const optional<Step> step = resolve(makeJumpLaunch(from, takeoffX, 0, isDoubleJump), landingX);
    if (!step) {
      continue;
    }

    // Don't validate what addLink() would drop anyway.
    if (_linkKeys.contains(makeLinkKey(*step))) {
      if (step->to == to) {
        break;
      }
      continue;
    }

    // It also has to work from both ends of the takeoff tolerance.
    bool isRobust = true;
    for (const int offsetSign : {-1, 0, 1}) {
      for (const int speedSign : {-1, 0, 1}) {
        if (!isRobust || (offsetSign == 0 && speedSign == 0) || (speedSign != 0 && !isOnSlope)) {
          continue;
        }
        const float x = std::clamp(takeoffX + offsetSign * kTakeoffTolerance, s.a.x, s.b.x);
        const Launch launch = makeJumpLaunch(from, x, speedSign * walkSpeedY, isDoubleJump);
        const optional<Landing> landing = simulate(launch, step->landing.x);
        isRobust = landing && landing->surface == step->to;
      }
    }
    if (!isRobust) {
      continue;
    }

    addLink(*step);
    if (step->to == to) {
      break;  // otherwise, a double jump may still get to `to`
    }
  }
}

bool PathFinder::LinkBuilder::isTouchingHazard(const b2Vec2& center) const {
  return _pf.isTouchingHazard({center.x, center.y - _radius}, _radius);
}

PathFinder::LinkBuilder::Launch
PathFinder::LinkBuilder::makeJumpLaunch(const SurfaceId from, const float x, const float extraSpeedY,
                                        const bool isDoubleJump) const {
  const b2Vec2 takeoff{x, getRestFeetY(from, x)};
  return {Action::JUMP, from, takeoff, {x, takeoff.y + _radius + kRestGap},
          {0, _ability.jumpSpeed + extraSpeedY}, isDoubleJump, 0, false, {0, 0}};
}

void PathFinder::LinkBuilder::addWalkOffLinks() {
  const float moveSpeed = _ability.moveSpeed;

  for (SurfaceId i = 0; i < _pf.getNumSurfaces(); i++) {
    const Surface& s = _pf._surfaces[i];
    if (!isUsable(i)) {
      continue;
    }

    for (const int end : {0, 1}) {
      const int side = end ? 1 : -1;  // away from the surface
      const b2Vec2& corner = end ? s.b : s.a;
      if (_isEndJoined[i][end] ||
          _pf.isBandBlocked(s, corner.x, corner.x + side * _clearance, 2 * _radius + kBandBottom, -1)) {
        continue;
      }

      // The contact with a platform is disabled as soon as the body's center
      // is past its end, whereas the circle rolls over the end of a ground.
      const b2Vec2 center{corner.x + (s.isPlatform ? side * .005f : 0), corner.y + _radius + kRestGap};
      const float speedY = side * moveSpeed * (s.b.y - s.a.y) / (s.b - s.a).Length();
      const Launch launch{Action::WALK_OFF, i, corner, center, {0, speedY}, false, 0, !s.isPlatform, corner};

      // Straight down just past the edge, and outwards.
      for (const float dist : {_clearance + .03f, .35f, .8f, moveSpeed * kMaxAirTime}) {
        if (const optional<Step> step = resolve(launch, corner.x + side * dist)) {
          addLink(*step);
        }
      }
    }
  }
}

void PathFinder::LinkBuilder::addDropThroughLinks() {
  const int numNonSolidSteps = static_cast<int>(std::lround(_ability.dropThroughDuration / kTimeStep));

  for (SurfaceId i = 0; i < _pf.getNumSurfaces(); i++) {
    const Surface& s = _pf._surfaces[i];
    const auto [minX, maxX] = getTakeoffRange(i);
    if (!s.isPlatform || minX > maxX || !isUsable(i)) {
      continue;
    }

    const float width = maxX - minX;
    const int numSamples = (width < .05f) ? 1 :
        std::min(kMaxNumSamples, 3 + static_cast<int>(width / kSampleSpacing));
    for (int k = 0; k < numSamples; k++) {
      const float x = (numSamples == 1) ? minX + width / 2 : minX + width * k / (numSamples - 1);
      Launch launch{Action::DROP_THROUGH, i, {x, s.a.y}, {x, s.a.y + _radius + kRestGap}, {0, 0},
                    false, numNonSolidSteps, false, {0, 0}};
      const optional<Step> step = resolve(launch, x);
      if (!step) {
        continue;
      }

      // It has to end up on the same surface from both ends of the takeoff
      // tolerance, and however long the platforms stay non-solid.
      bool isRobust = true;
      for (const int offsetSign : {-1, 0, 1}) {
        for (int n = numNonSolidSteps - kDropThroughStepsSlack; n <= numNonSolidSteps + kDropThroughStepsSlack; n++) {
          if (!isRobust || (offsetSign == 0 && n == numNonSolidSteps)) {
            continue;
          }
          launch.center.x = std::clamp(x + offsetSign * kTakeoffTolerance, s.a.x, s.b.x);
          launch.numNonSolidSteps = std::max(n, 1);
          const optional<Landing> landing = simulate(launch, x);
          isRobust = landing && landing->surface == step->to;
        }
      }
      if (isRobust) {
        addLink(*step);
      }
    }
  }
}

void PathFinder::LinkBuilder::addLink(const Step& step) {
  if (_pf._surfaces[step.to].isHazardous) {
    _linkSet.hasHazardousLinks[step.from] = true;
    return;
  }
  if (_linkKeys.insert(makeLinkKey(step)).second) {
    _linkSet.links.push_back(step);
  }
}

// Links that are (almost) the same are only kept once.
PathFinder::LinkBuilder::LinkKey PathFinder::LinkBuilder::makeLinkKey(const Step& step) const {
  return {static_cast<int>(step.action), step.from, step.to,
          static_cast<int>(std::lround(step.takeoff.x * 20)),
          static_cast<int>(std::lround(step.landing.x * 20)),
          step.needsDoubleJump};
}

optional<PathFinder::Step> PathFinder::LinkBuilder::resolve(const Launch& launch, const float targetX) {
  auto makeStep = [&](const Landing& landing, const float x) {
    return Step{launch.action, launch.from, landing.surface, launch.takeoff,
                {x, getRestFeetY(landing.surface, x)}, launch.isDoubleJump, landing.duration};
  };
  auto isOnTarget = [&](const optional<Landing>& landing, const SurfaceId surface, const float x) {
    return landing && landing->surface == surface &&
        std::abs(landing->x - x) <= kLandingTolerance && canLandAt(surface, x);
  };

  const optional<Landing> first = simulate(launch, targetX);
  if (!first || first->surface == launch.from) {
    return std::nullopt;
  }
  if (isOnTarget(first, first->surface, targetX)) {
    return makeStep(*first, targetX);
  }

  // It came down before it got to the target. Aim at where it came down,
  // or a bit short of that to give the steering room to settle.
  const Surface& s = _pf._surfaces[first->surface];
  const float travel = first->x - launch.center.x;
  const auto [minX, maxX] = getLandingRange(first->surface);
  if (minX > maxX) {
    return std::nullopt;
  }
  const float settleDist = std::min(kSteerSettleDist, std::abs(travel) / 2);
  for (const float dist : {0.f, settleDist}) {
    const float x = std::clamp(first->x - std::copysign(dist, travel), minX, maxX);
    const optional<Landing> landing = simulate(launch, x);
    if (isOnTarget(landing, first->surface, x)) {
      return makeStep(*landing, x);
    }
  }

  // Slowing down on the way there doesn't work (e.g. it clips an edge that
  // the first flight cleared). Repeat the first flight instead, by aiming
  // just far enough past its landing to keep the steering at full speed.
  const float saturationDist = _ability.moveSpeed / kAirSteerGain + .005f;
  const float farX = std::clamp(first->x + std::copysign(saturationDist, travel), s.a.x, s.b.x);
  const optional<Landing> landing = simulate(launch, farX);
  if (landing && landing->surface == first->surface) {
    return makeStep(*landing, farX);
  }
  return std::nullopt;
}

optional<PathFinder::LinkBuilder::Landing>
PathFinder::LinkBuilder::simulate(const Launch& launch, const float targetX) {
  const float moveSpeed = _ability.moveSpeed;
  const float walkDir = (targetX < launch.center.x) ? -1.f : 1.f;

  // Only look at what the circle can get close to: the steering never
  // overshoots, so it stays between the takeoff and the target.
  const float minX = std::min(launch.center.x, targetX) - _clearance - _radius;
  const float maxX = std::max(launch.center.x, targetX) + _clearance + _radius;
  float maxY = launch.center.y + _clearance + .1f;
  if (launch.action == Action::JUMP) {
    maxY += getMaxRise(launch.isDoubleJump ? 2 : 1) + moveSpeed * moveSpeed / (2 * _ability.gravity);
  }

  // Hand-drawn walls may stick out above the ground that they hang from. The
  // circle rolls over such a lip only if it's fast enough, as moveImpl()
  // doesn't push a character that gravity has made faster than `moveSpeed`.
  const float maxLip = std::max(kRestGap, moveSpeed * moveSpeed / (4 * _ability.gravity));
  auto hangsFromCorner = [&](const b2Vec2& end) {
    return (end - launch.corner).Length() <= kJoinTolerance && end.y <= launch.corner.y + maxLip;
  };

  _nearbySolids.clear();
  for (int k = 0; k < static_cast<int>(_pf._solids.size()); k++) {
    const Solid& solid = _pf._solids[k];
    if (solid.b.x < minX || solid.a.x > maxX || std::min(solid.a.y, solid.b.y) > maxY) {
      continue;
    }
    const bool isCornerSolid = launch.hasCorner &&
        (k == _pf._surfaces[launch.from].solid || hangsFromCorner(solid.a) || hangsFromCorner(solid.b));
    const b2Vec2 reach{_clearance + kRestGap, _clearance + kRestGap};
    _nearbySolids.push_back({k, isCornerSolid, b2Min(solid.a, solid.b) - reach, b2Max(solid.a, solid.b) + reach});
  }

  _nearbyPlatforms.clear();
  for (int k = 0; k < static_cast<int>(_pf._geometry.platforms.size()); k++) {
    const Rect& platform = _pf._geometry.platforms[k];
    // That includes the platforms that the character can't stand on: they
    // may still catch it, see `kPlatformCatchMargin`.
    if (platform.max.x >= minX && platform.min.x <= maxX && platform.min.y <= maxY && !_platformPieces[k].empty()) {
      _nearbyPlatforms.push_back(k);
    }
  }

  const float substepLength = std::max(_radius / 2, .01f);
  b2Vec2 center = launch.center;
  b2Vec2 velocity = launch.velocity;
  bool canJumpAgain = launch.isDoubleJump;
  bool isOnCorner = false;
  int pendingPlatform = -1;  // one that may or may not have caught it on the way up
  // Whoever already stands in a hazard should get out of it.
  const bool shouldAvoidHazards = !_pf._surfaces[launch.from].isHazardous;

  for (int step = 0; step * kTimeStep < kMaxAirTime; step++) {
    // What the controller does before the world is stepped.
    if (canJumpAgain && velocity.y <= 0) {
      velocity.y = _ability.jumpSpeed;
      canJumpAgain = false;
    }
    if (isOnCorner) {
      // Still walking: Character::moveImpl() caps the speed while the feet
      // touch the ground, so slow characters creep around the corner.
      velocity.x = walkDir * moveSpeed;
      if (const float speed = velocity.Length(); speed > moveSpeed) {
        velocity *= moveSpeed / speed;
      }
    } else {
      velocity.x = std::clamp((targetX - center.x) * kAirSteerGain, -moveSpeed, moveSpeed);
    }
    isOnCorner = false;

    // b2World::Step()
    velocity.y -= _ability.gravity * kTimeStep;
    const b2Vec2 delta = kTimeStep * velocity;

    // Platforms and one-way grounds aren't solid for a while after
    // Character::jumpDown(), everything else is.
    const bool isDropping = step < launch.numNonSolidSteps;
    if (isDropping) {
      for (const NearbySolid& nearby : _nearbySolids) {
        const Solid& solid = _pf._solids[nearby.index];
        if (!nearby.isWithinReach(center + delta) || (solid.isGround && std::abs(solid.normal.y) > kMinFlatNormalY)) {
          continue;
        }
        float t;
        if ((center + delta - getClosestPoint(center + delta, solid.a, solid.b, t)).Length() < _clearance) {
          return std::nullopt;  // a wall, or stairs, which may or may not be one-way
        }
      }
    }

    // The platforms that the circle touches as the step begins. What they
    // do depends on WorldContactListener::PreSolve().
    for (const int k : _nearbyPlatforms) {
      if (isDropping) {
        break;
      }
      const Rect& platform = _pf._geometry.platforms[k];
      if (center.x <= platform.min.x - kPlatformEdgeMargin || center.x >= platform.max.x + kPlatformEdgeMargin ||
          center.y - _radius >= platform.max.y + kContactSkin ||
          center.y + _radius <= platform.min.y - kContactSkin) {
        continue;
      }

      const float enabledBy = getPlatformEnabledBy(platform, center.y - _radius);
      if (enabledBy <= -kPlatformCatchMargin) {
        continue;  // passes through
      }
      if (center.x <= platform.min.x || center.x >= platform.max.x) {
        // Just past its end: fine on the way up and when walking off it,
        // but too close to call for a circle that is coming down.
        if (velocity.y > 0 || (launch.action == Action::WALK_OFF && k == _pf._surfaces[launch.from].platform)) {
          continue;
        }
        return std::nullopt;
      }
      if (enabledBy <= kPlatformCatchMargin) {
        if (velocity.y <= 0) {
          return std::nullopt;  // too close to call
        }
        pendingPlatform = k;
        continue;
      }
      if (center.y < (platform.min.y + platform.max.y) / 2) {
        return std::nullopt;  // hits it from below
      }
      if (pendingPlatform == k) {
        pendingPlatform = -1;
      }
      if (velocity.y <= 0) {
        const SurfaceId surface = findPiece(_platformPieces[k], center.x);
        if (pendingPlatform >= 0 || !canLandAt(surface, center.x)) {
          return std::nullopt;
        }
        return Landing{surface, center.x, step * kTimeStep};
      }
      // Caught on the way up: box2d pushes the circle out through the top
      // right away (the contact goes through its TOI solver).
      center.y = std::max(center.y, platform.max.y + kRestGap + _radius);
    }

    // box2d sweeps dynamic bodies against static ones, so nothing is skipped
    // at high speeds.
    const int numSubsteps = std::clamp(static_cast<int>(std::ceil(delta.Length() / substepLength)),
                                       1, kMaxNumSubsteps);
    for (int k = 0; k < numSubsteps; k++) {
      // Sliding along something changes the velocity.
      const b2Vec2 previous = center;
      center += (kTimeStep / numSubsteps) * velocity;
      if (shouldAvoidHazards && isTouchingHazard(center)) {
        _linkSet.hasHazardousLinks[launch.from] = true;
        return std::nullopt;
      }

      Contact contact{-1, false};
      switch (collide(launch, previous, center, velocity, contact)) {
        case Hit::FAILED:
          return std::nullopt;
        case Hit::LANDED:
          if (pendingPlatform >= 0) {
            return std::nullopt;
          }
          return Landing{contact.surface, center.x, (step + 1) * kTimeStep};
        case Hit::NONE:
          break;
      }
      isOnCorner = isOnCorner || contact.isOnCorner;
    }

    if (center.y < _minY - 1) {
      return std::nullopt;  // fell out of the map
    }
  }
  return std::nullopt;
}

PathFinder::LinkBuilder::Proximity
PathFinder::LinkBuilder::getProximity(const Solid& solid, const b2Vec2& center) const {
  float t;
  const b2Vec2 closest = getClosestPoint(center, solid.a, solid.b, t);
  const b2Vec2 offset = center - closest;
  return {closest, offset, offset.Length(), t <= 0 || t >= 1, b2Dot(offset, solid.normal) > 0};
}

// Pushes the circle out of what it has run into, and stops it from moving
// further into it. Nothing bounces in this game.
void PathFinder::LinkBuilder::slide(const b2Vec2& closest, const b2Vec2& normal,
                                    b2Vec2& center, b2Vec2& velocity) const {
  center = closest + _radius * normal;
  const float normalSpeed = b2Dot(velocity, normal);
  if (normalSpeed < 0) {
    velocity -= normalSpeed * normal;
  }
}

PathFinder::LinkBuilder::Hit
PathFinder::LinkBuilder::collide(const Launch& launch, const b2Vec2& previousCenter, b2Vec2& center,
                                 b2Vec2& velocity, Contact& contact) const {
  // Walls have no friction, and touching one has no side effects: the circle
  // slides along the vertical ones. These go first, so that a circle which
  // is pressed against a wall isn't seen as being inside of what's on top
  // of that wall.
  for (const NearbySolid& nearby : _nearbySolids) {
    if (!_isSteepWall[nearby.index] || !nearby.isWithinReach(center)) {
      continue;
    }
    const Solid& solid = _pf._solids[nearby.index];
    const Proximity p = getProximity(solid, center);
    if (!p.isAtEnd && p.dist < _radius) {
      slide(p.closest, (p.dist > 1e-4f) ? (1 / p.dist) * p.offset : solid.normal, center, velocity);
    }
  }

  int landedSolid = -1;

  for (const NearbySolid& nearby : _nearbySolids) {
    if (!nearby.isWithinReach(center)) {
      continue;
    }
    const Solid& solid = _pf._solids[nearby.index];
    const Proximity p = getProximity(solid, center);
    if (p.dist >= _clearance || (_isSteepWall[nearby.index] && !p.isAtEnd)) {
      continue;
    }

    // When walking off a ledge, the circle rolls around the ledge's corner
    // and slides down whatever hangs from it.
    if (nearby.isCornerSolid) {
      if (p.dist < _radius) {
        const b2Vec2 normal = (p.dist > 1e-4f) ? (1 / p.dist) * p.offset : solid.normal;
        slide(p.closest, normal, center, velocity);
        contact.isOnCorner = contact.isOnCorner || (nearby.isCornerSolid && normal.y > .1f);
      }
      continue;
    }

    // Below the inside of a flat enough wall: it's a ceiling. Bumping into
    // it only ends the rise, and how far the circle is from it doesn't
    // depend on where exactly it took off. Not so for the underside of a
    // ground: touching it counts as landing, see
    // WorldContactListener::BeginContact().
    if (!solid.isGround && !p.isAtEnd && !p.isAbove && solid.normal.y >= kMinCeilingNormalY) {
      if (p.dist < _radius && velocity.y > 0) {
        slide(p.closest, (p.dist > 1e-4f) ? (1 / p.dist) * p.offset : -solid.normal, center, velocity);
      }
      continue;
    }

    // Above the inside of a walkable ground: it's a floor.
    if (solid.isWalkable && !p.isAtEnd && p.isAbove) {
      if (p.dist > _radius + kRestGap || b2Dot(velocity, solid.normal) > 0) {
        continue;
      }
      if (velocity.y > 0) {
        return Hit::FAILED;  // ran into a slope while still rising
      }
      if (landedSolid < 0) {
        landedSolid = nearby.index;
      }
      continue;
    }

    // The end of an edge is harmless if it's also the end of the floor
    // under the circle, or of the ground that the circle has just left.
    if (p.isAtEnd &&
        ((p.dist >= _radius && isGraceEnd(launch, p.closest)) || isOverFloorEndingAt(center, p.closest))) {
      continue;
    }
    return Hit::FAILED;  // too close to a ledge's corner, a slanted wall, or the underside of a ground
  }

  // A platform that the circle comes down on from above. box2d stops the
  // circle on first touch and evaluates the contact there.
  if (velocity.y <= 0) {
    for (const int k : _nearbyPlatforms) {
      const Rect& platform = _pf._geometry.platforms[k];
      const float touchFeetY = platform.max.y + kContactSkin;
      if (center.x <= platform.min.x - kPlatformEdgeMargin || center.x >= platform.max.x + kPlatformEdgeMargin ||
          previousCenter.y - _radius < touchFeetY || center.y - _radius >= touchFeetY) {
        continue;
      }
      const float enabledBy = getPlatformEnabledBy(platform, touchFeetY);
      if (enabledBy <= -kPlatformCatchMargin) {
        continue;  // passes through
      }
      if (enabledBy <= kPlatformCatchMargin || center.x <= platform.min.x || center.x >= platform.max.x) {
        return Hit::FAILED;  // too close to call
      }
      contact.surface = findPiece(_platformPieces[k], center.x);
      return canLandAt(contact.surface, center.x) ? Hit::LANDED : Hit::FAILED;
    }
  }

  if (landedSolid < 0) {
    return Hit::NONE;
  }
  // A steep slope has little friction (see GameMap::createPolylines()): the
  // circle keeps sliding along it until the character stops itself, and it
  // must not slide off the surface that it came down on.
  const Solid& solid = _pf._solids[landedSolid];
  const b2Vec2 d = solid.b - solid.a;
  float slideX = 0;
  if (std::abs(d.y) >= kMinSlipperySlope * d.x) {
    const b2Vec2 tangent = (1 / d.Length()) * d;
    const float speed = b2Dot(velocity, tangent) - _ability.gravity * tangent.y * kSlideTime / 2;
    slideX = speed * kSlideTime * tangent.x;
  }
  contact.surface = findPiece(_solidPieces[landedSolid], center.x);
  return (canLandAt(contact.surface, center.x) && canLandAt(contact.surface, center.x + slideX)) ?
      Hit::LANDED : Hit::FAILED;
}

bool PathFinder::LinkBuilder::isOverFloorEndingAt(const b2Vec2& center, const b2Vec2& end) const {
  for (const NearbySolid& nearby : _nearbySolids) {
    const Solid& solid = _pf._solids[nearby.index];
    if (!solid.isWalkable ||
        ((solid.a - end).Length() > kJoinTolerance && (solid.b - end).Length() > kJoinTolerance)) {
      continue;
    }
    const Proximity p = getProximity(solid, center);
    if (!p.isAtEnd && p.isAbove) {
      return true;
    }
  }
  return false;
}

// Landings are aimed at the landing range, and may miss it by the slack.
bool PathFinder::LinkBuilder::canLandAt(const SurfaceId surface, const float x) const {
  const auto [minX, maxX] = getLandingRange(surface);
  return x >= minX - kInsetSlack && x <= maxX + kInsetSlack;
}

// The ends of the ground that the circle has just left are right next to it,
// but they are behind it, so they don't need the safety margin.
bool PathFinder::LinkBuilder::isGraceEnd(const Launch& launch, const b2Vec2& end) const {
  const Surface& s = _pf._surfaces[launch.from];
  switch (launch.action) {
    case Action::JUMP:
      return (end - s.a).Length() <= kJoinTolerance || (end - s.b).Length() <= kJoinTolerance;
    case Action::WALK_OFF:
      return launch.hasCorner &&
          std::abs(end.x - launch.corner.x) <= kJoinTolerance &&
          end.y <= launch.corner.y + kJoinTolerance;
    default:
      return false;
  }
}

// `sideI` is the direction in which `i` extends from the junction; `j`
// extends the other way.
bool PathFinder::LinkBuilder::isJunctionBlocked(const SurfaceId i, const int sideI, const float xi,
                                                const SurfaceId j, const float xj) const {
  const Surface& si = _pf._surfaces[i];
  const Surface& sj = _pf._surfaces[j];
  const float bandTop = 2 * _radius + kBandBottom;
  const float probeDist = std::max(2 * _radius, kJunctionProbeDist);
  const float probeXi = std::clamp(xi + sideI * probeDist, si.a.x, si.b.x);
  const float probeXj = std::clamp(xj - sideI * probeDist, sj.a.x, sj.b.x);
  return _pf.isBandBlocked(si, xi, probeXi, bandTop, sj.solid) ||
         _pf.isBandBlocked(sj, xj, probeXj, bandTop, si.solid);
}

// A character can't stand on a platform if its body center is too low for
// the contact to be enabled: it falls through.
bool PathFinder::LinkBuilder::isUsable(const SurfaceId surface) const {
  const Surface& s = _pf._surfaces[surface];
  return !s.isPlatform ||
      getPlatformEnabledBy(_pf._geometry.platforms[s.platform], s.a.y + kContactSkin) > kPlatformCatchMargin;
}

bool PathFinder::LinkBuilder::isRightUnderPlatform(const b2Vec2& end, const Rect& platform) const {
  const float depth = platform.max.y - end.y;
  return end.x > platform.min.x && end.x < platform.max.x && depth > 0 && depth <= kMaxDepthUnderPlatform;
}

// A wall that hangs from the end of a ground may stick out above it. Feet
// that come to rest on the tip of the wall aren't on the ground, so landings
// must stay this far away from the end. 0 if there's no such wall.
float PathFinder::LinkBuilder::getWallLipInset(const Surface& surface, const int end) const {
  const b2Vec2& corner = end ? surface.b : surface.a;
  float inset = 0;
  for (const Solid& solid : _pf._solids) {
    if (solid.isGround) {
      continue;
    }
    for (const b2Vec2& tip : {solid.a, solid.b}) {
      const float height = tip.y - corner.y;
      if (std::abs(tip.x - corner.x) > kJoinTolerance || height <= 0 || height > kJoinTolerance) {
        continue;
      }
      // How far the center of a circle that rests on the ground has to be
      // from the tip for the two not to touch.
      const float dy = _radius - height;
      const float dx = std::sqrt(std::max(0.f, _radius * _radius - dy * dy));
      const float overlap = end ? corner.x - tip.x : tip.x - corner.x;
      inset = std::max(inset, dx + overlap + kInsetSlack);
    }
  }
  return inset;
}

// By how much the contact with `platform` is enabled, see
// WorldContactListener::PreSolve(). Disabled if negative.
float PathFinder::LinkBuilder::getPlatformEnabledBy(const Rect& platform, const float feetY) const {
  const float platformCenterY = (platform.min.y + platform.max.y) / 2;
  return feetY + _ability.bodyHalfHeight - (platformCenterY + _ability.platformLandingOffset);
}

float PathFinder::LinkBuilder::getRestFeetY(const SurfaceId surface, const float x) const {
  const Surface& s = _pf._surfaces[surface];
  return _pf.getSurfaceY(surface, x) + _radius * (getSlopeFactor(s.a, s.b) - 1);
}

pair<float, float> PathFinder::LinkBuilder::getTakeoffRange(const SurfaceId surface) const {
  const Surface& s = _pf._surfaces[surface];
  return {s.a.x + kTakeoffInset, s.b.x - kTakeoffInset};
}

// The center of the circle has to come down inside of the surface, or it
// falls past a platform, or ends up on the next surface. On a ledge it only
// has to be over the ground: the feet stay where they are once they are down.
pair<float, float> PathFinder::LinkBuilder::getLandingRange(const SurfaceId surface) const {
  const Surface& s = _pf._surfaces[surface];
  auto getInset = [&](const int end) {
    const float inset = (s.isPlatform || _isEndJoined[surface][end]) ? kLandingInset : kLedgeLandingInset;
    return std::max(inset, _wallLipInsets[surface][end]);
  };
  return {s.a.x + getInset(0), s.b.x - getInset(1)};
}

// A platform catches the feet a little below its top, see simulate().
float PathFinder::LinkBuilder::getPlatformReachBonus(const SurfaceId surface) const {
  const Surface& s = _pf._surfaces[surface];
  if (!s.isPlatform) {
    return 0;
  }
  return std::max(0.f, getPlatformEnabledBy(_pf._geometry.platforms[s.platform], s.a.y)) + kRestGap;
}

PathFinder::SurfaceId PathFinder::LinkBuilder::findPiece(const vector<SurfaceId>& pieces, const float x) const {
  for (const SurfaceId piece : pieces) {
    if (x <= _pf._surfaces[piece].b.x) {
      return piece;
    }
  }
  return pieces.back();
}

float PathFinder::LinkBuilder::getMaxRise(const int numJumps) const {
  return numJumps * _ability.jumpSpeed * _ability.jumpSpeed / (2 * _ability.gravity);
}

float PathFinder::LinkBuilder::getAirTime(const float rise, const int numJumps) const {
  const float maxRise = getMaxRise(numJumps);
  if (rise > maxRise) {
    return -1;
  }
  const float fallTime = std::sqrt(2 * (maxRise - rise) / _ability.gravity);
  return std::min(kMaxAirTime, numJumps * _ability.jumpSpeed / _ability.gravity + fallTime);
}

float PathFinder::LinkBuilder::getRiseTime(const float rise) const {
  if (rise <= 0) {
    return 0;
  }

  const float v = _ability.jumpSpeed;
  const float g = _ability.gravity;
  const float singleRise = getMaxRise(1);
  if (rise < singleRise) {
    return (v - std::sqrt(v * v - 2 * g * rise)) / g;
  }
  if (_ability.canDoubleJump && rise < 2 * singleRise) {
    return v / g + (v - std::sqrt(v * v - 2 * g * (rise - singleRise))) / g;
  }
  return -1;
}

PathFinder::PathFinder() : _generation{nextGeneration()} {}

void PathFinder::build(const Geometry& geometry) {
  _generation = nextGeneration();
  _geometry = geometry;
  _solids.clear();
  _surfaces.clear();
  _linkSets.clear();

  auto addSolid = [this](const Segment& segment, const bool isGround) {
    Solid solid{segment.a, segment.b, {0, 1}, isGround, false};
    if (solid.a.x > solid.b.x) {
      std::swap(solid.a, solid.b);
    }
    const b2Vec2 d = solid.b - solid.a;
    const float length = d.Length();
    if (length <= 0) {
      return;
    }
    solid.normal = {-d.y / length, d.x / length};
    solid.isWalkable = isGround && d.x >= kMinSurfaceLength && std::abs(d.y) <= kMaxWalkableSlope * d.x;
    _solids.push_back(solid);
  };
  for (const Segment& ground : geometry.grounds) {
    addSolid(ground, /*isGround=*/true);
  }
  for (const Segment& wall : geometry.walls) {
    addSolid(wall, /*isGround=*/false);
  }

  vector<Surface> wholeSurfaces;
  for (int k = 0; k < static_cast<int>(_solids.size()); k++) {
    if (_solids[k].isWalkable) {
      wholeSurfaces.push_back({_solids[k].a, _solids[k].b, false, 0, k, -1, false});
    }
  }
  for (int k = 0; k < static_cast<int>(geometry.platforms.size()); k++) {
    // The contact with a platform depends on the x of the body's center, so
    // the top side is walkable for the full width of the platform.
    const Rect& platform = geometry.platforms[k];
    if (platform.max.x - platform.min.x >= kMinSurfaceLength) {
      wholeSurfaces.push_back({{platform.min.x, platform.max.y}, {platform.max.x, platform.max.y},
                               true, (platform.min.y + platform.max.y) / 2, -1, k, false});
    }
  }

  // Split the surfaces wherever something blocks walking along them, and
  // around hazards.
  vector<float> splits;
  for (const Surface& whole : wholeSurfaces) {
    splits.clear();
    for (int k = 0; k < static_cast<int>(_solids.size()); k++) {
      if (k == whole.solid) {
        continue;
      }
      const optional<HeightRange> heights = getHeightRange(
          whole.a, whole.b, _solids[k].a, _solids[k].b, whole.a.x + kJoinTolerance, whole.b.x - kJoinTolerance);
      if (heights && heights->max > kBandBottom && heights->min < kSplitBandTop) {
        splits.push_back(heights->xAtSurface);
      }
    }
    const vector<pair<float, float>> hazardousRanges = getHazardousRanges(whole);
    for (const auto& [minX, maxX] : hazardousRanges) {
      splits.push_back(minX);
      splits.push_back(maxX);
    }
    std::sort(splits.begin(), splits.end());

    auto addPiece = [&](Surface piece) {
      for (const auto& [minX, maxX] : hazardousRanges) {
        // Splits that would leave a tiny piece are skipped, so allow for that.
        if (std::min(piece.b.x, maxX) - std::max(piece.a.x, minX) >= kMinSurfaceLength) {
          piece.isHazardous = true;
        }
      }
      _surfaces.push_back(piece);
    };

    Surface piece = whole;
    for (const float x : splits) {
      if (x - piece.a.x < kMinSurfaceLength || whole.b.x - x < kMinSurfaceLength) {
        continue;
      }
      piece.b = {x, getLineY(whole.a, whole.b, x)};
      addPiece(piece);
      piece.a = piece.b;
    }
    piece.b = whole.b;
    addPiece(piece);
  }
}

bool PathFinder::isTouchingHazard(const b2Vec2& feetPos, const float feetRadius) const {
  const b2Vec2 center{feetPos.x, feetPos.y + feetRadius};
  const float minDist = feetRadius + kHazardMargin;
  for (const Rect& hazard : _geometry.hazards) {
    const b2Vec2 closest = b2Clamp(center, hazard.min, hazard.max);
    if ((center - closest).LengthSquared() < minDist * minDist) {
      return true;
    }
  }
  return false;
}

vector<pair<float, float>> PathFinder::getHazardousRanges(const Surface& surface) const {
  constexpr float kReach = kHazardFeetRadius + kHazardMargin;
  vector<pair<float, float>> ranges;
  for (const Rect& hazard : _geometry.hazards) {
    const float minX = std::max(surface.a.x, hazard.min.x - kReach);
    const float maxX = std::min(surface.b.x, hazard.max.x + kReach);
    if (minX >= maxX) {
      continue;
    }
    const float y0 = getLineY(surface.a, surface.b, minX);
    const float y1 = getLineY(surface.a, surface.b, maxX);
    if (hazard.max.y >= std::min(y0, y1) - kHazardMargin &&
        hazard.min.y <= std::max(y0, y1) + 2 * kHazardFeetRadius + kHazardMargin) {
      ranges.push_back({minX, maxX});
    }
  }
  return ranges;
}

optional<PathFinder::SurfaceId> PathFinder::locateSurface(const b2Vec2& feetPos) const {
  optional<SurfaceId> closest;
  float minDist = numeric_limits<float>::max();

  for (SurfaceId i = 0; i < getNumSurfaces(); i++) {
    const Surface& s = _surfaces[i];
    const float overhang = std::max({0.f, s.a.x - feetPos.x, feetPos.x - s.b.x});
    if (overhang > (s.isPlatform ? 0 : kMaxOverhang)) {
      continue;
    }

    // The circle drops as it rolls over the end of a ground.
    const float dy = feetPos.y - getSurfaceY(i, feetPos.x);
    if (dy > kLocateAbove + kMaxFeetRadius * (getSlopeFactor(s.a, s.b) - 1) ||
        dy < -kLocateBelow - overhang) {
      continue;
    }

    const float dist = std::abs(dy) + overhang;
    if (dist < minDist) {
      minDist = dist;
      closest = i;
    }
  }
  return closest;
}

optional<PathFinder::SurfaceId> PathFinder::findSurfaceBelow(const b2Vec2& feetPos) const {
  optional<SurfaceId> highest;
  float maxY = numeric_limits<float>::lowest();

  for (SurfaceId i = 0; i < getNumSurfaces(); i++) {
    const Surface& s = _surfaces[i];
    if (feetPos.x < s.a.x || feetPos.x > s.b.x) {
      continue;
    }
    const float y = getSurfaceY(i, feetPos.x);
    if (y <= feetPos.y + kLocateBelow && y > maxY) {
      maxY = y;
      highest = i;
    }
  }
  return highest;
}

optional<PathFinder::Path> PathFinder::findPath(const SurfaceId srcSurface, const float srcX,
                                                const SurfaceId dstSurface, const float dstX,
                                                const Ability& ability) {
  if (!isValidSurface(srcSurface) || !isValidSurface(dstSurface)) {
    return std::nullopt;
  }
  if (srcSurface == dstSurface) {
    return Path{};
  }
  if (ability.moveSpeed <= 0) {
    return std::nullopt;
  }

  const LinkSet& linkSet = getLinkSet(ability);
  const vector<Step>& links = linkSet.links;
  const float moveSpeed = ability.moveSpeed;

  // A* over states. State 0 is the start, state k + 1 is "just landed via
  // link k", and the last state is the goal. The cost is time. No way of
  // moving is faster than `moveSpeed` horizontally, so the horizontal
  // distance to the goal over `moveSpeed` never overestimates.
  const int numStates = static_cast<int>(links.size()) + 2;
  const int goal = numStates - 1;
  const float goalX = std::clamp(dstX, getSurfaceMinX(dstSurface), getSurfaceMaxX(dstSurface));

  auto getSurface = [&](const int state) { return state == 0 ? srcSurface : links[state - 1].to; };
  auto getX = [&](const int state) {
    return state == 0 ? std::clamp(srcX, getSurfaceMinX(srcSurface), getSurfaceMaxX(srcSurface))
                      : links[state - 1].landing.x;
  };
  auto getWalkTime = [&](const SurfaceId surface, const float x0, const float x1) {
    const Surface& s = _surfaces[surface];
    return std::abs(x1 - x0) * getSlopeFactor(s.a, s.b) / moveSpeed;
  };
  auto getLinkTime = [&](const Step& link) {
    const float minTime = std::abs(link.landing.x - link.takeoff.x) / moveSpeed;
    switch (link.action) {
      case Action::WALK:
        return minTime;
      case Action::JUMP:
        return std::max(minTime, link.duration) + (link.needsDoubleJump ? kDoubleJumpPenalty : kJumpPenalty);
      case Action::WALK_OFF:
        return std::max(minTime, link.duration) + kWalkOffPenalty;
      case Action::DROP_THROUGH:
        return std::max(minTime, link.duration) + kDropThroughPenalty;
    }
    return minTime;
  };

  vector<float> costs(numStates, numeric_limits<float>::max());
  vector<int> parents(numStates, -1);
  vector<bool> isClosed(numStates, false);

  // Ties are broken by the state's index, so the result is deterministic.
  using Entry = pair<float, int>;  // (cost + estimate, state)
  priority_queue<Entry, vector<Entry>, greater<Entry>> open;
  costs[0] = 0;
  open.push({std::abs(getX(0) - goalX) / moveSpeed, 0});

  while (!open.empty()) {
    const int state = open.top().second;
    open.pop();
    if (isClosed[state]) {
      continue;
    }
    isClosed[state] = true;

    if (state == goal) {
      break;
    }

    const SurfaceId surface = getSurface(state);
    const float x = getX(state);

    if (surface == dstSurface) {
      const float cost = costs[state] + getWalkTime(surface, x, goalX);
      if (cost < costs[goal]) {
        costs[goal] = cost;
        parents[goal] = state;
        open.push({cost, goal});
      }
    }

    for (const int k : linkSet.outLinks[surface]) {
      const Step& link = links[k];
      const float cost = costs[state] + getWalkTime(surface, x, link.takeoff.x) + getLinkTime(link);
      if (!isClosed[k + 1] && cost < costs[k + 1]) {
        costs[k + 1] = cost;
        parents[k + 1] = state;
        open.push({cost + std::abs(link.landing.x - goalX) / moveSpeed, k + 1});
      }
    }
  }

  if (parents[goal] < 0) {
    return std::nullopt;
  }

  Path path;
  for (int state = parents[goal]; state > 0; state = parents[state]) {
    path.push_back(links[state - 1]);
  }
  std::reverse(path.begin(), path.end());
  return path;
}

float PathFinder::getSurfaceY(const SurfaceId surface, const float x) const {
  const Surface& s = _surfaces[surface];
  return getLineY(s.a, s.b, std::clamp(x, s.a.x, s.b.x));
}

const vector<PathFinder::Step>& PathFinder::getLinks(const Ability& ability) {
  return getLinkSet(ability).links;
}

bool PathFinder::hasLinksFrom(const SurfaceId surface, const Ability& ability) {
  if (!isValidSurface(surface)) {
    return false;
  }
  const LinkSet& linkSet = getLinkSet(ability);
  return static_cast<size_t>(surface) < linkSet.outLinks.size() &&
      (!linkSet.outLinks[surface].empty() || linkSet.hasHazardousLinks[surface]);
}

uint32_t PathFinder::nextGeneration() {
  static atomic<uint32_t> generation{0};
  return ++generation;
}

PathFinder::AbilityKey PathFinder::makeAbilityKey(const Ability& ability) {
  auto quantize = [](const float value) { return static_cast<int>(std::lround(value * 1000)); };
  return {quantize(ability.jumpSpeed), ability.canDoubleJump, quantize(ability.gravity),
          quantize(ability.moveSpeed), quantize(ability.feetRadius), quantize(ability.bodyHalfHeight),
          quantize(ability.dropThroughDuration), quantize(ability.platformLandingOffset)};
}

const PathFinder::LinkSet& PathFinder::getLinkSet(const Ability& ability) {
  const auto [it, isNew] = _linkSets.try_emplace(makeAbilityKey(ability));
  if (isNew) {
    LinkBuilder{*this, ability, it->second}.build();
  }
  return it->second;
}

bool PathFinder::isBandBlocked(const Surface& surface, float x0, float x1,
                               const float bandTop, const int ignoredSolid) const {
  if (x0 > x1) {
    std::swap(x0, x1);
  }
  for (int k = 0; k < static_cast<int>(_solids.size()); k++) {
    if (k == surface.solid || k == ignoredSolid) {
      continue;
    }
    const optional<HeightRange> heights = getHeightRange(surface.a, surface.b, _solids[k].a, _solids[k].b, x0, x1);
    if (heights && heights->max > kBandBottom && heights->min < bandTop) {
      return true;
    }
  }
  return false;
}

}  // namespace requiem
