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
While controlling a Pokémon, press Y or Triangle (Esc on keyboard) to recall it. As the trainer, hold LB or L1 (Tab on keyboard) to open the party wheel. Point with the right stick and release the wheel button to select.

| Action | Xbox | PlayStation |
| --- | --- | --- |
| Moves 1, 2, 3, 4 | RT, RB, LT, LB | R2, R1, L2, L1 |
| Toggle sprint while moving | LS click | L3 |
| Jump / hold to crouch | A / B | Cross / Circle |
| Heal party at a machine | RS click | R3 |
| Recall Pokémon | Y | Triangle |
| Potion | D-pad up | D-pad up |
| Oran / stamina berry | D-pad left / right | D-pad left / right |
| Party wheel (trainer) | Hold LB | Hold L1 |
| Charge and throw | Hold and release RB | Hold and release R1 |
| Cancel throw | LB | L1 |

Stopping or crouching ends sprint. On keyboard, hold Shift to sprint.

## Trainer bag

Press B or Start to open or close the bag. Switch pockets with J/L or D-pad left/right.
I/K or D-pad up/down cycles through all 12 numbered slots, including empty ones.
Use the selected stack with Enter or Y/Triangle. The game keeps running while the bag
is open. Close the bag to use the party wheel.

Opening the bag releases the mouse and blocks camera rotation and zoom. Closing
restores the previous cursor lock. With the cursor free, click the bag or Close
button to toggle it. Left-click a pocket or slot to select it, then click Use
or Options. Drag between slots to move, swap or combine stacks. Releasing outside
the slots cancels the drag. To split, click Options, Split, then an empty slot.

Tab or Back/View opens the actions menu. Select with I/K or the D-pad, confirm with
Enter or Y/Triangle, and cancel with Tab or Back/View. Move swaps stacks or merges
matching items up to 99. Split sends half to an empty slot. Organize combines and
sorts the pocket. Discard asks for confirmation before deleting the whole stack.
Key items are unique and cannot be discarded.

With the bag closed, walk as the trainer to the Super Potion pickup near the start
(-2.5, -0.46, -1) to collect two. To place another pickup, add Item Pickup to a
dedicated model root in the editor and set the item, quantity and radius. Collection
fills existing stacks first. Any excess stays in the world. The pickup entity and its
children are removed when collected in full.

Potions and berries only consume stock when they restore HP or stamina on the active
Pokemon. Q/G/F and gamepad shortcuts use the same slots with the bag closed.
Key items, balls and TMs/HMs currently support storage only. Inventory lasts for
the play session. Edit quantities in the trainer's Pokemon Inventory inspector.

## Healing machine

Fainted party members stay knocked out after recall. Recall your active member with Esc or Y/Triangle, then approach the machine near the starting point as the trainer. Press E or click the right stick to revive fainted members, refill HP and stamina, and clear status effects across the party.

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

O jogo começa com Red. Use WASD para andar, Shift para correr e espaço para pular. Os golpes usam as teclas 1 a 4.

- Segure **Tab**, mova o mouse até o Pokémon e solte **Tab** para mirar. Com Red, solte no centro para mirar uma bola de captura. A roda e os lançamentos ficam disponíveis somente com Red.
- No controle de Red, toque em **Tab** para mirar diretamente com a última bola selecionada. Com **Tab** pressionado, use a roda do mouse para alternar entre as bolas disponíveis.
- Você começa com 20 Poké Bolas, 10 Great Balls e 5 Ultra Balls. A trajetória verde indica um alvo selvagem. Cada arremesso gasta uma bola, inclusive se errar. Cancelar a mira não gasta nada.
- A mira mostra a chance total de captura. Até o nível 10, sem efeitos de status, a Poké Bola tem 15% de chance contra um alvo com HP cheio e 50% com metade do HP. A Great Ball multiplica a chance por 1,5 e a Ultra Ball, por 2. Acima do nível 10, a dificuldade aumenta. A chance máxima é 97%.
- Queimadura, veneno, paralisia ou atordoamento multiplicam a chance por 1,25. Sono e congelamento multiplicam por 1,5. Apenas o maior bônus vale. Pokémon desmaiados não podem ser capturados.
- Ao acertar, a bola abre, fecha e balança até três vezes. Se o Pokémon escapar, volta ao campo. Se passar nos três testes, aparecem estrelas e ele ocupa o primeiro espaço livre da equipe.
- Aponte com a câmera. Segure o botão esquerdo para aumentar o alcance de 2 a 16 m em 1,2 s. Solte para lançar. Pressione **Esc** ou clique com o botão direito para cancelar a seleção, a mira ou a carga antes do lançamento. A trajetória vermelha indica um destino inválido.
- Ao controlar um Pokémon, pressione **Tab** para recolhê-lo imediatamente. Para lançar outro, solte a tecla e segure **Tab** novamente com Red.
- Com a mochila aberta, **Tab** continua abrindo as opções da mochila.
