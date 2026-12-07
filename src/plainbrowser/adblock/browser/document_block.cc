// Copyright Plain Browser contributors. MPL-2.0.
#include "plainbrowser/adblock/browser/document_block.h"

#include "base/strings/escape.h"
#include "base/strings/strcat.h"

namespace plainbrowser::adblock {

// Feature name "PlainBrowserDocumentBlock" (derived from the identifier).
BASE_FEATURE(kPlainBrowserDocumentBlock, base::FEATURE_ENABLED_BY_DEFAULT);

namespace document_block {

bool IsProceedFromBlockPage(bool is_renderer_initiated,
                            bool has_user_gesture,
                            bool current_document_is_error_page,
                            const GURL& url,
                            const GURL& committed_url) {
  return is_renderer_initiated && has_user_gesture &&
         current_document_is_error_page && url.is_valid() &&
         url.EqualsIgnoringRef(committed_url);
}

std::string BlockPageHtml(const GURL& url) {
  const std::string host = base::EscapeForHTML(url.host());
  const std::string href = base::EscapeForHTML(url.spec());
  return base::StrCat({
      "<!doctype html><html><head><meta charset=\"utf-8\">"
      "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      "<title>Plain Browser</title><style>"
      ":root{color-scheme:light dark}"
      "body{font:16px/1.5 system-ui,sans-serif;margin:0;padding:12vh 24px;"
      "background:Canvas;color:CanvasText}"
      "main{max-width:34em;margin:0 auto}"
      "h1{font-size:1.4em;margin:0 0 .5em}"
      "a{color:LinkText}small{opacity:.75}p{margin:.8em 0}"
      "</style></head><body><main>"
      "<h1>This page was blocked</h1>"
      "<p>Plain Browser blocked <b>",
      host,
      "</b> because it is on a list of ad, tracking or harmful sites.</p>"
      "<p><a href=\"",
      href,
      "\">Proceed anyway</a></p>"
      "<p><small>To stop blocking this site, turn the shield off for it "
      "(shield button in the toolbar) and reload.</small></p>"
      "<hr>"
      "<h1>Strona została zablokowana</h1>"
      "<p>Plain Browser zablokował <b>",
      host,
      "</b>, bo znajduje się na liście stron z reklamami, śledzeniem lub "
      "szkodliwych.</p>"
      "<p><a href=\"",
      href,
      "\">Mimo to otwórz</a></p>"
      "<p><small>Aby przestać blokować tę stronę, wyłącz dla niej tarczę "
      "(przycisk tarczy na pasku narzędzi) i odśwież.</small></p>"
      "</main></body></html>"});
}

}  // namespace document_block
}  // namespace plainbrowser::adblock
