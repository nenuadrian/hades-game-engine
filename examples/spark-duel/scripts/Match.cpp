#include <random>
#include <vector>

#include "Racing.hpp"

// Sits on the Spark entity and referees. It moves the spark when a racer
// touches it, keeps the score, drives the HUD on the same entity and picks
// which rival races.
//
// In a world that has a Player it runs a full match with a title card. In a
// world that has rivals alone, which is the Training world, it does the one
// thing a learning rival needs and respawns the spark on each touch.
class Match : public hades::HadesScript
{
public:
  static constexpr int kTargetScore = 10;

  void onStart(hades::ScriptContext &ctx) override
  {
    rng_.seed(std::random_device{}());
    racers_.clear();
    player_ = -1;

    const auto world = hades::world_for_entity(ctx.entityId, ctx.componentManager);
    for (hades::Entity::EntityId entity : ctx.entityManager.getAllEntities())
    {
      const std::string name = duel::nameOf(ctx, entity);
      const bool isPlayer = name == "Player";
      if ((!isPlayer && name.rfind("Rival", 0) != 0) ||
          hades::world_for_entity(entity, ctx.componentManager) != world)
      {
        continue;
      }
      const auto &pos = duel::position(ctx, entity);
      if (isPlayer)
      {
        player_ = static_cast<int>(racers_.size());
      }
      racers_.push_back(Racer{entity, name, pos.x, pos.y, pos.z, true, 0});
    }

    if (player_ < 0)
    {
      phase_ = Phase::Practice;
      placeSpark(ctx);
      return;
    }
    showTitle(ctx);
  }

  void onKeyDown(hades::ScriptContext &ctx, int keyCode) override
  {
    if (phase_ == Phase::Practice)
    {
      return;
    }
    if (keyCode == hades::HADES_KEY_ESCAPE)
    {
      if (phase_ == Phase::Title)
      {
        hades::HadesAPI::requestQuit();
      }
      else
      {
        showTitle(ctx);
      }
    }
    else if (phase_ == Phase::Title && keyCode == hades::HADES_KEY_1)
    {
      startMatch(ctx, "Rival Rookie");
    }
    else if (phase_ == Phase::Title && (keyCode == hades::HADES_KEY_2 || keyCode == hades::HADES_KEY_RETURN))
    {
      startMatch(ctx, "Rival Veteran");
    }
    else if (phase_ == Phase::Finished && keyCode == hades::HADES_KEY_RETURN)
    {
      startMatch(ctx, rivalName_);
    }
  }

  hades::ScriptValue onMessage(
      hades::ScriptContext &ctx, const std::string &name, const hades::ScriptValue &value) override
  {
    if (name != "ui.clicked")
    {
      return hades::ScriptValue();
    }
    const std::string id = value.asString();
    if (id == "rookieButton")
    {
      startMatch(ctx, "Rival Rookie");
    }
    else if (id == "veteranButton")
    {
      startMatch(ctx, "Rival Veteran");
    }
    else if (id == "rematchButton")
    {
      startMatch(ctx, rivalName_);
    }
    else if (id == "menuButton")
    {
      showTitle(ctx);
    }
    else
    {
      return hades::ScriptValue();
    }
    return hades::ScriptValue(true);
  }

