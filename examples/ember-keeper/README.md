# Ember Keeper

Ember Keeper is a small arena game built with Hades, which I added as an example of a complete project that you can open in the editor and play in the standalone runtime. You roll a glowing sphere around a walled floor and gather embers while shades form along the walls and chase you. A dash carries you through a shade and banishes it for a few seconds, and a wave ends once its embers are gathered, after which the next wave brings more embers and faster shades.

![Ember Keeper](screenshot.png)

## Playing it

Build the engine as described in the [build instructions](../../docs/building/overview.md), then start the game from the repository root.

```bash
./build/HadesRuntime --project examples/ember-keeper
```

The runtime compiles the scripts of the project when it starts, which takes a few seconds on the first launch. To open the project in the editor, start `./build/Hades`, pick `examples/ember-keeper` as the workspace and press **Game > Play**.

| Input | Action |
|-------|--------|
| WASD or arrow keys | Move |
| Space | Dash in the direction of travel |
| Enter, Space or the on-screen button | Start a game |
| P | Pause |
| Esc | Return to the title card, or quit from it |

An ember is worth 10 points, a banished shade 25, and a cleared wave 50 times its number. You have three lives, and a hit leaves you invulnerable for a moment.

## How it is put together

The world lives in `.hades/worlds/Arena.json` and holds the floor, walls, lights, camera, player and a `Game` entity that carries the HUD as a screen-space UI Canvas. Three scripts in `scripts/` drive it.

- `GameDirector.cpp` runs the phases of the game, spawns the embers, shades and sparks as primitives when play starts, scores the run and updates the HUD through `hades::UI`.
- `PlayerController.cpp` turns keyboard input into movement and the dash.
- `CameraRig.cpp` eases the camera towards the player and shakes it on a hit.

A Blueprint, `Blueprints/BrazierBob.hbp`, bobs the four braziers in the corners on a sine wave and turns them slowly. The braziers share the asset with a different `Phase` override apiece, which keeps them out of step, and the graph shows how a Blueprint and C++ scripts sit side by side in one project.

The scripts share state through `GameState.hpp`, which works because the engine compiles the scripts of a project into one library. Sound effects come from the procedural `hades::Audio::playSfxr` presets, which means the project ships without asset files.
