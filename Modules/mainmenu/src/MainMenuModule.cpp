#include "MainMenuSystem.hpp"

#include <Frigga/Module/FriModule.hpp>

FRI_MODULE(module)
{
    // Render runs last and keeps running whatever the gameplay pipelines do.
    module.System<MainMenuSystem>("Render");
}
