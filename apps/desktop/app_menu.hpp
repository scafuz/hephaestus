#pragma once

namespace hep::desktop {

// macOS: the standard menu bar (app menu with Quit, Edit, Window). Call after
// the message loop is initialised. Elsewhere it does nothing.
void installMenuBar();

} // namespace hep::desktop
