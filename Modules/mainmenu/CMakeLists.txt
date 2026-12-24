frigga_add_module(mainmenu
  src/MainMenuModule.cpp
  src/MainMenuSystem.cpp
)
target_link_libraries(mainmenu PRIVATE Frigga::sdl3)
frigga_add_module_tests(mainmenu HEADER_ONLY)
