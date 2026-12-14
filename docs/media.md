# Screenshots and animation

The screenshots in these pages and the animation on the home page come from the editor, which can play a scripted tour of a project and save the frames it draws. I added this because hand-made screenshots go stale as the editor changes, while a tour can be recorded again in under a minute.

## Recording

Build the editor, install `ffmpeg`, and run the capture script from the repository root.

```bash
scripts/capture_docs_media.sh
```

The script copies the Ember Keeper example to a temporary folder, since the editor saves worlds and layout when it closes, and starts the editor with `--tour docs/media/tour.json`. A window opens and plays the tour, after which the script writes `editor.png`, `blueprints.png`, `game-ui.png` and `hades-tour.gif` into `docs/assets`. The tour drives its own pointer, although real clicks over the window still reach the editor, which makes it best to leave the window alone while it plays.

Frames come from the swapchain of the Vulkan renderer, read back after the frame is drawn and saved as BMP files, which the script converts. On a Retina display the images have the size of the window in points.

## Writing a tour

A tour is a JSON file with the window size, the frame rate and a list of steps. The editor advances by one frame at that rate per loop, whatever time the readback takes, which keeps recordings at real speed and makes a run repeatable. Ember Keeper seeds its random numbers, which lets the tour steer the player along a planned route through the first wave and reach the same score in each run.

A step can combine several of the keys below. Steps that take time, such as moving the mouse or the camera, waiting, or starting play, hold back the next step until they finish.

| Key | Effect |
|-----|--------|
| `workspace` | Opens a workspace folder. |
| `select` | Selects the entity with this name. |
| `show`, `hide` | Shows or hides an editor panel by plugin id, such as `blueprint-editor`. |
| `blueprint` | Opens a Blueprint asset in the Blueprint Editor. |
| `window`, `pos`, `size` | Moves, resizes and focuses the floating window whose title ends with this text. |
| `game_view` | Switches the scene viewport to the Game View or back. |
| `camera`, `over` | Eases the scene camera to `[x, y, z, distance, yaw, pitch]` over `over` seconds. |
| `mouse`, `over` | Glides the pointer to `[x, y]` over `over` seconds. |
| `click`, `press`, `release` | Clicks, presses or releases the `left` or `right` button. |
| `ctrl`, `scroll` | Holds Ctrl down or lets it go, and turns the wheel for one frame. |
| `key`, `hold` | Presses a key by its SDL name, such as `Return` or `W`, for `hold` seconds while the tour carries on. |
| `play`, `await_play` | Starts or stops play mode, or waits for play that a click on the toolbar started. |
| `wait` | Waits this many seconds. |
| `screenshot` | Saves the frame as `<name>.bmp`. |
| `record` | Starts recording one frame in `recordStride` into a folder of this name, or pauses (`false`) and resumes (`true`) it. |
| `log_positions` | Logs the positions of entities whose names start with this text, which helps when planning a route through a game. |
| `note` | Logs a line, which marks the parts of a tour in the output. |
| `quit` | Closes the editor. |

Pointer positions are in pixels of the tour window, which means a change to the editor layout can move the targets. The screenshots of a run show where the clicks landed, and the route through Ember Keeper has to be planned again if the game or its seed changes.
