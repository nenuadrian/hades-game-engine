# Hades — Light C++ 3D Game Engine

<div align="center">
  
[![CMake on multiple platforms](https://github.com/nenuadrian/hades-game-engine/actions/workflows/cmake-multi-platform.yml/badge.svg)](https://github.com/nenuadrian/hades-game-engine/actions/workflows/cmake-multi-platform.yml)
[![Docs](https://github.com/nenuadrian/hades-game-engine/actions/workflows/docs-pages.yml/badge.svg)](https://github.com/nenuadrian/hades-game-engine/actions/workflows/docs-pages.yml)
[![Docker test image](https://github.com/nenuadrian/hades-game-engine/actions/workflows/docker-build.yml/badge.svg)](https://github.com/nenuadrian/hades-game-engine/actions/workflows/docker-build.yml)

</div>

A C++ 3D game engine with a Vulkan renderer, in-process C++ scripting, spatial audio, and an ImGui-based editor. Built around a custom Entity-Component-System.

Educational and experimental. Also designed for ML/RL training through a headless mode and a REST API.

## Features

<div align="center">
  
![A tour of the editor, from the Ember Keeper scene through play mode to a Blueprint running live](docs/assets/hades-tour.gif)
  
</div>

The editor recorded this tour of the [Ember Keeper](examples/ember-keeper) example by playing a scripted sequence of steps, which `scripts/capture_docs_media.sh` runs again whenever the editor changes.

![scripts](assets/scripts.jpg)

![export](assets/export.jpg)

![neural](assets/neural.jpg)

![workspace](assets/workspace.jpg)


**Rendering** — Vulkan renderer with swapchain, frame sync, and validation layers; ImGui with docking/multi-viewport; software-rasterised model preview; vector-based 3D text.

**ECS** — Component-based entities with Audio, Movement, Physics, Animation and Render systems, parent-child hierarchy, multi-world scenes, JSON serialization.

**Scripting** — In-process C++ scripts compiled to shared libraries at play start, direct ECS access, input callbacks, screen-to-world raycasts. See [scripting](docs/scripting.md).

**Blueprints** — Unreal-style visual scripting: a node graph editor with execution and data wires, typed variables, user functions, latent `Delay` nodes, a validating compiler and a VM that runs graphs beside the C++ scripts. See [blueprints](docs/blueprints.md).

**Models & Animation** — assimp-powered model import (FBX / OBJ / glTF / COLLADA) with per-mesh materials, GPU skinning, and an animation clip player. See [models](docs/models.md).

**Rigging & Animation authoring** — Animation panel with a skeleton tree, keyframe dope sheet, curve editor with step/linear/eased/bezier interpolation, animation events, and live viewport preview with a bone gizmo; rigging tools to build a skeleton for an unrigged mesh and bind it with automatic skin weights; an Animator panel for state machines with parameters, conditional transitions, crossfades, blend trees, layers and bone masks. Drivable from C++ scripts (`hades::Animation`) and from Blueprints. See [animation](docs/animation.md).

**Audio** — SoLoud engine with 3D spatial audio and 4 buses (Master / Music / Sfx / Voice).

**Editor** — Workspace file tree, entity hierarchy with drag-reparenting, 3D viewport with orbit camera and transform gizmos, inspector, integrated syntax-highlighted script editor, debug console, play mode, plugin system.

**Neural / RL** — `hades-neural-engine` integration: PPO training panel, TorchScript policy export, in-engine inference.

**HadesAPI** — Optional REST API to step the simulation, read observations, and inject inputs. See [api](docs/api.md).

**Build** — CMake, C++20, cross-platform (macOS / Linux / Windows), GoogleTest.

## Example games

[Ember Keeper](examples/ember-keeper/README.md) is a small arena game that ships with the engine as a complete project. It runs with `./build/HadesRuntime --project examples/ember-keeper` and opens in the editor as a workspace.

[Spark Duel](examples/spark-duel/README.md) is a race against a neural network trained inside the engine. The project includes the training world, two trained policies and the `HadesTrain` command that produced them.

## Third-party libraries

| Library | Use |
|---------|-----|
| [Vulkan SDK](https://www.lunarg.com/vulkan-sdk/) / [MoltenVK](https://github.com/KhronosGroup/MoltenVK) | Rendering backend |
| [assimp](https://github.com/assimp/assimp) | Model import (FBX / OBJ / glTF / COLLADA) |
| [Dear ImGui](https://github.com/ocornut/imgui) (docking branch) | Editor UI |
| [SDL2](https://www.libsdl.org/) | Windowing & input |
| [SoLoud](https://github.com/jarikomppa/soloud) | Audio engine |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics) | Physics |
| [nlohmann/json](https://github.com/nlohmann/json) | Serialization |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) | REST server |
| [CLI11](https://github.com/CLIUtils/CLI11) | CLI parsing |
| [GoogleTest](https://github.com/google/googletest) | Unit tests |
| [ImGuiColorTextEdit](https://github.com/BalazsJako/ImGuiColorTextEdit) | Script editor widget |
| [hades-neural-engine](https://github.com/nenuadrian/hades-neural-engine) | RL / inference (submodule) |

Pinned versions live in [cmake/Dependencies.cmake](cmake/Dependencies.cmake).

## Build

Per-OS minimal instructions:

- [macOS](docs/building/macos.md)
- [Linux](docs/building/linux.md)
- [Windows](docs/building/windows.md)
- [Overview — submodules, flags, testing](docs/building/overview.md)

## Documentation

Full site: <https://nenuadrian.github.io/hades-game-engine/>

- [Scripting](docs/scripting.md) — C++ scripts and the `NeuralScript` base
- [HadesAPI](docs/api.md) — REST endpoints for ML loops
- [Architecture](docs/architecture.md) — module layout
- [Frame metrics](docs/metrics.md) — per-frame profiling
- [Release process](docs/release.md) — tagging and artifacts

## Previous renderer backends

Metal, OpenGL, now Vulkan. Last pre-Vulkan commit: [`507e1d5c`](https://github.com/nenuadrian/hades-game-engine/tree/507e1d5c3bece7e09d78d668d4e3d652be0b2431).

## Contributing

Bug reports, example games, docs and fixes are welcome, and [CONTRIBUTING.md](CONTRIBUTING.md) says how to
build the engine, run its tests and send a change.

## Citing

If you use Hades in your work, the "Cite this repository" button on GitHub gives a BibTeX or APA entry built from [CITATION.cff](CITATION.cff).

## License

MIT. See [LICENSE](LICENSE).
