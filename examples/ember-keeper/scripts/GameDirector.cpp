#include <array>
#include <random>

#include "GameState.hpp"

// Runs the game. It owns the phases (title, playing, paused, game over), the
// embers, the shades, the scoring and the HUD, which is a screen-space UI
// Canvas on the same entity.
class GameDirector : public hades::HadesScript
{
public:
  void onStart(hades::ScriptContext &ctx) override
  {
    ember::shared() = ember::Shared{};

    for (auto &item : embers_)
    {
      item.entity = ember::spawnPrimitive(ctx, "Ember", hades::PrimitiveType::Sphere, 1.0f, 0.78f, 0.22f, 0.25f);
    }
    for (auto &item : shades_)
    {
      item.entity = ember::spawnPrimitive(ctx, "Shade", hades::PrimitiveType::Cube, 0.42f, 0.16f, 0.62f, 0.3f);
    }
    for (auto &item : sparks_)
    {
      item.entity = ember::spawnPrimitive(ctx, "Spark", hades::PrimitiveType::Cube, 1.0f, 0.8f, 0.3f, 0.3f);
    }

    showTitle(ctx);
  }

  void onKeyDown(hades::ScriptContext &ctx, int keyCode) override
  {
    auto &state = ember::shared();
    const bool confirm = keyCode == hades::HADES_KEY_RETURN || keyCode == hades::HADES_KEY_SPACE;

    if (keyCode == hades::HADES_KEY_ESCAPE)
    {
      if (state.phase == ember::Phase::Title)
      {
        hades::HadesAPI::requestQuit();
      }
      else
      {
        showTitle(ctx);
      }
    }
    else if (state.phase == ember::Phase::Title || state.phase == ember::Phase::GameOver)
    {
      if (confirm)
      {
        startGame(ctx);
      }
    }
    else if (keyCode == hades::HADES_KEY_P)
    {
      state.phase = state.phase == ember::Phase::Paused ? ember::Phase::Playing : ember::Phase::Paused;
      hades::UI::setVisible(ctx.entityId, "pausePanel", state.phase == ember::Phase::Paused);
      hades::Audio::playSfxr(hades::Audio::SfxrBlip, 1, 0.3f);
    }
  }

  hades::ScriptValue onMessage(
      hades::ScriptContext &ctx, const std::string &name, const hades::ScriptValue &value) override
  {
    if (name == "ui.clicked" && (value.asString() == "playButton" || value.asString() == "againButton"))
    {
      startGame(ctx);
      return hades::ScriptValue(true);
    }
    return hades::ScriptValue();
  }

  void onUpdate(hades::ScriptContext &ctx, float deltaTime) override
  {
    auto &state = ember::shared();
    const float dt = std::min(deltaTime, 0.05f);

    if (state.phase != ember::Phase::Paused)
    {
      time_ += dt;
      animateEmbers(ctx);
      updateSparks(ctx, dt);
      updateBanner(ctx, dt);
    }

    if (state.phase == ember::Phase::Playing)
    {
      state.hurtTimer = std::max(0.0f, state.hurtTimer - dt);
      collectEmbers(ctx);
      updateShades(ctx, dt);
      if (state.phase == ember::Phase::Playing && embersLeft_ == 0)
      {
        score_ += 50 * wave_;
        beginWave(ctx, wave_ + 1);
        hades::Audio::playSfxr(hades::Audio::SfxrPowerup, 5, 0.4f);
      }
      hades::UI::setValue(ctx.entityId, "dashBar", state.dashReady);
    }

    if (score_ != shownScore_)
    {
      shownScore_ = score_;
      hades::UI::setText(ctx.entityId, "scoreLabel", "SCORE " + std::to_string(score_));
    }

    hades::HadesAPI::observe("score", score_);
    hades::HadesAPI::observe("lives", lives_);
    hades::HadesAPI::observe("wave", wave_);
    hades::HadesAPI::observe("embersLeft", embersLeft_);
    hades::HadesAPI::observe("phase", static_cast<int>(state.phase));
  }

private:
  struct Ember
  {
    hades::Entity::EntityId entity = hades::Entity::INVALID;
    bool active = false;
    float x = 0.0f;
    float z = 0.0f;
    float phase = 0.0f;
  };

