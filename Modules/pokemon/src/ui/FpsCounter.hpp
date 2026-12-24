#pragma once

/// Frames per second averaged over a short window, so the number on screen stays readable.
class FpsCounter
{
  public:
    static constexpr float kWindowSec = 0.5f;

    void Tick(float deltaTime)
    {
        if(deltaTime <= 0.f) return;
        mElapsed += deltaTime;
        ++mFrames;
        // The first frame shows a value right away instead of waiting for a full window.
        if(mFps > 0.f && mElapsed < kWindowSec) return;
        mFps = static_cast<float>(mFrames) / mElapsed;
        if(mElapsed >= kWindowSec)
        {
            mElapsed = 0.f;
            mFrames  = 0;
        }
    }

    [[nodiscard]] float Value() const { return mFps; }

  private:
    float mElapsed = 0.f;
    float mFps     = 0.f;
    int   mFrames  = 0;
};
