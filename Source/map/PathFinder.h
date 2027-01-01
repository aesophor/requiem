// Copyright (c) 2023-2026 Marco Wang <m.aesophor@gmail.com>. All rights reserved.

#ifndef REQUIEM_MAP_PATH_FINDER_H_
#define REQUIEM_MAP_PATH_FINDER_H_

#include <cstdint>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include <box2d/b2_math.h>

namespace requiem {

// A* pathfinding over a navigation graph of a side-scrolling map.
//
// Nodes are walkable surfaces: Ground edges and the top sides of Platforms,
// split wherever a wall or another ground edge blocks walking along them.
// Links say how to get from one surface to another: walk across a junction,
// jump, walk off a ledge, or drop through a platform.
//
// Jump and drop links depend on what the moving character can do, so they are
// built per `Ability` (on first use, then cached) by simulating the character's
// feet circle through the map's collision geometry.
//
// This class only depends on box2d's math types, so that it can be built and
// tested outside the game. All units are meters, y grows upwards, and
// "feet position" means the lowest point of a character's feet fixture.
class PathFinder final {
 public:
  using SurfaceId = int;

  struct Segment {
    b2Vec2 a;
    b2Vec2 b;
  };

  struct Rect {
    b2Vec2 min;
    b2Vec2 max;
  };

  // The map's static collision geometry.
  struct Geometry {
    // Two-sided solid edges. Characters can jump up through some of them (see
    // GameMap::isOneWayGround()), but the path finder doesn't make use of that.
    std::vector<Segment> grounds;
    std::vector<Segment> walls;    // two-sided solid edges
    std::vector<Rect> platforms;   // one-way: solid only when landing on top
    std::vector<Rect> hazards;     // not solid, but no link may touch them, e.g. spikes
  };

  // What a character's body can do. Filled from the game's real numbers
  // (see NpcController), never from guesses.
  struct Ability {
    float jumpSpeed;              // upward speed right after Character::jump(); 0 if it can't jump
    bool canDoubleJump;           // a second jump mid-air, which resets the vertical speed to `jumpSpeed`
    float gravity;                // positive
    float moveSpeed;              // max horizontal speed, on the ground and mid-air
    float feetRadius;             // the feet circle is the only solid fixture of a character
    float bodyHalfHeight;         // body center above the feet position
    float dropThroughDuration;    // how long platforms stay non-solid after Character::jumpDown()
    float platformLandingOffset;  // a platform is solid iff body center y > platform center y + this,
                                  // and body center x is within the platform (WorldContactListener::PreSolve)
  };

  enum class Action {
    WALK,          // walk across the junction of two surfaces
    JUMP,          // jump from `takeoff` and steer towards `landing`
    WALK_OFF,      // walk past the end of a surface and fall, steering towards `landing`
    DROP_THROUGH,  // Character::jumpDown() at `takeoff` (platforms only), steering towards `landing`
  };

  // One link of a path. How a controller must execute it (the links were
  // validated by simulating exactly this):
  // - Walk along `from` until the feet are within `kTakeoffTolerance` of `takeoff.x`.
  // - JUMP: jump. If `needsDoubleJump`, jump again once the vertical speed is <= 0.
  // - WALK_OFF: keep walking in the direction of `landing.x - takeoff.x` until airborne.
  // - DROP_THROUGH: jump down.
  // - While airborne, set the horizontal speed to
  //   clamp((landing.x - feet.x) * kAirSteerGain, -moveSpeed, moveSpeed) every frame.
  struct Step {
    Action action;
    SurfaceId from;
    SurfaceId to;
    b2Vec2 takeoff;        // feet position on `from`
    b2Vec2 landing;        // feet position on `to` to steer towards; the touchdown can be a little short of it
    bool needsDoubleJump;  // JUMP only
    float duration;        // seconds from `takeoff` to the touchdown
  };

  using Path = std::vector<Step>;

  static constexpr float kAirSteerGain = 8.f;
  static constexpr float kTakeoffTolerance = .04f;

  PathFinder();
  PathFinder(const PathFinder&) = delete;
  PathFinder& operator=(const PathFinder&) = delete;

  // Builds the surfaces from the map's geometry. Drops all cached links.
  void build(const Geometry& geometry);

  // Unique per PathFinder instance and per build(). Surface ids and paths are
  // only meaningful for the generation they came from, so holders of either
  // must compare this before using them (the map may have changed).
  inline uint32_t getGeneration() const { return _generation; }

