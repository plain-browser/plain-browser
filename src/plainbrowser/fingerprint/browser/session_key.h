// Copyright Plain Browser contributors. MPL-2.0.
#ifndef PLAINBROWSER_FINGERPRINT_BROWSER_SESSION_KEY_H_
#define PLAINBROWSER_FINGERPRINT_BROWSER_SESSION_KEY_H_

#include <string>

namespace base {
class SupportsUserData;
}

namespace plainbrowser::fingerprint {

// 128 random bits as hex.
std::string NewSessionKey();

// The key the fingerprint seeds of `context` (a content::BrowserContext; typed
// as its base class so that unit tests need no //content) derive from. Made on
// first use, kept with the context and never written to disk. Each profile has
// its own, and so has a private window: its off-the-record context is an object
// of its own that goes away with the last private window. A site therefore sees
// different noise in two profiles, in a private window and after a restart, and
// cannot link them by it. UI thread.
std::string SessionKeyFor(base::SupportsUserData& context);

}  // namespace plainbrowser::fingerprint

#endif  // PLAINBROWSER_FINGERPRINT_BROWSER_SESSION_KEY_H_
