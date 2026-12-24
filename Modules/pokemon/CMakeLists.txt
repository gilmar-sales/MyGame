frigga_add_module(pokemon
  src/PokemonModule.cpp
  src/data/TypeChart.cpp
  src/data/PokemonCatalog.cpp
  src/moves/MoveScript.cpp
  src/moves/MoveScripts.cpp
  src/systems/PokemonStatsSystem.cpp
  src/systems/StaminaRegenSystem.cpp
  src/systems/StatusEffectSystem.cpp
  src/systems/LeechSeedFxSystem.cpp
  src/systems/LeechSeedRenderSystem.cpp
  src/systems/MoveFxSystem.cpp
  src/systems/MoveFxRenderSystem.cpp
  src/systems/StatusFxSystem.cpp
  src/systems/WildSpawnSystem.cpp
  src/systems/WildAISystem.cpp
  src/systems/WildLocomotionSystem.cpp
  src/systems/ReleasePokemonSystem.cpp
  src/systems/MoveInputSystem.cpp
  src/systems/MoveCombatSystem.cpp
  src/systems/ProjectileSystem.cpp
  src/systems/ItemUseSystem.cpp
  src/systems/PokemonHudSystem.cpp
  src/ui/HudTextureCache.cpp
  src/ui/PortraitRenderer.cpp
  src/ui/PortraitStudio.cpp
  src/ui/PortraitImage.cpp
  src/systems/PokemonPartyOps.cpp
  src/systems/PokemonPartySystem.cpp
)
target_link_libraries(pokemon PRIVATE Frigga::assimp Frigga::sdl3)
target_include_directories(pokemon PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../charactermovement/src/components"
  "${CMAKE_CURRENT_SOURCE_DIR}/../thirdpersoncamera/src/components"
)
frigga_add_module_tests(pokemon HEADER_ONLY SOURCES src/data/PokemonCatalog.cpp LINK Frigga::simdjson)
if(TARGET pokemon_tests)
  target_compile_definitions(pokemon_tests PRIVATE POKEMON_RESOURCES="${CMAKE_CURRENT_SOURCE_DIR}/../../Resources")
endif()
