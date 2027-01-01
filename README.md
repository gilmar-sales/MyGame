# Pokemon

Frigga project (3d template).

## Layout

- `frigga.project` — project metadata
- `input.json` — named Actions / Axes bindings
- `graphics.json` — Freya Runtime window / quality settings
- `ecs.json` — ECS pipeline / system layout (created on first Editor open)
- `Scenes/menu.json` — startup scene (title screen)
- `Scenes/Kanto.json` — game scene loaded after the menu
- `Scenes/main.json` — alternate game scene
- `Resources/` — models, textures, prefabs, and fonts owned by this project
- `Modules/` — optional user-organized shared libraries
- `include/frigga_user_components.hpp` — FriSet / FriTryGet helpers

## Main menu

The game starts in `Scenes/menu.json` (module `Modules/mainmenu`), which offers Play, Options and Quit; Play loads `Scenes/Kanto.json`. Player options are saved to `settings.cfg` in the project root and override `graphics.json`; delete it to go back to the defaults. To skip the menu, run the game with `--scene Scenes/Kanto.json`.

## Pause menu

Esc (gamepad Start) pauses `Scenes/Kanto.json`, with Resume, Graphics, Back to the menu and Quit. It lives in `Modules/mainmenu`, which also freezes the gameplay systems while paused (systems whose name contains `RenderSystem` keep running). Recalling the Pokémon is on R; the bag is on B (gamepad Back).

"Distância de visão" goes from 50 to 2000. Fog and sky fade follow it (`MenuSettings::DistanceHaze`), overriding the fog start, density and sky fade of `graphics.json`, so distant geometry dissolves into the sky instead of popping.

## Minimap and map

`Modules/mainmenu/src/map` draws the minimap (top right) and the expanded map (M, or "Mapa" in the pause menu, which is the way in on a gamepad). The ground is painted from the scene itself: terrain layers, heights and water, trees, fences, bridges and roads. Entities named in `kBuildings` (`MapUi.cpp`) get a house icon, and entities of the editor layer `Town Positions` are the towns.

| In the map | Mouse and keyboard | Gamepad |
| --- | --- | --- |
| Move / zoom | drag, WASD / wheel, + - | left stick / triggers |
| Place a pin, or select a point | click, Enter | South |
| Delete a pin | right click, Delete | West |
| Follow the selection | F | North |
| Centre on the player | C | right stick click |
| Close | M, Esc | East, Back, Start |

Z cycles the minimap range. Pins, the followed destination, the options and the explored ground (for the optional fog) are saved to `map.cfg` in the project root. M used to release the cursor; that is now V.

## Character control and swimming

The trainer and the controlled Pokémon have separate systems in `Modules/charactermovement`, on top of a shared motor (`CharacterMotorSystem`):

| | Trainer (`TrainerMovementSystem`) | Pokémon (`PokemonMovementSystem`) |
| --- | --- | --- |
| Move, jump, swim | yes | yes |
| Running | hold sprint (uses stamina) | always (free) |
| Crouch, ball throwing | yes | no |
| Dash (press sprint) | no | yes |

Swimming starts when the water of the scene's `OceanStyle` entity gets deep enough and ends when the body stands in the shallows. The trainer swims faster with Sprint (uses stamina), the Pokémon always swims fast, and Jump hops out at the surface. Depths are in `components/Swimming.hpp`; `pokemon/src/systems/OceanWaves.hpp` mirrors the wave formula in `Resources/Shaders/Ocean/ocean.inc`.

## Branding and publishing metadata

The `publish` section of `frigga.project` controls the executable identity: `displayName`, `executableName`, `publisher`, `copyright`, `version`, and `identifier`. Optional platform icons can be set with `iconWindows` (`.ico`), `iconLinux` (`.png`), and `iconMacOS` (`.icns`).

## Project components

1. Declare `struct Foo  { float x; };`
2. In `FRI_MODULE`: `module.Component<Foo>()`
3. Build + **Reload Gameplay Module**.
4. In the Editor: Entity → Add Component → Gameplay → Foo.
5. In a Freyr `System::Update`: `CreateMutation()->Each([](fr::Entity, Foo& foo) { ... })` (Main pipeline — Play mode only).

## Gameplay systems

Inherit `fr::System` and register with `module.System<MySystem>()` (defaults to the **Main** pipeline).
Optional DI: `module.Singleton<T>()`, `.Scoped<T>()`, `.Transient<T>()`.
Host exposes `fg::Input`, `fg::Physics`, and `fg::AudioController` — inject them in system ctors (`IsDown`/`WasPressed`/`GetAxis`, `MoveCharacter`/`SetLinearVelocity`, `Play`/`Stop` on entities with `AudioSourceComponent`).
Host placement: new module systems append to **Main** (every frame in Play); known labels are restored from `ecs.json` after attach. Edit pipelines in the **ECS** workflow.
Tick order: **Simulation** (fixed-step physics) → **Main** (gameplay + audio + camera) → **Render** (animation preview + draw, always last). Edit mode keeps only Render; Simulation and Main tick in Play.

## Unit tests

A module keeps its tests in `Modules/<id>/tests/*Spec.cpp` and enables them with `frigga_add_module_tests(<id>)` in its `CMakeLists.txt`. The tests recompile the module sources (without the `FRI_MODULE` entry point) into `<id>_tests`, link GoogleTest and register with CTest. Include `<Frigga/Testing/Testing.hpp>` for `fg::testing::SystemTest` (isolated ECS world with `CreateEntity`, `GetComponent` and `RunSystem<MySystem>(dt)`).

```bash
cmake --build build
ctest --test-dir build --output-on-failure
```

## Build modules

Requires a **C++26** compiler with reflection (GCC 16+ or Clang 22+), same as Frigga.

Point CMake at the packaged self-contained `Sdk/` next to the Editor (or the engine tree):

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFRIGGA_SDK=/path/to/Sdk
cmake --build build
```

Alternatively set the `FRIGGA_SDK` environment variable.
The SDK contains `include/Frigga`, dependency headers, and the shared `cmake/FriggaSdk.cmake` module helper. Engine developers can point `FRIGGA_SDK` at the source tree and optionally pass `-DFRIGGA_BUILD=` (Editor binary dir with `_deps/`) for local dependency headers.

Or use **File → Build Gameplay Module** (Ctrl+B) in the Editor (passes `-DFRIGGA_SDK` on every configure).

The shared libraries resolve Freyr symbols from the Editor process (do not link `libfreyr.a` into a module).
In the Editor: **File → Build Gameplay Modules** (Ctrl+B), then **Reload Gameplay Modules** (Ctrl+R), and press Play.

## Publish the game

Use **Project → Publish Game...** in the Editor and choose an empty destination folder. The Editor configures a separate `build-release/` tree and compiles the project executable and enabled modules in Release. The result contains the project executable, scene, Resources, and modules without requiring the Editor, SDK, CMake, or source tree.

## Debug gameplay code

1. Keep the Frigga Editor open on this project.
2. Open this folder in Cursor, VS Code or OpenCode (`.cursor/mcp.json` and `opencode.json` are scaffolded so the Frigga Editor MCP works from the project workspace).
3. Run **Frigga: Attach Debugger to Editor** (requires C/C++ extension / GDB).
4. Set breakpoints in your gameplay sources and hit Play in the Editor.
