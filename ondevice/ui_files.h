// Menus for a PlayStation controller without Kinect: makes changed copies of a few of the game's files from the player's own
// disc, to be laid over it with title.game_vfs_overlay.
#pragma once
#include <string>

namespace eden {

/**
 * Writes the changed files. Those that are there and right are left alone.
 *
 * @param disc The disc image, or a folder with its files.
 * @param out The folder for them, created when missing.
 * @return Empty, or what went wrong. The game works without the files too, with its own pictures.
 */
std::string MakeUiFiles(const std::string& disc, const std::string& out);

}  // namespace eden
