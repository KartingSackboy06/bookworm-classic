// Logs the flags of the game's loading state machine (called every 300 frames from Game::Run), so a stalled loading screen can be told
// apart from a slow one: LoadingScreen waits for mLoadLevelSuccess, which LoadLevelXML() sets, which waits for StartLoadingComplete, ...
#include <cstdio>
#include "zuma_log.h"
#include "GameApp.h"
#include "zuma_memtrack.h"

void zuma_log_game_state()
{
    ::GameApp* a = ::GameApp::gApp;
    if (!a) { ZLOG("[game] gApp is null\n"); return; }
    ZLOG("[game] loadingThreadStarted=%d completed=%d autoStart=%d loadLevelSuccess=%d startLoadingComplete=%d loaded=%d failed=%d cachedLoadState=%d shutdown=%d\n",
                 (int)a->mLoadingThreadStarted, (int)a->mLoadingThreadCompleted, (int)a->mAutoStartLoadingThread, (int)a->mLoadLevelSuccess,
                 (int)a->StartLoadingComplete, (int)a->mLoaded, (int)a->mLoadingFailed, (int)a->mCachedLoadState, (int)a->mShutdown);
}
