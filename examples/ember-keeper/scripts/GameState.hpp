#ifndef EMBER_KEEPER_GAME_STATE_HPP
#define EMBER_KEEPER_GAME_STATE_HPP

// State shared by the three Ember Keeper scripts. The engine compiles the
// scripts of a project into one library, which lets them talk through a
// plain inline object in a common header.

#include <algorithm>
#include <cmath>
#include <string>

#include "engine/hades.hpp"
#include "engine/core/ecs/hierarchy_utils.hpp"

namespace ember
{
  // Half extents of the walkable floor, measured to the inner wall faces.
  constexpr float kArenaHalfX = 11.5f;
  constexpr float kArenaHalfZ = 7.5f;
  constexpr float kPlayerRadius = 0.5f;

  enum class Phase
  {
    Title,
    Playing,
    Paused,
    GameOver,
  };

  struct Shared
  {
    Phase phase = Phase::Title;

    // Written by PlayerController, read by the director and the camera.
    float playerX = 0.0f;
    float playerZ = 0.0f;
    bool dashing = false;
    float dashReady = 1.0f; // 0 right after a dash, 1 when it is available again

    // Written by GameDirector.
    float hurtTimer = 0.0f;   // seconds of invulnerability left after a hit
    float knockX = 0.0f;      // velocity added to the player by a hit
    float knockZ = 0.0f;
    float shake = 0.0f;       // camera shake strength, decays over time
    bool resetPlayer = false; // asks PlayerController to return to the centre
  };

  inline Shared &shared()
  {
    static Shared state;
    return state;
  }

  inline hades::PositionComponent3D &position(hades::ScriptContext &ctx, hades::Entity::EntityId entity)
  {
    return ctx.componentManager.getComponent<hades::PositionComponent3D>(entity);
  }

  inline hades::ScaleComponent3D &scale(hades::ScriptContext &ctx, hades::Entity::EntityId entity)
  {
    return ctx.componentManager.getComponent<hades::ScaleComponent3D>(entity);
  }

  inline hades::Material &material(hades::ScriptContext &ctx, hades::Entity::EntityId entity)
  {
    return ctx.componentManager.getComponent<hades::MeshRendererComponent>(entity).material;
  }

  /// Rotation about the vertical axis, which is all the game needs.
  inline void setYaw(hades::ScriptContext &ctx, hades::Entity::EntityId entity, float radians)
  {
    auto &rotation = ctx.componentManager.getComponent<hades::RotationComponent3D>(entity);
    rotation.qx = 0.0f;
    rotation.qy = std::sin(radians * 0.5f);
    rotation.qz = 0.0f;
    rotation.qw = std::cos(radians * 0.5f);
  }

  /// First entity in the same world as the calling script with this name.
  inline hades::Entity::EntityId findByName(hades::ScriptContext &ctx, const std::string &name)
  {
    const auto world = hades::world_for_entity(ctx.entityId, ctx.componentManager);
    for (hades::Entity::EntityId entity : ctx.entityManager.getAllEntities())
    {
      if (!ctx.componentManager.hasComponent<hades::NameComponent>(entity) ||
          ctx.componentManager.getComponent<hades::NameComponent>(entity).value != name)
      {
        continue;
      }
      if (hades::world_for_entity(entity, ctx.componentManager) == world)
      {
        return entity;
      }
    }
    return hades::Entity::INVALID;
  }

  /// Creates a coloured primitive beside the calling script in the hierarchy,
  /// so it renders with the same world and is cleaned up with it.
  inline hades::Entity::EntityId spawnPrimitive(
      hades::ScriptContext &ctx,
      const std::string &name,
      hades::PrimitiveType type,
      float r, float g, float b,
      float roughness = 0.5f)
  {
    auto &components = ctx.componentManager;
    const hades::Entity::EntityId entity = ctx.entityManager.createEntity();

    components.addComponent(entity, hades::NameComponent{name});
    components.addComponent(entity, hades::PositionComponent3D(0.0f, -50.0f, 0.0f));
    components.addComponent(entity, hades::RotationComponent3D{});
    components.addComponent(entity, hades::ScaleComponent3D{});
    components.addComponent(entity, hades::PrimitiveComponent{type});

    hades::MeshRendererComponent renderer;
    renderer.material.baseColorR = r;
    renderer.material.baseColorG = g;
    renderer.material.baseColorB = b;
    renderer.material.roughness = roughness;
    components.addComponent(entity, renderer);

    components.addComponent(entity, hades::TransformHierarchyComponent{});
    const auto world = hades::world_for_entity(ctx.entityId, components);
    if (world.has_value())
    {
      hades::reparent_entity(entity, *world, components);
    }
    return entity;
  }
}

#endif
