# Contributing to Hades

Thanks for having a look! Hades is an educational and experimental engine, from its Vulkan renderer to the
training of a neural network inside a game, and contributions are welcome.

## What helps

- A bug, with the system you're on and what the debug console says. The engine runs on macOS, Linux and
  Windows, with many kinds of GPU between them, which makes a report from your machine useful.
- A step of the [build instructions](docs/building/overview.md) that didn't work for you.
- A small example game, in the way of [Ember Keeper](examples/ember-keeper/README.md) and
  [Spark Duel](examples/spark-duel/README.md). Games find the rough edges of an engine faster than tests do.
- A page of the docs that lost you, or one that is missing.

For a new system or a change to how scenes are saved, please
[open an issue](https://github.com/nenuadrian/hades-game-engine/issues) before you write the code, where we
can talk it through. A small fix can go straight to a pull request.

## Build it and run the tests

Clone it with its submodule, and install what your system needs from the page for
[macOS](docs/building/macos.md), [Linux](docs/building/linux.md) or [Windows](docs/building/windows.md),
which also has the commands to build it.

```bash
git clone --recurse-submodules https://github.com/nenuadrian/hades-game-engine.git
cd hades-game-engine
```

Once it's built, run the tests and one of the example games.

```bash
ctest --test-dir build --output-on-failure
./build/HadesRuntime --project examples/ember-keeper
```

| Folder | What is in it |
|---|---|
| `src/engine/` | The entities and components, the systems, the renderer, audio, scripting and the runtime |
| `src/editor/` | The editor, in Dear ImGui |
| `src/tests/` | The tests, with GoogleTest |
| `examples/` | The example games, as projects that the editor opens |
| `docs/` | The documentation, published with MkDocs |

[Architecture](docs/architecture.md) goes through the engine part by part. The neural networks come from
[hades-neural-engine](https://github.com/nenuadrian/hades-neural-engine), a separate repository, where a
change to the training or the inference belongs.

## Open the pull request

- Push your branch to your fork and open the pull request against `main`, with one change in it.
- Say how you tried it and on which system, with a screenshot if it can be seen in the editor or a game.
- CI builds the engine and runs the tests on macOS, Linux and Windows. If a check fails in code that you
  didn't touch, say so in the pull request, since that one is mine to fix.
- A fix comes with a test where a test can show it, and a change in behavior also goes into the page of
  `docs/` that describes it.
- The code is under the [MIT license](LICENSE), and your contribution goes out under it too.
