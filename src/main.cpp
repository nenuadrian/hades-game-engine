#include <cstdio>
#include <string>

#include <CLI/CLI.hpp>
#include "editor/window_manager.hpp"

int main(int argc, char **argv)
{
  CLI::App app{"Hades"};

  std::string tourFile;
  std::string captureDirectory = "capture";
  app.add_option("--tour", tourFile, "Drive the editor through a JSON tour and save frames (used for the docs media)");
  app.add_option("--capture-dir", captureDirectory, "Folder the tour writes its screenshots and recordings to");

  CLI11_PARSE(app, argc, argv);

  hades::WindowManager window_manager;
  if (!tourFile.empty())
  {
    std::string errorMessage;
    if (!window_manager.load_tour(tourFile, captureDirectory, &errorMessage))
    {
      std::fprintf(stderr, "%s\n", errorMessage.c_str());
      return 1;
    }
  }
  return window_manager.run();
}