  struct Shade
  {
    hades::Entity::EntityId entity = hades::Entity::INVALID;
    bool active = false;
    float x = 0.0f;
    float z = 0.0f;
    float velX = 0.0f;
    float velZ = 0.0f;
    float rise = 0.0f;    // 0 while it forms, 1 once it can hurt the player
    float respawn = 0.0f; // seconds until a banished shade returns
  };

  struct Spark
  {
    hades::Entity::EntityId entity = hades::Entity::INVALID;
    float life = 0.0f;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float velX = 0.0f, velY = 0.0f, velZ = 0.0f;
  };

  static constexpr float kEmberRadius = 0.32f;
  static constexpr float kShadeRadius = 0.55f;
  static constexpr int kMaxLives = 3;

  float random(float low, float high)
  {
    return std::uniform_real_distribution<float>(low, high)(rng_);
  }

  // ---- Phases ------------------------------------------------------------

  void showTitle(hades::ScriptContext &ctx)
  {
    auto &state = ember::shared();
    state.phase = ember::Phase::Title;
    state.hurtTimer = 0.0f;
    state.resetPlayer = true;

    for (auto &shade : shades_)
    {
      hide(ctx, shade);
    }
    // A ring of embers turns behind the title card.
    embersLeft_ = 0;
    for (std::size_t i = 0; i < embers_.size(); ++i)
    {
      const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(embers_.size());
      embers_[i].active = true;
      embers_[i].x = std::cos(angle) * 9.0f;
      embers_[i].z = std::sin(angle) * 5.5f;
      embers_[i].phase = angle * 2.0f;
    }

    hades::UI::setVisible(ctx.entityId, "titlePanel", true);
    hades::UI::setVisible(ctx.entityId, "overPanel", false);
    hades::UI::setVisible(ctx.entityId, "pausePanel", false);
    hades::UI::setVisible(ctx.entityId, "banner", false);
    setHudVisible(ctx, false);
  }

  void startGame(hades::ScriptContext &ctx)
  {
    auto &state = ember::shared();
    state.phase = ember::Phase::Playing;
    state.hurtTimer = 0.0f;
    state.knockX = 0.0f;
    state.knockZ = 0.0f;
    state.resetPlayer = true;

    score_ = 0;
    shownScore_ = -1;
    lives_ = kMaxLives;
    banished_ = 0;
    for (auto &shade : shades_)
    {
      hide(ctx, shade);
    }

    hades::UI::setVisible(ctx.entityId, "titlePanel", false);
    hades::UI::setVisible(ctx.entityId, "overPanel", false);
    hades::UI::setVisible(ctx.entityId, "pausePanel", false);
    setHudVisible(ctx, true);
    showLives(ctx);

    beginWave(ctx, 1);
    hades::Audio::playSfxr(hades::Audio::SfxrBlip, 1, 0.35f);
  }

  void endGame(hades::ScriptContext &ctx)
  {
    auto &state = ember::shared();
    state.phase = ember::Phase::GameOver;
    best_ = std::max(best_, score_);

    hades::UI::setText(ctx.entityId, "overScore", "SCORE " + std::to_string(score_));
    hades::UI::setText(
        ctx.entityId, "overDetail",
        "WAVE " + std::to_string(wave_) + "    SHADES BANISHED " + std::to_string(banished_) +
            "    BEST " + std::to_string(best_));
    hades::UI::setText(ctx.entityId, "bestLabel", "BEST " + std::to_string(best_));
    hades::UI::setVisible(ctx.entityId, "overPanel", true);
    hades::UI::setVisible(ctx.entityId, "banner", false);
    hades::Audio::playSfxr(hades::Audio::SfxrExplosion, 2, 0.45f);
  }

