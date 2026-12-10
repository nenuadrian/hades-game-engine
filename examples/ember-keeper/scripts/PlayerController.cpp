#include "GameState.hpp"

// Moves the player sphere from keyboard input, runs the dash and keeps the
// glow light above the player. The director reads the result from the
// shared state.
class PlayerController : public hades::HadesScript
{
public:
  float speed = 7.5f;
  float dashSpeed = 24.0f;
  float dashDuration = 0.16f;
  float dashCooldown = 1.1f;

  void onStart(hades::ScriptContext &ctx) override
  {
    glow_ = ember::findByName(ctx, "Player Glow");
    centre(ctx);
  }

  void onKeyDown(hades::ScriptContext &ctx, int keyCode) override
  {
    (void)ctx;
    setKey(keyCode, true);
    // Space also starts a game from the title card, and that press is not a dash.
    if (keyCode == hades::HADES_KEY_SPACE && ember::shared().phase == ember::Phase::Playing)
    {
      dashRequested_ = true;
    }
  }

  void onKeyUp(hades::ScriptContext &ctx, int keyCode) override
  {
    (void)ctx;
    setKey(keyCode, false);
  }

  void onUpdate(hades::ScriptContext &ctx, float deltaTime) override
  {
    auto &state = ember::shared();
    const float dt = std::min(deltaTime, 0.05f);

    if (state.resetPlayer)
    {
      state.resetPlayer = false;
      centre(ctx);
    }

    if (state.phase != ember::Phase::Playing)
    {
      dashRequested_ = false;
      return;
    }

    float moveX = (right_ ? 1.0f : 0.0f) - (left_ ? 1.0f : 0.0f);
    float moveZ = (up_ ? 1.0f : 0.0f) - (down_ ? 1.0f : 0.0f);
    const float length = std::sqrt(moveX * moveX + moveZ * moveZ);
    if (length > 0.0f)
    {
      moveX /= length;
      moveZ /= length;
      facingX_ = moveX;
      facingZ_ = moveZ;
    }

    cooldown_ = std::max(0.0f, cooldown_ - dt);
    if (dashRequested_ && cooldown_ <= 0.0f && dashTime_ <= 0.0f)
    {
      dashTime_ = dashDuration;
      cooldown_ = dashCooldown;
      dashX_ = facingX_;
      dashZ_ = facingZ_;
      hades::Audio::playSfxr(hades::Audio::SfxrJump, 3, 0.35f);
    }
    dashRequested_ = false;

    auto &pos = ember::position(ctx, ctx.entityId);
    if (dashTime_ > 0.0f)
    {
      dashTime_ -= dt;
      pos.x += dashX_ * dashSpeed * dt;
      pos.z += dashZ_ * dashSpeed * dt;
    }
    else
    {
      pos.x += moveX * speed * dt;
      pos.z += moveZ * speed * dt;
    }

    // Knockback from a hit fades out over a fraction of a second.
    pos.x += state.knockX * dt;
    pos.z += state.knockZ * dt;
    const float decay = std::exp(-8.0f * dt);
    state.knockX *= decay;
    state.knockZ *= decay;

    const float limitX = ember::kArenaHalfX - ember::kPlayerRadius;
    const float limitZ = ember::kArenaHalfZ - ember::kPlayerRadius;
    pos.x = std::clamp(pos.x, -limitX, limitX);
    pos.z = std::clamp(pos.z, -limitZ, limitZ);

    state.playerX = pos.x;
    state.playerZ = pos.z;
    state.dashing = dashTime_ > 0.0f;
    state.dashReady = 1.0f - cooldown_ / dashCooldown;

    // The sphere stretches along the dash and blinks while it is invulnerable.
    time_ += dt;
    auto &size = ember::scale(ctx, ctx.entityId);
    const float stretch = state.dashing ? 1.45f : 1.0f;
    size.x = 1.0f + (stretch - 1.0f) * std::abs(dashX_);
    size.z = 1.0f + (stretch - 1.0f) * std::abs(dashZ_);
    size.y = state.dashing ? 0.8f : 1.0f;
    const bool hidden = state.hurtTimer > 0.0f && std::fmod(time_, 0.16f) < 0.08f;
    pos.y = hidden ? -50.0f : 0.5f;

    moveGlow(ctx, pos.x, pos.z);
  }

private:
  void setKey(int keyCode, bool down)
  {
    if (keyCode == hades::HADES_KEY_LEFT || keyCode == hades::HADES_KEY_A) left_ = down;
    if (keyCode == hades::HADES_KEY_RIGHT || keyCode == hades::HADES_KEY_D) right_ = down;
    if (keyCode == hades::HADES_KEY_UP || keyCode == hades::HADES_KEY_W) up_ = down;
    if (keyCode == hades::HADES_KEY_DOWN || keyCode == hades::HADES_KEY_S) down_ = down;
  }

  void centre(hades::ScriptContext &ctx)
  {
    auto &pos = ember::position(ctx, ctx.entityId);
    pos.x = 0.0f;
    pos.y = 0.5f;
    pos.z = 0.0f;
    auto &size = ember::scale(ctx, ctx.entityId);
    size.x = size.y = size.z = 1.0f;
    dashTime_ = 0.0f;
    cooldown_ = 0.0f;
    facingX_ = 0.0f;
    facingZ_ = 1.0f;

    auto &state = ember::shared();
    state.playerX = 0.0f;
    state.playerZ = 0.0f;
    state.dashing = false;
    state.dashReady = 1.0f;
    moveGlow(ctx, 0.0f, 0.0f);
  }

  void moveGlow(hades::ScriptContext &ctx, float x, float z)
  {
    if (glow_ == hades::Entity::INVALID)
    {
      return;
    }
    auto &glow = ember::position(ctx, glow_);
    glow.x = x;
    glow.z = z;
  }

  hades::Entity::EntityId glow_ = hades::Entity::INVALID;
  bool left_ = false;
  bool right_ = false;
  bool up_ = false;
  bool down_ = false;
  bool dashRequested_ = false;
  float facingX_ = 0.0f;
  float facingZ_ = 1.0f;
  float dashX_ = 0.0f;
  float dashZ_ = 1.0f;
  float dashTime_ = 0.0f;
  float cooldown_ = 0.0f;
  float time_ = 0.0f;
};

HADES_REGISTER_SCRIPT(PlayerController)
