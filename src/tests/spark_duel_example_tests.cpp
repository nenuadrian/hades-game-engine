#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

#include "../engine/components/name_component.hpp"
#include "../engine/components/position_component_3d.hpp"
#include "../engine/core/ecs/component_manager.hpp"
#include "../engine/core/ecs/entity_manager.hpp"
#include "../engine/core/ecs/scene_serializer.hpp"
#include "../engine/runtime/hades_keycodes.hpp"
#include "../engine/runtime/script_runtime.hpp"
#include "../engine/training/hades_script_env.hpp"
#include "../engine/ui/script_ui.hpp"

// Drives the Spark Duel example the way the runtime and the trainer do, which
// covers script compilation, a NeuralScript under training and the shipped
// policies under inference. Windows scripts cannot link against the host yet,
// so the tests are skipped there.

namespace hades
{
  namespace
  {
    const std::filesystem::path kProject = std::filesystem::path(HADES_EXAMPLES_DIR) / "spark-duel";

    Entity::EntityId find_named(EntityManager &entities, ComponentManager &components, const std::string &name)
    {
      for (Entity::EntityId entity : entities.getAllEntities())
      {
        if (components.hasComponent<NameComponent>(entity) &&
            components.getComponent<NameComponent>(entity).value == name)
        {
          return entity;
        }
      }
      return Entity::INVALID;
    }
  }

  TEST(SparkDuelExampleTest, TrainingWorldStepsAndRewardsTheRival)
  {
#if defined(_WIN32)
    GTEST_SKIP() << "Scripts that call into the engine do not link on Windows yet.";
#else
    HadesScriptEnv::Config config;
    config.workspacePath = kProject;
    config.worldName = "Training";
    config.subjects.push_back(TrainingSubject{"Rival", "Rival"});
    config.maxStepsPerEpisode = 200;

    HadesScriptEnv env(config);
#if !defined(__APPLE__)
    if (!env.is_ready())
    {
      GTEST_SKIP() << "Script library did not load on this platform: " << env.last_error();
    }
#endif
    ASSERT_TRUE(env.is_ready()) << env.last_error();
    EXPECT_EQ(hne::flat_size(env.observation_space()), 6);
    EXPECT_EQ(std::get<hne::DiscreteSpace>(env.action_space()).n, 9);

    hne::Tensor observation = env.reset();
    ASSERT_EQ(observation.data.size(), 6u);

    // Thrusting straight at the spark closes the gap, which the shaping
    // reward pays for, and reaches the spark within the episode.
    float total = 0.0f;
    bool truncated = false;
    for (int step = 0; step < 200 && !truncated; ++step)
    {
      const int moveX = observation.data[0] > 0.02f ? 2 : (observation.data[0] < -0.02f ? 0 : 1);
      const int moveZ = observation.data[1] > 0.02f ? 2 : (observation.data[1] < -0.02f ? 0 : 1);
      const hne::StepResult result = env.step(hne::Action::discrete(moveZ * 3 + moveX));
      ASSERT_TRUE(std::isfinite(result.reward));
      EXPECT_FALSE(result.terminated);
      total += result.reward;
      truncated = result.truncated;
      observation = result.observation;
    }
    EXPECT_TRUE(truncated);
    EXPECT_GT(total, 1.0f);
#endif
  }

#if defined(HADES_HAS_HNE_INFERENCE)
  TEST(SparkDuelExampleTest, VeteranPolicyWinsAnUncontestedMatch)
  {
#if defined(_WIN32)
    GTEST_SKIP() << "Scripts that call into the engine do not link on Windows yet.";
#else
    EntityManager entities;
    ComponentManager components(&entities);
    std::string error;
    const auto world = load_world_from_file(
        kProject / ".hades" / "worlds" / "Arena.json", entities, components, &error);
    ASSERT_TRUE(world.has_value()) << error;

    register_script_ui_components(&components);
    ScriptRuntime scripts;
    const bool started = scripts.start(components, entities, kProject, world, &error);
#if !defined(__APPLE__)
    if (!started)
    {
      register_script_ui_components(nullptr);
      GTEST_SKIP() << "Script library did not load on this platform: " << error;
    }
#endif
    ASSERT_TRUE(started) << error;

    const Entity::EntityId spark = find_named(entities, components, "Spark");
    const Entity::EntityId rookie = find_named(entities, components, "Rival Rookie");
    ASSERT_NE(spark, Entity::INVALID);
    ASSERT_NE(rookie, Entity::INVALID);
    EXPECT_TRUE(UI::widgetExists(spark, "veteranButton"));

    // Pick the veteran, then leave the player idle for up to a minute.
    scripts.on_key_down(HADES_KEY_2);
    constexpr float dt = 1.0f / 60.0f;
    int rivalScore = 0;
    int phase = 0;
    for (int frame = 0; frame < 60 * 60 && phase != 4; ++frame)
    {
      scripts.update(dt, components, entities);
      ASSERT_FALSE(scripts.faulted()) << scripts.last_error();
      const auto observed = nlohmann::json::parse(scripts.collect_observations());
      rivalScore = observed.value("rivalScore", 0);
      phase = observed.value("phase", 0);
    }

    EXPECT_EQ(phase, 4) << "the match should have finished";
    EXPECT_EQ(rivalScore, 10);
    EXPECT_EQ(UI::getText(spark, "resultTitle"), "THE RIVAL WINS");
    // The rookie was not picked, so the match keeps it below the arena.
    EXPECT_LT(components.getComponent<PositionComponent3D>(rookie).y, -25.0f);

    scripts.stop();
    register_script_ui_components(nullptr);
#endif
  }
#endif
}
