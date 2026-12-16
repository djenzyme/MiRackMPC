#pragma once
// MPC build helpers (only compiled with MPC=1).
#include <string>
#include <functional>

namespace rack {

/** A folder under the user folder (MIRACK_USER), created if missing. */
std::string mpcUserDir(const std::string &sub);
/** "<dir>/<stem> 001.<ext>", the first number not yet taken. */
std::string mpcUniquePath(const std::string &dir, std::string stem, const std::string &ext);
/** Pop up a touch-friendly list of the .<ext> files in dir, newest first. */
void mpcFileMenu(const std::string &title, const std::string &dir, const std::string &ext, std::function<void(std::string)> onPick);
/** Hook up pinch zoom; call after the window exists. */
void mpcWindowInit();

} // namespace rack
