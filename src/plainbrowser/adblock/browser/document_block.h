// Copyright Plain Browser contributors. MPL-2.0.
#ifndef PLAINBROWSER_ADBLOCK_BROWSER_DOCUMENT_BLOCK_H_
#define PLAINBROWSER_ADBLOCK_BROWSER_DOCUMENT_BLOCK_H_

#include <string>

#include "base/feature_list.h"
#include "url/gurl.h"

namespace plainbrowser::adblock {

// Kill switch for blocking main-frame navigations:
// --disable-features=PlainBrowserDocumentBlock. Also off when
// PlainBrowserAdblock is disabled (same engine, same lists).
BASE_DECLARE_FEATURE(kPlainBrowserDocumentBlock);

namespace document_block {

// Decision logic and page of the main-frame part of
// SubframeNavigationThrottle, kept free of content::NavigationHandle so it can
// be unit-tested.

// Whether the user clicked "proceed" on our block page: a renderer-initiated
// navigation with a user gesture, to the very URL of the tab's current
// document, while that document is an error page (a blocked navigation
// commits as one, under the blocked URL). The block page is Chromium's own
// error document and holds no foreign script, and "reload" on an error page is
// browser-initiated, so a web page cannot produce this combination.
bool IsProceedFromBlockPage(bool is_renderer_initiated,
                            bool has_user_gesture,
                            bool current_document_is_error_page,
                            const GURL& url,
                            const GURL& committed_url);

// The page shown instead of a blocked document (English, then Polish): the
// host, a link that proceeds (IsProceedFromBlockPage) and where to turn the
// protections off for the site. The URL is HTML-escaped.
std::string BlockPageHtml(const GURL& url);

}  // namespace document_block
}  // namespace plainbrowser::adblock

#endif  // PLAINBROWSER_ADBLOCK_BROWSER_DOCUMENT_BLOCK_H_
