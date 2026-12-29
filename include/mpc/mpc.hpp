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
/** Ask for a file name (USB keyboard; a free numbered name is filled in, so Save alone is enough).
onSave writes the file and returns false if that failed; the box then stays open and says so. */
void mpcSaveDialog(const std::string &title, const std::string &dir, const std::string &stem, const std::string &ext, std::function<bool(std::string)> onSave);
/** Show a short message at the bottom of the screen for a few seconds. */
void mpcToast(const std::string &text);
/** Hook up pinch zoom; call after the window exists. */
void mpcWindowInit();

} // namespace rack