  void onUpdate(hades::ScriptContext &ctx, float deltaTime) override
  {
    const float dt = std::min(deltaTime, 0.05f);
    time_ += dt;

    // The spark bobs and pulses wherever it currently is.
    auto &spark = duel::position(ctx, ctx.entityId);
    spark.y = 0.6f + 0.12f * std::sin(time_ * 4.0f);

    if (phase_ == Phase::Practice || phase_ == Phase::Playing)
    {
      checkCatches(ctx);
    }
    if (phase_ == Phase::Countdown)
    {
      holdAtStart(ctx);
      countdown_ -= dt;
      const int shown = static_cast<int>(std::ceil(countdown_));
      if (countdown_ <= 0.0f)
      {
        phase_ = Phase::Playing;
        showBanner(ctx, "GO", 0.7f);
        hades::Audio::playSfxr(hades::Audio::SfxrPowerup, 2, 0.35f);
      }
      else if (shown != shownCount_)
      {
        shownCount_ = shown;
        showBanner(ctx, std::to_string(shown), 1.0f);
        hades::Audio::playSfxr(hades::Audio::SfxrBlip, 1, 0.3f);
      }
    }
    else if (phase_ == Phase::Title || phase_ == Phase::Finished)
    {
      holdAtStart(ctx);
    }

    if (bannerTime_ > 0.0f)
    {
      bannerTime_ -= dt;
      if (bannerTime_ <= 0.0f)
      {
        hades::UI::setVisible(ctx.entityId, "banner", false);
      }
    }

    if (player_ >= 0)
    {
      hades::HadesAPI::observe("phase", static_cast<int>(phase_));
      hades::HadesAPI::observe("playerScore", racers_[static_cast<std::size_t>(player_)].score);
      hades::HadesAPI::observe("rivalScore", rivalScore());
    }
  }

private:
  enum class Phase
  {
    Practice,
    Title,
    Countdown,
    Playing,
    Finished,
  };

  struct Racer
  {
    hades::Entity::EntityId entity = hades::Entity::INVALID;
    std::string name;
    float startX = 0.0f;
    float startY = 0.0f;
    float startZ = 0.0f;
    bool racing = true;
    int score = 0;
  };

  float random(float low, float high)
  {
    return std::uniform_real_distribution<float>(low, high)(rng_);
  }

  int rivalScore() const
  {
    for (const auto &racer : racers_)
    {
      if (racer.racing && racer.name == rivalName_)
      {
        return racer.score;
      }
    }
    return 0;
  }

  // ---- Spark -------------------------------------------------------------

  void placeSpark(hades::ScriptContext &ctx)
  {
    auto &spark = duel::position(ctx, ctx.entityId);
    for (int attempt = 0; attempt < 32; ++attempt)
    {
      spark.x = random(-duel::kArenaHalfX + 1.5f, duel::kArenaHalfX - 1.5f);
      spark.z = random(-duel::kArenaHalfZ + 1.5f, duel::kArenaHalfZ - 1.5f);
      bool clear = true;
      for (const auto &racer : racers_)
      {
        clear = clear && (!racer.racing || duel::distance(spark, duel::position(ctx, racer.entity)) > 4.0f);
      }
      if (clear)
      {
        break;
      }
    }
  }

  void checkCatches(hades::ScriptContext &ctx)
  {
    const auto &spark = duel::position(ctx, ctx.entityId);
    int winner = -1;
    float best = duel::kCatchDistance;
    for (std::size_t i = 0; i < racers_.size(); ++i)
    {
      if (!racers_[i].racing)
      {
        continue;
      }
      const float gap = duel::distance(spark, duel::position(ctx, racers_[i].entity));
      if (gap < best)
      {
        best = gap;
        winner = static_cast<int>(i);
      }
    }
    if (winner < 0)
    {
      return;
    }

    placeSpark(ctx);
    if (phase_ != Phase::Playing)
    {
      return;
    }

    auto &racer = racers_[static_cast<std::size_t>(winner)];
    ++racer.score;
    showScores(ctx);
    const bool playerScored = winner == player_;
    hades::Audio::playSfxr(playerScored ? hades::Audio::SfxrCoin : hades::Audio::SfxrHurt, 0, 0.35f);
    if (racer.score >= kTargetScore)
    {
      finish(ctx, playerScored);
    }
  }

  // ---- Phases ------------------------------------------------------------

  void holdAtStart(hades::ScriptContext &ctx)
  {
    for (const auto &racer : racers_)
    {
      auto &pos = duel::position(ctx, racer.entity);
      pos.x = racer.startX;
      pos.y = racer.racing ? racer.startY : duel::kBenchHeight;
      pos.z = racer.startZ;
    }
  }

