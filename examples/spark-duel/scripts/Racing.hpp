#ifndef SPARK_DUEL_RACING_HPP
#define SPARK_DUEL_RACING_HPP

// Rules shared by the Spark Duel scripts: the arena size, how a racer moves
// and what counts as touching the spark. The human racer and the trained
// rival go through the same stepRacer(), which keeps the duel fair.
//
// The scripts keep their state in members and in the ECS. Training runs
// several copies of the world in one process, and a variable shared through
// this header would leak between those copies.

#include <algorithm>
#include <cmath>
#include <string>

#include "engine/hades.hpp"
#include "engine/core/ecs/world_utils.hpp"

namespace duel
{
  constexpr float kArenaHalfX = 11.5f;
  constexpr float kArenaHalfZ = 7.5f;
  constexpr float kRacerRadius = 0.5f;
  constexpr float kCatchDistance = 0.95f; // racer radius, spark radius and a little slack
  constexpr float kThrust = 24.0f;        // acceleration under full input
  constexpr float kDrag = 2.4f;           // gives a top speed of kThrust / kDrag
  constexpr float kTopSpeed = kThrust / kDrag;
  constexpr float kBenchHeight = -50.0f;  // racers parked below this height sit out

  struct Motion
  {
    float velX = 0.0f;
    float velZ = 0.0f;
    // Where the racer left its entity after the last step. A different
    // position on the next step means the match moved the racer (to the start
    // line, say), and the racer then starts again from rest.
    float lastX = 0.0f;
    float lastZ = 0.0f;
    bool placed = false;
  };

  inline hades::PositionComponent3D &position(hades::ScriptContext &ctx, hades::Entity::EntityId entity)
  {
    return ctx.componentManager.getComponent<hades::PositionComponent3D>(entity);
  }

  inline bool benched(const hades::PositionComponent3D &pos)
  {
    return pos.y < kBenchHeight * 0.5f;
  }

  /// Advances a racer by one step under a thrust direction in [-1, 1] per axis.
  inline void stepRacer(hades::PositionComponent3D &pos, Motion &motion, float inputX, float inputZ, float dt)
  {
    if (!motion.placed || std::abs(pos.x - motion.lastX) > 1e-4f || std::abs(pos.z - motion.lastZ) > 1e-4f)
    {
      motion.velX = 0.0f;
      motion.velZ = 0.0f;
      motion.placed = true;
    }

    const float length = std::sqrt(inputX * inputX + inputZ * inputZ);
    if (length > 1.0f)
    {
      inputX /= length;
      inputZ /= length;
    }

    motion.velX += inputX * kThrust * dt;
    motion.velZ += inputZ * kThrust * dt;
    const float decay = std::exp(-kDrag * dt);
    motion.velX *= decay;
    motion.velZ *= decay;

    pos.x += motion.velX * dt;
    pos.z += motion.velZ * dt;

    // Walls take most of the speed out of a racer that runs into them.
    const float limitX = kArenaHalfX - kRacerRadius;
    const float limitZ = kArenaHalfZ - kRacerRadius;
    if (std::abs(pos.x) > limitX)
    {
      pos.x = std::clamp(pos.x, -limitX, limitX);
      motion.velX *= -0.3f;
    }
    if (std::abs(pos.z) > limitZ)
    {
      pos.z = std::clamp(pos.z, -limitZ, limitZ);
      motion.velZ *= -0.3f;
    }

    motion.lastX = pos.x;
    motion.lastZ = pos.z;
  }

  inline float distance(const hades::PositionComponent3D &a, const hades::PositionComponent3D &b)
  {
    return std::hypot(a.x - b.x, a.z - b.z);
  }

  inline std::string nameOf(hades::ScriptContext &ctx, hades::Entity::EntityId entity)
  {
    if (!ctx.componentManager.hasComponent<hades::NameComponent>(entity))
    {
      return {};
    }
    return ctx.componentManager.getComponent<hades::NameComponent>(entity).value;
  }

  /// First entity in the world of the calling script with this name.
  inline hades::Entity::EntityId findByName(hades::ScriptContext &ctx, const std::string &name)
  {
    const auto world = hades::world_for_entity(ctx.entityId, ctx.componentManager);
    for (hades::Entity::EntityId entity : ctx.entityManager.getAllEntities())
    {
      if (nameOf(ctx, entity) == name && hades::world_for_entity(entity, ctx.componentManager) == world)
      {
        return entity;
      }
    }
    return hades::Entity::INVALID;
  }
}

#endif
