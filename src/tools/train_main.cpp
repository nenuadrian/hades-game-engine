// HadesTrain: trains a NeuralScript in a saved world from the command line and
// exports the policy, which is the headless counterpart of the editor's Neural
// Training panel. The output lands where the panel puts it,
// <project>/.hades/policies/<run>/policy.pt, with the same metadata sidecar.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <CLI/CLI.hpp>
#include <hne/hne.hpp>
#include <nlohmann/json.hpp>

#include "engine/core/ecs/scene_serializer.hpp"
#include "engine/training/hades_script_env.hpp"

int main(int argc, char **argv)
{
  CLI::App app{"Hades headless trainer"};

  std::string projectPath;
  std::string worldName;
  std::string entityName;
  std::string className;
  std::string runName = "default";
  std::string configPath;
  std::string hiddenSizes;
  hne::TrainerConfig config;
  config.num_envs = 8;
  config.rollout_length = 256;
  config.total_timesteps = 200000;
  config.eval_interval = 10;
  config.checkpoint_interval = 0;
  int episodeSteps = 1000;

  app.add_option("-p,--project", projectPath, "Path to the project directory")->required();
  app.add_option("-w,--world", worldName, "Saved world to train in")->required();
  app.add_option("-e,--entity", entityName, "Name of the entity that carries the NeuralScript")->required();
  app.add_option("-c,--class", className, "Class name of the NeuralScript attachment")->required();
  app.add_option("-r,--run", runName, "Run name, used as the folder under .hades/policies");
  app.add_option("--config", configPath, "Trainer config JSON, applied before the flags below");
  app.add_option("--steps", config.total_timesteps, "Total environment steps");
  app.add_option("--envs", config.num_envs, "Number of environments stepped side by side");
  app.add_option("--rollout", config.rollout_length, "Steps per environment between policy updates");
  app.add_option("--episode-steps", episodeSteps, "Step cap per episode");
  app.add_option("--hidden", hiddenSizes, "Hidden layer sizes, comma separated (for example 64,64)");
  app.add_option("--lr", config.ppo.learning_rate, "PPO learning rate");
  app.add_option("--entropy", config.ppo.entropy_coeff, "PPO entropy coefficient");
  app.add_option("--gamma", config.gamma, "Discount factor");
  app.add_option("--seed", config.seed, "Random seed");
  app.add_option("--eval-interval", config.eval_interval, "Policy updates between evaluations (0 turns them off)");

  // A first pass picks up --config, so that explicit flags override the file.
  app.allow_extras();
  CLI11_PARSE(app, argc, argv);
  if (!configPath.empty())
  {
    try
    {
      config = hne::load_trainer_config(configPath);
    }
    catch (const std::exception &error)
    {
      std::cerr << "Failed to read " << configPath << ": " << error.what() << std::endl;
      return EXIT_FAILURE;
    }
    app.allow_extras(false);
    CLI11_PARSE(app, argc, argv);
  }

  if (!hiddenSizes.empty())
  {
    config.hidden_sizes.clear();
    std::stringstream stream(hiddenSizes);
    std::string item;
    while (std::getline(stream, item, ','))
    {
      config.hidden_sizes.push_back(std::atoi(item.c_str()));
    }
  }

  const std::filesystem::path workspace = std::filesystem::absolute(projectPath).lexically_normal();
  const std::filesystem::path runDir = workspace / ".hades" / "policies" / runName;
  std::error_code ec;
  std::filesystem::create_directories(runDir, ec);
  if (ec)
  {
    std::cerr << "Failed to create " << runDir.string() << ": " << ec.message() << std::endl;
    return EXIT_FAILURE;
  }
  config.checkpoint_dir = runDir.string();

  hades::HadesScriptEnv::Config envConfig;
  envConfig.workspacePath = workspace;
  envConfig.worldName = worldName;
  envConfig.subjects.push_back(hades::TrainingSubject{entityName, className});
  envConfig.maxStepsPerEpisode = episodeSteps;

  // Build one environment up front, so a wrong world, entity or class name is
  // reported here with its message before the trainer starts.
  {
    hades::HadesScriptEnv probe(envConfig);
    if (!probe.is_ready())
    {
      std::cerr << "Cannot build the training environment: " << probe.last_error() << std::endl;
      return EXIT_FAILURE;
    }
  }

  hne::Trainer trainer(config);
  trainer.set_environment_factory(
      [envConfig]() -> std::unique_ptr<hne::IEnvironment>
      {
        return std::make_unique<hades::HadesScriptEnv>(envConfig);
      });
  trainer.add_callback(std::make_shared<hne::ConsoleLogCallback>());

  std::cout << "Training " << className << " on '" << entityName << "' in world '" << worldName
            << "' for " << config.total_timesteps << " steps" << std::endl;
  trainer.train();

  if (trainer.state() == hne::Trainer::State::Error)
  {
    std::cerr << "Training stopped with an error." << std::endl;
    return EXIT_FAILURE;
  }

  const std::filesystem::path policyPath = runDir / "policy.pt";
  if (!trainer.export_policy(policyPath.string()))
  {
    std::cerr << "Failed to export the policy to " << policyPath.string() << std::endl;
    return EXIT_FAILURE;
  }

  nlohmann::json meta;
  meta["trainer_config"] = config;
  // Relative to the project, which keeps the file the same on each machine.
  meta["trainer_config"]["checkpoint_dir"] = ".hades/policies/" + runName;
  meta["run_name"] = runName;
  meta["world"] = worldName;
  meta["subject_entity"] = entityName;
  meta["attachment_class"] = className;
  meta["total_timesteps"] = trainer.total_timesteps();
  meta["mean_episode_reward"] = trainer.latest_metrics().mean_episode_reward;
  std::ofstream(runDir / "policy.meta.json") << meta.dump(2) << "\n";

  std::cout << "Policy exported to " << policyPath.string() << std::endl;
  return EXIT_SUCCESS;
}