  void showTitle(hades::ScriptContext &ctx)
  {
    phase_ = Phase::Title;
    for (auto &racer : racers_)
    {
      racer.racing = true;
      racer.score = 0;
    }
    auto &spark = duel::position(ctx, ctx.entityId);
    spark.x = 0.0f;
    spark.z = 0.0f;

    hades::UI::setVisible(ctx.entityId, "titlePanel", true);
    hades::UI::setVisible(ctx.entityId, "resultPanel", false);
    hades::UI::setVisible(ctx.entityId, "banner", false);
    setHudVisible(ctx, false);
  }

  void startMatch(hades::ScriptContext &ctx, const std::string &rivalName)
  {
    rivalName_ = rivalName;
    for (auto &racer : racers_)
    {
      racer.racing = racer.name == "Player" || racer.name == rivalName;
      racer.score = 0;
    }
    holdAtStart(ctx);
    auto &spark = duel::position(ctx, ctx.entityId);
    spark.x = 0.0f;
    spark.z = 0.0f;

    phase_ = Phase::Countdown;
    countdown_ = 3.0f;
    shownCount_ = 0;

    hades::UI::setVisible(ctx.entityId, "titlePanel", false);
    hades::UI::setVisible(ctx.entityId, "resultPanel", false);
    hades::UI::setText(
        ctx.entityId, "rivalName", rivalName == "Rival Rookie" ? "ROOKIE" : "VETERAN");
    setHudVisible(ctx, true);
    showScores(ctx);
  }

  void finish(hades::ScriptContext &ctx, bool playerWon)
  {
    phase_ = Phase::Finished;
    const int mine = racers_[static_cast<std::size_t>(player_)].score;
    hades::UI::setText(ctx.entityId, "resultTitle", playerWon ? "YOU WIN" : "THE RIVAL WINS");
    hades::UI::setText(
        ctx.entityId, "resultDetail",
        "YOU " + std::to_string(mine) + "    " +
            (rivalName_ == "Rival Rookie" ? "ROOKIE " : "VETERAN ") + std::to_string(rivalScore()));
    hades::UI::setVisible(ctx.entityId, "resultPanel", true);
    hades::UI::setVisible(ctx.entityId, "banner", false);
    hades::Audio::playSfxr(playerWon ? hades::Audio::SfxrPowerup : hades::Audio::SfxrExplosion, 6, 0.4f);
  }

  // ---- HUD ---------------------------------------------------------------

  void setHudVisible(hades::ScriptContext &ctx, bool visible)
  {
    for (const char *id : {"playerName", "playerScore", "playerBar", "rivalName", "rivalScore", "rivalBar", "goalLabel"})
    {
      hades::UI::setVisible(ctx.entityId, id, visible);
    }
  }

  void showScores(hades::ScriptContext &ctx)
  {
    const int mine = racers_[static_cast<std::size_t>(player_)].score;
    const int theirs = rivalScore();
    hades::UI::setText(ctx.entityId, "playerScore", std::to_string(mine));
    hades::UI::setText(ctx.entityId, "rivalScore", std::to_string(theirs));
    hades::UI::setValue(ctx.entityId, "playerBar", static_cast<float>(mine) / kTargetScore);
    hades::UI::setValue(ctx.entityId, "rivalBar", static_cast<float>(theirs) / kTargetScore);
  }

  void showBanner(hades::ScriptContext &ctx, const std::string &text, float seconds)
  {
    hades::UI::setText(ctx.entityId, "banner", text);
    hades::UI::setVisible(ctx.entityId, "banner", true);
    bannerTime_ = seconds;
  }

  std::vector<Racer> racers_;
  int player_ = -1;
  std::string rivalName_ = "Rival Veteran";
  Phase phase_ = Phase::Practice;
  std::mt19937 rng_;
  float time_ = 0.0f;
  float countdown_ = 0.0f;
  float bannerTime_ = 0.0f;
  int shownCount_ = 0;
};

HADES_REGISTER_SCRIPT(Match)
