#include "Racing.hpp"

// The human racer. The keys give the same nine thrust directions the rival
// chooses from, and the movement runs through the same stepRacer().
class PlayerRacer : public hades::HadesScript
{
public:
  void onKeyDown(hades::ScriptContext &ctx, int keyCode) override
  {
    (void)ctx;
    setKey(keyCode, true);
  }

  void onKeyUp(hades::ScriptContext &ctx, int keyCode) override
  {
    (void)ctx;
    setKey(keyCode, false);
  }

  void onUpdate(hades::ScriptContext &ctx, float deltaTime) override
  {
    const float inputX = (right_ ? 1.0f : 0.0f) - (left_ ? 1.0f : 0.0f);
    const float inputZ = (up_ ? 1.0f : 0.0f) - (down_ ? 1.0f : 0.0f);
    duel::stepRacer(duel::position(ctx, ctx.entityId), motion_, inputX, inputZ, std::min(deltaTime, 0.05f));
  }

private:
  void setKey(int keyCode, bool down)
  {
    if (keyCode == hades::HADES_KEY_LEFT || keyCode == hades::HADES_KEY_A) left_ = down;
    if (keyCode == hades::HADES_KEY_RIGHT || keyCode == hades::HADES_KEY_D) right_ = down;
    if (keyCode == hades::HADES_KEY_UP || keyCode == hades::HADES_KEY_W) up_ = down;
    if (keyCode == hades::HADES_KEY_DOWN || keyCode == hades::HADES_KEY_S) down_ = down;
  }

  duel::Motion motion_;
  bool left_ = false;
  bool right_ = false;
  bool up_ = false;
  bool down_ = false;
};

HADES_REGISTER_SCRIPT(PlayerRacer)
