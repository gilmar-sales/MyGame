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

# Ship SPIR-V with the project for runtime SDKs without shader tools.
find_program(POKEMON_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/bin")
if(POKEMON_GLSLC)
  set(fire_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../Resources/Shaders/Post")
  set(freya_inc "${FRIGGA_SDK}/Resources/Shaders/Include")
  foreach(shader IN ITEMS move_atlas.comp tail_flame.comp flamethrower.frag)
    set(inputs "${fire_dir}/${shader}" "${fire_dir}/fire_color.inc")
    if(shader STREQUAL "flamethrower.frag")
      if(NOT EXISTS "${freya_inc}/freya_pass.inc")
        message(STATUS "Using bundled flamethrower SPIR-V (Freya shader headers unavailable)")
        continue()
      endif()
      list(APPEND inputs "${freya_inc}/freya_pass.inc" "${freya_inc}/freya_frame.inc" "${freya_inc}/velocity.inc")
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${shader}.spv")
    add_custom_command(OUTPUT "${output}"
      COMMAND "${POKEMON_GLSLC}" --target-env=vulkan1.3 -O "-I${freya_inc}" "${fire_dir}/${shader}" -o "${output}"
      DEPENDS ${inputs} VERBATIM)
    add_custom_target(pokemon_${shader}
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}" "${fire_dir}/${shader}.spv"
      DEPENDS "${output}" VERBATIM)
    add_dependencies(pokemon pokemon_${shader})
  endforeach()
endif()
