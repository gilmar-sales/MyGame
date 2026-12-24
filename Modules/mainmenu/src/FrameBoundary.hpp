#pragma once

#include <Freya/Core/Window.hpp>
#include <Freya/Events/EventManager.hpp>
#include <Skirnir/Skirnir.hpp>

#include <SDL3/SDL.h>

#include <functional>
#include <utility>
#include <vector>

/// Runs work between two frames. Loading a scene or rebuilding renderer resources from inside a
/// system would pull them from under the frame being recorded, and the engine has no queue for
/// that yet (see Frigga plans/scene-loading.md). Window events are pumped between frames, so a
/// motionless synthetic mouse event gives us the callback.
class FrameBoundary
{
  public:
    FrameBoundary() = default;
    FrameBoundary(const FrameBoundary &) = delete;
    FrameBoundary &operator=(const FrameBoundary &) = delete;

    ~FrameBoundary()
    {
        if(mEvents)
        {
            mEvents->Unsubscribe<fra::MouseMoveEvent>(mSubscription);
        }
    }

    void Bind(const skr::Arc<fra::EventManager> &events)
    {
        if(mEvents || !events)
        {
            return;
        }
        mEvents       = events;
        mSubscription = mEvents->Subscribe<fra::MouseMoveEvent>([this](fra::MouseMoveEvent &) {
            const auto tasks = std::exchange(mTasks, {});
            for(const auto &task : tasks)
            {
                task();
            }
        });
    }

    void Post(const fra::Window &window, std::function<void()> task)
    {
        mTasks.push_back(std::move(task));

        SDL_Event event {};
        event.type            = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = SDL_GetWindowID(static_cast<SDL_Window *>(window.NativeWindow()));
        SDL_GetMouseState(&event.motion.x, &event.motion.y);
        SDL_PushEvent(&event);
    }

  private:
    skr::Arc<fra::EventManager>        mEvents;
    fra::EventSubscription             mSubscription {};
    std::vector<std::function<void()>> mTasks;
};
