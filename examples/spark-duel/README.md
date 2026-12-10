# Spark Duel

Spark Duel is a small racing game in which your opponent is a neural network that was trained inside Hades. A spark appears somewhere in the arena, you and the rival both steer towards it, and whoever touches it first scores a point, after which the spark jumps to a new spot. The first racer to 10 sparks wins. I think this is an interesting example to have because the whole loop is in one project, from the script that defines what the network sees and does, through training from the command line, to the trained policy playing against you.

![Spark Duel](screenshot.png)

## Playing it

The game needs an engine built with the neural engine (`HADES_ENABLE_HNE_INFERENCE`, on by default), which in turn needs LibTorch as described in the [build instructions](../../docs/building/overview.md). Start it from the repository root.

```bash
./build/HadesRuntime --project examples/spark-duel
```

| Input | Action |
|-------|--------|
| WASD or arrow keys | Thrust |
| 1 or 2, or the on-screen buttons | Race the rookie or the veteran |
| Enter | Rematch after a result |
| Esc | Return to the title card, or quit from it |

Both racers move through the same function, with the same thrust and drag, which means the rival wins by taking better lines and braking at the right time. Two trained policies ship with the project. The rookie trained for 60,000 steps, which took about 4 seconds on the Apple Silicon machine I used, and still wanders. The veteran trained for 2,000,000 steps, about 2 minutes on the same machine, and heads for the spark directly.

## Training the rival yourself

`HadesTrain` is the command-line trainer. It loads a saved world, drives one `NeuralScript` with PPO and exports a TorchScript policy to `.hades/policies/<run>/policy.pt`.

```bash
./build/HadesTrain --project examples/spark-duel --world Training \
  --entity Rival --class Rival --run veteran \
  --steps 2000000 --episode-steps 600
```

The command above overwrites the shipped veteran, so the next game you start races the network you just trained. The rookie came from the same command with `--run rookie --steps 60000`. To add a rival of your own, train under a new run name, and point the **Model Path** of a `Rival` attachment in the `Arena` world at the new `policy.pt`. The editor offers the same training through **Window > Neural Training**, with live reward curves.

## How it is put together

The project has two worlds. `Arena` is the default world and holds the player, both rivals and the HUD. `Training` holds a single rival and the spark, and is the world the trainer runs eight copies of side by side.

- `scripts/Rival.cpp` is the `NeuralScript`. It declares 6 observations (the offset to the spark, its own velocity and its position in the arena) and 9 discrete actions (the thrust directions a keyboard gives you). Its reward is 1 per spark, 0.05 per unit of distance closed and -0.002 per tick.
- `scripts/Match.cpp` sits on the spark. It respawns the spark on a touch, keeps the score, drives the HUD and parks the rival that is sitting a match out. In the `Training` world, where it finds rivals but no player, it respawns the spark and leaves the rest alone.
- `scripts/PlayerRacer.cpp` turns the keyboard into the same 9 thrust directions.
- `scripts/Racing.hpp` holds the shared movement rules.

The scripts keep their state in members and in the ECS. Training runs several copies of the world in one process, and a variable shared between scripts through a header would leak between those copies.
