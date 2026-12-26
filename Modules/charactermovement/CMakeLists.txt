frigga_add_module(charactermovement
  src/CharacterMovementModule.cpp
  src/systems/CharacterMotorSystem.cpp
  src/systems/TrainerMovementSystem.cpp
  src/systems/PokemonMovementSystem.cpp
)
# Swimming floats on the sea drawn by the pokemon module (OceanStyle / OceanWaves).
target_include_directories(charactermovement PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../pokemon/src/systems"
)
frigga_add_module_tests(charactermovement HEADER_ONLY)
