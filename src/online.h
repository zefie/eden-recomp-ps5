// Leaderboards on a server of our own, see online.cpp.
#pragma once
#include <rex/ppc/hook.h>

/** Called every frame. Starts the leaderboards once, when EDEN_ONLINE_FOLDER is set. */
void EdenOnlineFrame(u8* base);