  // Returns the surface that a character with its feet at `feetPos` is
  // standing on, or nullopt if it's airborne (or outside the map).
  std::optional<SurfaceId> locateSurface(const b2Vec2& feetPos) const;

  // Returns the first surface straight below `feetPos` that it would land on,
  // or nullopt if there's none.
  std::optional<SurfaceId> findSurfaceBelow(const b2Vec2& feetPos) const;

  // Finds the fastest path from `srcX` on `srcSurface` to `dstX` on
  // `dstSurface` with A* (each jump or drop costs a small extra penalty).
  // Returns an empty path if no surface change is needed, or nullopt if the
  // destination is unreachable with `ability`.
  std::optional<Path> findPath(const SurfaceId srcSurface, const float srcX,
                               const SurfaceId dstSurface, const float dstX,
                               const Ability& ability);

  inline int getNumSurfaces() const { return static_cast<int>(_surfaces.size()); }
  inline bool isValidSurface(const SurfaceId surface) const { return surface >= 0 && surface < getNumSurfaces(); }
  inline bool isPlatform(const SurfaceId surface) const { return _surfaces[surface].isPlatform; }
  // Whether a feet circle whose lowest point is at `feetPos` touches a hazard,
  // or is about to.
  bool isTouchingHazard(const b2Vec2& feetPos, const float feetRadius) const;
  // Whether standing on `surface` means touching a hazard.
  inline bool isHazardous(const SurfaceId surface) const { return _surfaces[surface].isHazardous; }
  inline float getSurfaceMinX(const SurfaceId surface) const { return _surfaces[surface].a.x; }
  inline float getSurfaceMaxX(const SurfaceId surface) const { return _surfaces[surface].b.x; }
  // The surface's height at `x` (clamped to the surface's extent).
  float getSurfaceY(const SurfaceId surface, const float x) const;

  // Whether `ability` can leave `surface` at all. It can't if the path finder
  // doesn't trust the surface to hold the character, e.g. a platform so thin
  // that the one-way rule barely enables the contact for a short body.
  // Returns true if the only ways off it lead through a hazard: it's better to
  // stay there.
  bool hasLinksFrom(const SurfaceId surface, const Ability& ability);

  // For tests and debugging: every link that `ability` can use.
  const std::vector<Step>& getLinks(const Ability& ability);

 private:
  // A Ground or Wall edge. Both sides are solid.
  struct Solid {
    b2Vec2 a;       // left end
    b2Vec2 b;       // right end
    b2Vec2 normal;  // unit normal of the upper side
    bool isGround;
    bool isWalkable;  // a Ground that's not too steep to stand on
  };

  struct Surface {
    b2Vec2 a;  // left end
    b2Vec2 b;  // right end
    bool isPlatform;
    float platformCenterY;  // platforms only
    int solid;     // index into `_solids`, or -1 for platforms
    int platform;  // index into `_geometry.platforms`, or -1 for grounds
    bool isHazardous;  // walking along it means touching a hazard
  };

  // The links of one `Ability`.
  struct LinkSet {
    std::vector<Step> links;
    std::vector<std::vector<int>> outLinks;  // surface -> indices into `links`
    std::vector<bool> hasHazardousLinks;     // surface -> whether a way off it was dropped because of a hazard
  };

  // Builds a `LinkSet` by simulating the feet circle (see PathFinder.cc).
  class LinkBuilder;

  using AbilityKey = std::tuple<int, bool, int, int, int, int, int, int>;

  static uint32_t nextGeneration();
  static AbilityKey makeAbilityKey(const Ability& ability);
  const LinkSet& getLinkSet(const Ability& ability);

  // Returns true if a solid other than the surface's own edge and
  // `ignoredSolid` rises into the band between `kBandBottom` and `bandTop`
  // above the surface (extended as a line) somewhere within [x0, x1].
  bool isBandBlocked(const Surface& surface, float x0, float x1,
                     const float bandTop, const int ignoredSolid) const;

  // Returns the parts of `surface` where the feet would touch a hazard, as
  // ranges of x.
  std::vector<std::pair<float, float>> getHazardousRanges(const Surface& surface) const;

  uint32_t _generation;
  Geometry _geometry;
  std::vector<Solid> _solids;
  std::vector<Surface> _surfaces;
  std::map<AbilityKey, LinkSet> _linkSets;
};

}  // namespace requiem

#endif  // REQUIEM_MAP_PATH_FINDER_H_