  void beginWave(hades::ScriptContext &ctx, int wave)
  {
    const auto &state = ember::shared();
    wave_ = wave;

    const int emberCount = std::min(5 + wave, static_cast<int>(embers_.size()));
    embersLeft_ = emberCount;
    for (int i = 0; i < static_cast<int>(embers_.size()); ++i)
    {
      auto &item = embers_[static_cast<std::size_t>(i)];
      item.active = i < emberCount;
      if (!item.active)
      {
        ember::position(ctx, item.entity).y = -50.0f;
        continue;
      }
      // Keep new embers a few steps away from the player.
      do
      {
        item.x = random(-ember::kArenaHalfX + 1.0f, ember::kArenaHalfX - 1.0f);
        item.z = random(-ember::kArenaHalfZ + 1.0f, ember::kArenaHalfZ - 1.0f);
      } while (std::hypot(item.x - state.playerX, item.z - state.playerZ) < 3.0f);
      item.phase = random(0.0f, 6.28f);
    }

    const int shadeCount = std::min(1 + wave, static_cast<int>(shades_.size()));
    for (int i = 0; i < shadeCount; ++i)
    {
      auto &shade = shades_[static_cast<std::size_t>(i)];
      if (!shade.active)
      {
        placeShade(shade);
      }
    }
    shadeSpeed_ = std::min(2.4f + 0.3f * static_cast<float>(wave), 5.6f);

    hades::UI::setText(ctx.entityId, "waveLabel", "WAVE " + std::to_string(wave));
    hades::UI::setText(ctx.entityId, "banner", "WAVE " + std::to_string(wave));
    hades::UI::setVisible(ctx.entityId, "banner", true);
    bannerTime_ = 1.6f;
  }

  // ---- Embers ------------------------------------------------------------

  void animateEmbers(hades::ScriptContext &ctx)
  {
    for (auto &item : embers_)
    {
      if (!item.active)
      {
        continue;
      }
      auto &pos = ember::position(ctx, item.entity);
      pos.x = item.x;
      pos.y = 0.55f + 0.14f * std::sin(time_ * 3.0f + item.phase);
      pos.z = item.z;
      const float size = 0.6f + 0.06f * std::sin(time_ * 6.0f + item.phase);
      auto &scale = ember::scale(ctx, item.entity);
      scale.x = scale.y = scale.z = size;
    }
  }

  void collectEmbers(hades::ScriptContext &ctx)
  {
    const auto &state = ember::shared();
    for (auto &item : embers_)
    {
      if (!item.active ||
          std::hypot(item.x - state.playerX, item.z - state.playerZ) > ember::kPlayerRadius + kEmberRadius + 0.1f)
      {
        continue;
      }
      item.active = false;
      ember::position(ctx, item.entity).y = -50.0f;
      --embersLeft_;
      score_ += 10;
      burst(ctx, item.x, item.z, 6, 1.0f, 0.8f, 0.3f);
      hades::Audio::playSfxr(hades::Audio::SfxrCoin, 0, 0.35f);
    }
  }

  // ---- Shades ------------------------------------------------------------

