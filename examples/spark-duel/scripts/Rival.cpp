#include "Racing.hpp"
#include "engine/hades_neural.hpp"

// The rival racer, which is a NeuralScript. In the Training world a PPO
// trainer drives it through these hooks and rewards it for reaching the
// spark. In the Arena world the attachment names an exported policy in its
// Model Path, and the runtime then feeds readObservation() to the policy and
// passes the chosen action to applyAction() once per frame.
class Rival : public hades::NeuralScript
{
public:
  // Six numbers in [-1, 1]: where the spark is relative to the racer, how
  // fast the racer moves, and where it is in the arena (to see walls coming).
  hades::SpaceSpec observationSpace() const override
  {
    hades::BoxSpace box;
    box.shape = {6};
    box.low.assign(6, -1.0f);
    box.high.assign(6, 1.0f);
    return box;
  }

  // Nine thrust directions, which is what a keyboard gives the human racer:
  // each axis is pushed backwards, left alone or pushed forwards.
  hades::SpaceSpec actionSpace() const override
  {
    hades::DiscreteSpace directions;
    directions.n = 9;
    return directions;
  }

  void onReset(hades::ScriptContext &ctx) override
  {
    // Training episodes start from a random spot, at rest.
    auto &pos = duel::position(ctx, ctx.entityId);
    pos.x = randomIn(-duel::kArenaHalfX + 1.0f, duel::kArenaHalfX - 1.0f);
    pos.z = randomIn(-duel::kArenaHalfZ + 1.0f, duel::kArenaHalfZ - 1.0f);
    motion_ = duel::Motion{};
    caught_ = false;
    hasLastDistance_ = false;
  }

  void readObservation(hades::ScriptContext &ctx, hades::Tensor &out) override
  {
    const auto &pos = duel::position(ctx, ctx.entityId);
    float sparkX = pos.x;
    float sparkZ = pos.z;
    if (findSpark(ctx))
    {
      const auto &spark = duel::position(ctx, spark_);
      sparkX = spark.x;
      sparkZ = spark.z;
    }

    hades::write_obs(out, 0, hades::normalize(sparkX - pos.x, -2.0f * duel::kArenaHalfX, 2.0f * duel::kArenaHalfX));
    hades::write_obs(out, 1, hades::normalize(sparkZ - pos.z, -2.0f * duel::kArenaHalfZ, 2.0f * duel::kArenaHalfZ));
    hades::write_obs(out, 2, hades::normalize(motion_.velX, -duel::kTopSpeed, duel::kTopSpeed));
    hades::write_obs(out, 3, hades::normalize(motion_.velZ, -duel::kTopSpeed, duel::kTopSpeed));
    hades::write_obs(out, 4, hades::normalize(pos.x, -duel::kArenaHalfX, duel::kArenaHalfX));
    hades::write_obs(out, 5, hades::normalize(pos.z, -duel::kArenaHalfZ, duel::kArenaHalfZ));
  }

  void applyAction(hades::ScriptContext &ctx, const hades::Action &action, float deltaTime) override
  {
    auto &pos = duel::position(ctx, ctx.entityId);
    if (duel::benched(pos))
    {
      return; // the match parked this rival, so it sits the round out
    }

    const int choice = action.is_discrete() ? std::clamp(action.as_discrete(), 0, 8) : 4;
    const float inputX = static_cast<float>(choice % 3 - 1);
    const float inputZ = static_cast<float>(choice / 3 - 1);
    duel::stepRacer(pos, motion_, inputX, inputZ, std::min(deltaTime, 0.05f));

    // The Match script respawns the spark later in this tick, so the touch
    // is noted here, while the spark is still where the racer reached it.
    caught_ = findSpark(ctx) && duel::distance(pos, duel::position(ctx, spark_)) < duel::kCatchDistance;
  }

  float computeReward(hades::ScriptContext &ctx, float /*deltaTime*/) override
  {
    if (!findSpark(ctx))
    {
      return 0.0f;
    }
    const float now = duel::distance(duel::position(ctx, ctx.entityId), duel::position(ctx, spark_));

    // One point per spark, a little for each step of progress towards it and
    // a small cost per tick, so that a quick line beats a slow one.
    float reward = -0.002f;
    if (caught_)
    {
      reward += 1.0f;
    }
    else if (hasLastDistance_)
    {
      reward += 0.05f * (lastDistance_ - now);
    }
    lastDistance_ = now;
    hasLastDistance_ = true;
    caught_ = false;
    return reward;
  }

private:
  bool findSpark(hades::ScriptContext &ctx)
  {
    if (spark_ == hades::Entity::INVALID)
    {
      spark_ = duel::findByName(ctx, "Spark");
    }
    return spark_ != hades::Entity::INVALID;
  }

  float randomIn(float low, float high)
  {
    // Small xorshift generator seeded from the address of this instance and a
    // counter, which gives each training environment its own sequence.
    if (seed_ == 0)
    {
      static unsigned counter = 0;
      seed_ = static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(this) >> 4) ^ (++counter * 2654435761u);
      seed_ |= 1u;
    }
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return low + (high - low) * static_cast<float>(seed_ & 0xFFFFFFu) / static_cast<float>(0x1000000u);
  }

  duel::Motion motion_;
  hades::Entity::EntityId spark_ = hades::Entity::INVALID;
  bool caught_ = false;
  bool hasLastDistance_ = false;
  float lastDistance_ = 0.0f;
  unsigned seed_ = 0;
};

HADES_REGISTER_SCRIPT(Rival)
