// ============================================================================
// File: main.cpp
// Description: SPACEWAR entry point. Runs the Game loop; Game owns the
//              player and all gameplay audio.
// ============================================================================

#include "raylib.h"
#include "Game.h"

int main()
{
    constexpr int screenWidth = 1280;
    constexpr int screenHeight = 720;

    // 1. Initialize window + audio device once. Game/Player load their
    //    permanent sound resources during construction.
    InitWindow(screenWidth, screenHeight, "SPACEWAR");
    // ESC is reserved for pause/menu input — it must not close the window.
    // Quitting is handled by the Main Menu QUIT option / window close button.
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    InitAudioDevice();

    // Game lives in this scope so its destructor releases textures and all
    // loaded audio while the graphics/audio devices are still open.
    {
        // 2. Create Game object and initialize
        Game game(screenWidth, screenHeight);
        game.Init();

        // 3. Main game loop
        while (!WindowShouldClose())
        {
            const float dt = GetFrameTime();
            game.Update(dt);
            game.Draw();
        }
    }

    // 4. Shutdown
    CloseWindow();
    CloseAudioDevice();
    return 0;
}
