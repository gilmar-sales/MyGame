# MyGame

Frigga project (3d template).

## Layout

- `frigga.project` — project metadata
- `input.json` — named Actions / Axes bindings
- `ecs.json` — ECS pipeline / system layout (created on first Editor open)
- `Scenes/main.json` — default scene
- `Resources/` — models, textures, prefabs, and fonts owned by this project
- `Modules/` — optional user-organized shared libraries
- `include/frigga_user_components.hpp` — FriSet / FriTryGet helpers

## Gamepad

Move with the left stick and aim with the right. Hold a move to charge it and release to cast.
Press the party modifier first to cancel aiming and select a slot without casting or using a berry.

| Action | Xbox | PlayStation |
| --- | --- | --- |
| Moves 1, 2, 3, 4 | RT, RB, LT, LB | R2, R1, L2, L1 |
| Toggle sprint while moving | LS click | L3 |
| Jump / hold to crouch | A / B | Cross / Circle |
| Heal party at a machine | RS click | R3 |
| Potion | Y | Triangle |
| Oran / stamina berry | D-pad left / right | D-pad left / right |
| Party slots 1 to 4 | Hold X + D-pad up, right, down, left | Hold Square + D-pad up, right, down, left |
| Party slots 5 and 6 | Hold X + LB or RB | Hold Square + L1 or R1 |

Stopping or crouching ends sprint. On keyboard, hold Shift to sprint.

## Healing machine

Fainted party members stay knocked out after recall. Recall your active member by selecting its slot again, then approach the machine near the starting point as the trainer. Press E or click the right stick to revive fainted members, refill HP and stamina, and clear status effects across the party.

## Branding and publishing metadata

The `publish` section of `frigga.project` controls the executable identity: `displayName`, `executableName`, `publisher`, `copyright`, `version`, and `identifier`. Optional platform icons can be set with `iconWindows` (`.ico`), `iconLinux` (`.png`), and `iconMacOS` (`.icns`).

## Project components

1. Declare `struct Foo  { float x; };`
2. In `FRI_MODULE`: `module.Component<Foo>()`
3. Build + **Reload Gameplay Module**.
4. In the Editor: Entity → Add Component → Gameplay → Foo.
5. In a Freyr `System::Update`: `CreateMutation()->Each([](fr::Entity, Foo& foo) { ... })` (Simulation pipeline — Play mode only).

## Gameplay systems

Inherit `fr::System` and register with `module.System<MySystem>()` (defaults to the **Simulation** pipeline).
Optional DI: `module.Singleton<T>()`, `.Scoped<T>()`, `.Transient<T>()`.
Host exposes `fg::Input`, `fg::Physics`, and `fg::AudioController` — inject them in system ctors (`IsDown`/`WasPressed`/`GetAxis`, `MoveCharacter`/`SetLinearVelocity`, `Play`/`Stop` on entities with `AudioSourceComponent`).
Host placement: new module systems append to **Simulation** (60 Hz, Play only); known labels are restored from `ecs.json` after attach. Edit pipelines in the **ECS** workflow.
Tick order: **Simulation** (gameplay + physics) → **Main** (audio + camera) → **Render** (animation preview + draw, always last). Edit mode keeps only Render; Simulation and Main tick in Play.

## Build modules

Requires a **C++26** compiler with reflection (GCC 16+ or Clang 22+), same as Frigga.

Point CMake at the packaged self-contained `Sdk/` next to the Editor (or the engine tree):

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFRIGGA_SDK=/path/to/Sdk
cmake --build build
```

Alternatively set the `FRIGGA_SDK` environment variable, or use `cmake --preset default` after the Editor has written local `CMakeUserPresets.json` (gitignored).
The SDK contains `include/Frigga`, dependency headers, and the shared `cmake/FriggaSdk.cmake` module helper. Engine developers can point `FRIGGA_SDK` at the source tree and optionally pass `-DFRIGGA_BUILD=` (Editor binary dir with `_deps/`) for local dependency headers.

Or use **File → Build Gameplay Module** (Ctrl+B) in the Editor (passes SDK paths and forces `gnu++26` + `-freflection`).

## Publish the game

Use **Project → Publish Game...** in the Editor and choose an empty destination folder. The Editor configures a separate `build-release/` tree and compiles the project executable and enabled modules in Release. The result contains the project executable, scene, Resources, and modules without requiring the Editor, SDK, CMake, or source tree.

## Debug gameplay code

1. Keep the Frigga Editor open on this project.
2. Open this folder in VS Code with the Frigga extension.
3. Run **Frigga: Attach Debugger to Editor** (requires C/C++ extension / GDB).
4. Set breakpoints in your gameplay sources and hit Play in the Editor.

## Controles

O jogo começa com Red. Use WASD para andar, Shift para correr e espaço para pular. Pressione Ctrl+1 para liberar Bulbasaur e passar a controlá-lo; os golpes usam as teclas 1 a 4.
