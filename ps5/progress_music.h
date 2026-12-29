// Plays the music of the first start until the engine needs the sound output and the controller.
#pragma once
#include "stage_loop.h"

namespace eden {

/** Plays in a thread of its own, where Square turns the sound off and on. Without a sound output nothing happens. */
void PlayMusic(StageLoops loops);
/** The loop to go to within 4 seconds, on the beat. */
void SetMusicLoop(size_t loop);
/** Fades out and gives the output and the controller back. */
void StopMusic();

}  // namespace eden
