#pragma once

/** Shows zefie's logo over the game, with its sound. Does nothing if it was started before. */
void LogoStart();
/** Whether it is still on screen. Always false before LogoStart. */
bool LogoPlays();
/** Ends it at once. */
void LogoStop();
/** Draws the current picture. Call it for every painted frame, also without a logo: it frees the picture at the end. */
void LogoDraw();
