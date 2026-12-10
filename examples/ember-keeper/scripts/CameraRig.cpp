#include "GameState.hpp"

// Eases the camera a little way towards the player and shakes it when the
// director asks for it. The authored position is the resting point.
class CameraRig : public hades::HadesScript
{
public:
  float follow = 0.22f;   // fraction of the player offset the camera takes on
  float smoothing = 4.0f; // higher values catch up faster

  void onStart(hades::ScriptContext &ctx) override
  {
    const auto &pos = ember::position(ctx, ctx.entityId);
    restX_ = pos.x;
    restY_ = pos.y;
    restZ_ = pos.z;
    offsetX_ = 0.0f;
    offsetZ_ = 0.0f;
  }

  void onUpdate(hades::ScriptContext &ctx, float deltaTime) override
  {
    auto &state = ember::shared();
    const float dt = std::min(deltaTime, 0.05f);
    time_ += dt;

    const float blend = 1.0f - std::exp(-smoothing * dt);
    offsetX_ += (state.playerX * follow - offsetX_) * blend;
    offsetZ_ += (state.playerZ * follow - offsetZ_) * blend;

    state.shake = std::max(0.0f, state.shake - 1.8f * dt);
    const float shakeX = std::sin(time_ * 61.0f) * state.shake * 0.35f;
    const float shakeY = std::sin(time_ * 47.0f + 1.3f) * state.shake * 0.25f;

    auto &pos = ember::position(ctx, ctx.entityId);
    pos.x = restX_ + offsetX_ + shakeX;
    pos.y = restY_ + shakeY;
    pos.z = restZ_ + offsetZ_;
  }

private:
  float restX_ = 0.0f;
  float restY_ = 0.0f;
  float restZ_ = 0.0f;
  float offsetX_ = 0.0f;
  float offsetZ_ = 0.0f;
  float time_ = 0.0f;
};

HADES_REGISTER_SCRIPT(CameraRig)
