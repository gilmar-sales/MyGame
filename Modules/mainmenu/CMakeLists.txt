frigga_add_module(mainmenu
  src/MainMenuModule.cpp
  src/MainMenuSystem.cpp
)
target_link_libraries(mainmenu PRIVATE Frigga::sdl3)
# Shared look (ui/HudTheme.hpp) and the party state the pause menu reads.
target_include_directories(mainmenu PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../pokemon/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../charactermovement/src/components"
)
frigga_add_module_tests(mainmenu HEADER_ONLY)
