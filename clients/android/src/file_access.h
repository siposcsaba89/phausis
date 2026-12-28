#pragma once

namespace android_app
{
/// Explains why the permission for all files is needed and opens the page for it. Returns when the user has come back, with or
/// without it. Does nothing when it is there already.
void askForFileAccess();
}