  void placeShade(Shade &shade)
  {
    const auto &state = ember::shared();
    // Shades form along the walls, away from where the player stands.
    do
    {
      if (random(0.0f, 1.0f) < 0.6f)
      {
        shade.x = random(-ember::kArenaHalfX + 1.0f, ember::kArenaHalfX - 1.0f);
        shade.z = (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * (ember::kArenaHalfZ - 1.0f);
      }
      else
      {
        shade.x = (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * (ember::kArenaHalfX - 1.0f);
        shade.z = random(-ember::kArenaHalfZ + 1.0f, ember::kArenaHalfZ - 1.0f);
      }
    } while (std::hypot(shade.x - state.playerX, shade.z - state.playerZ) < 6.0f);
    shade.active = true;
    shade.velX = 0.0f;
    shade.velZ = 0.0f;
    shade.rise = 0.0f;
    shade.respawn = 0.0f;
  }

  void hide(hades::ScriptContext &ctx, Shade &shade)
  {
    shade.active = false;
    shade.respawn = 0.0f;
    ember::position(ctx, shade.entity).y = -50.0f;
  }

  void updateShades(hades::ScriptContext &ctx, float dt)
  {
    auto &state = ember::shared();

    for (std::size_t i = 0; i < shades_.size(); ++i)
    {
      auto &shade = shades_[i];
      if (!shade.active)
      {
        if (shade.respawn > 0.0f)
        {
          shade.respawn -= dt;
          if (shade.respawn <= 0.0f)
          {
            placeShade(shade);
          }
        }
        continue;
      }

      shade.rise = std::min(1.0f, shade.rise + dt / 0.9f);
      if (shade.rise >= 1.0f)
      {
        // Steer towards the player with some inertia, so a sharp turn shakes
        // a shade off for a moment.
        float toX = state.playerX - shade.x;
        float toZ = state.playerZ - shade.z;
        const float distance = std::max(0.001f, std::hypot(toX, toZ));
        toX /= distance;
        toZ /= distance;
        const float steer = std::min(1.0f, 2.2f * dt);
        shade.velX += (toX * shadeSpeed_ - shade.velX) * steer;
        shade.velZ += (toZ * shadeSpeed_ - shade.velZ) * steer;

        // Keep shades from stacking on top of each other.
        for (std::size_t j = 0; j < shades_.size(); ++j)
        {
          const auto &other = shades_[j];
          if (j == i || !other.active)
          {
            continue;
          }
          const float awayX = shade.x - other.x;
          const float awayZ = shade.z - other.z;
          const float gap = std::hypot(awayX, awayZ);
          if (gap > 0.001f && gap < 1.4f)
          {
            const float push = (1.4f - gap) * 4.0f * dt;
            shade.x += awayX / gap * push;
            shade.z += awayZ / gap * push;
          }
        }

        shade.x += shade.velX * dt;
        shade.z += shade.velZ * dt;
        shade.x = std::clamp(shade.x, -ember::kArenaHalfX + 0.6f, ember::kArenaHalfX - 0.6f);
        shade.z = std::clamp(shade.z, -ember::kArenaHalfZ + 0.6f, ember::kArenaHalfZ - 0.6f);

        const float reach = ember::kPlayerRadius + kShadeRadius;
        if (std::hypot(state.playerX - shade.x, state.playerZ - shade.z) < reach)
        {
          if (state.dashing)
          {
            banish(ctx, shade);
            continue;
          }
          if (state.hurtTimer <= 0.0f)
          {
            hurtPlayer(ctx, shade);
            if (state.phase != ember::Phase::Playing)
            {
              return;
            }
          }
        }
      }

      auto &pos = ember::position(ctx, shade.entity);
      pos.x = shade.x;
      pos.y = 0.55f * shade.rise + 0.06f * std::sin(time_ * 5.0f + static_cast<float>(i));
      pos.z = shade.z;
      auto &scale = ember::scale(ctx, shade.entity);
      scale.x = scale.y = scale.z = 0.2f + 0.8f * shade.rise;
      ember::setYaw(ctx, shade.entity, time_ * 1.5f + static_cast<float>(i));
    }
  }

  void banish(hades::ScriptContext &ctx, Shade &shade)
  {
    burst(ctx, shade.x, shade.z, 10, 0.7f, 0.35f, 1.0f);
    hide(ctx, shade);
    shade.respawn = 3.0f;
    ++banished_;
    score_ += 25;
    ember::shared().shake = std::max(ember::shared().shake, 0.5f);
    hades::Audio::playSfxr(hades::Audio::SfxrExplosion, 7, 0.35f);
  }

  void hurtPlayer(hades::ScriptContext &ctx, const Shade &shade)
  {
    auto &state = ember::shared();
    --lives_;
    showLives(ctx);
    state.hurtTimer = 1.6f;
    state.shake = 1.0f;

    const float awayX = state.playerX - shade.x;
    const float awayZ = state.playerZ - shade.z;
    const float distance = std::max(0.001f, std::hypot(awayX, awayZ));
    state.knockX = awayX / distance * 14.0f;
    state.knockZ = awayZ / distance * 14.0f;

    burst(ctx, state.playerX, state.playerZ, 8, 1.0f, 0.3f, 0.2f);
    hades::Audio::playSfxr(hades::Audio::SfxrHurt, 4, 0.45f);
    if (lives_ <= 0)
    {
      endGame(ctx);
    }
  }

  // ---- Sparks ------------------------------------------------------------

  void burst(hades::ScriptContext &ctx, float x, float z, int count, float r, float g, float b)
  {
    for (int i = 0; i < count; ++i)
    {
      auto &spark = sparks_[nextSpark_];
      nextSpark_ = (nextSpark_ + 1) % sparks_.size();
      const float angle = random(0.0f, 6.28f);
      const float speed = random(2.0f, 5.5f);
      spark.life = 0.55f;
      spark.x = x;
      spark.y = 0.6f;
      spark.z = z;
      spark.velX = std::cos(angle) * speed;
      spark.velY = random(2.5f, 5.0f);
      spark.velZ = std::sin(angle) * speed;
      auto &material = ember::material(ctx, spark.entity);
      material.baseColorR = r;
      material.baseColorG = g;
      material.baseColorB = b;
    }
  }

  void updateSparks(hades::ScriptContext &ctx, float dt)
  {
    for (auto &spark : sparks_)
    {
      if (spark.life <= 0.0f)
      {
        continue;
      }
      spark.life -= dt;
      auto &pos = ember::position(ctx, spark.entity);
      if (spark.life <= 0.0f)
      {
        pos.y = -50.0f;
        continue;
      }
      spark.velY -= 12.0f * dt;
      spark.x += spark.velX * dt;
      spark.y = std::max(0.08f, spark.y + spark.velY * dt);
      spark.z += spark.velZ * dt;
      pos.x = spark.x;
      pos.y = spark.y;
      pos.z = spark.z;
      const float size = 0.22f * spark.life / 0.55f;
      auto &scale = ember::scale(ctx, spark.entity);
      scale.x = scale.y = scale.z = size;
      ember::setYaw(ctx, spark.entity, spark.life * 12.0f);
    }
  }

  // ---- HUD ---------------------------------------------------------------

  void setHudVisible(hades::ScriptContext &ctx, bool visible)
  {
    for (const char *id : {"scoreLabel", "waveLabel", "bestLabel", "dashLabel", "dashBar", "life1", "life2", "life3"})
    {
      hades::UI::setVisible(ctx.entityId, id, visible);
    }
  }

  void showLives(hades::ScriptContext &ctx)
  {
    for (int i = 0; i < kMaxLives; ++i)
    {
      const float alpha = i < lives_ ? 1.0f : 0.18f;
      hades::UI::setColor(ctx.entityId, "life" + std::to_string(i + 1), 1.0f, 0.66f, 0.2f, alpha);
    }
  }

  void updateBanner(hades::ScriptContext &ctx, float dt)
  {
    if (bannerTime_ <= 0.0f)
    {
      return;
    }
    bannerTime_ -= dt;
    if (bannerTime_ <= 0.0f)
    {
      hades::UI::setVisible(ctx.entityId, "banner", false);
      return;
    }
    hades::UI::setColor(ctx.entityId, "banner", 1.0f, 0.66f, 0.2f, std::min(1.0f, bannerTime_ / 0.6f));
  }

  std::array<Ember, 16> embers_;
  std::array<Shade, 12> shades_;
  std::array<Spark, 32> sparks_;
  std::size_t nextSpark_ = 0;
  std::minstd_rand rng_{20261210u};

  float time_ = 0.0f;
  float bannerTime_ = 0.0f;
  float shadeSpeed_ = 2.7f;
  int score_ = 0;
  int shownScore_ = -1;
  int best_ = 0;
  int lives_ = kMaxLives;
  int wave_ = 1;
  int banished_ = 0;
  int embersLeft_ = 0;
};

HADES_REGISTER_SCRIPT(GameDirector)
