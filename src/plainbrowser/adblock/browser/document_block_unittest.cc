// Copyright Plain Browser contributors. MPL-2.0.
#include "plainbrowser/adblock/browser/document_block.h"

#include <string>

#include "base/feature_list.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace plainbrowser::adblock::document_block {
namespace {

bool Has(const std::string& html, const std::string& part) {
  return html.find(part) != std::string::npos;
}

// The kill switch is a documented command-line name: pin it.
TEST(DocumentBlockTest, KillSwitchNameAndDefault) {
  EXPECT_STREQ("PlainBrowserDocumentBlock", kPlainBrowserDocumentBlock.name);
  EXPECT_EQ(base::FEATURE_ENABLED_BY_DEFAULT,
            kPlainBrowserDocumentBlock.default_state);
  EXPECT_TRUE(base::FeatureList::IsEnabled(kPlainBrowserDocumentBlock));
}

TEST(DocumentBlockTest, ProceedNeedsEveryCondition) {
  const GURL url("https://blocked.test/p?q=1");
  EXPECT_TRUE(IsProceedFromBlockPage(true, true, true, url, url));
  // The fragment is not part of what was blocked.
  EXPECT_TRUE(IsProceedFromBlockPage(true, true, true,
                                     GURL("https://blocked.test/p?q=1#a"),
                                     url));
  // Browser-initiated (typed, reload, bookmark): blocked again.
  EXPECT_FALSE(IsProceedFromBlockPage(false, true, true, url, url));
  // A script, not a click.
  EXPECT_FALSE(IsProceedFromBlockPage(true, false, true, url, url));
  // The tab shows a normal page: a link there is not our block page.
  EXPECT_FALSE(IsProceedFromBlockPage(true, true, false, url, url));
  // Another URL than the one that was blocked.
  EXPECT_FALSE(IsProceedFromBlockPage(
      true, true, true, GURL("https://other.test/"), url));
  EXPECT_FALSE(IsProceedFromBlockPage(true, true, true, url, GURL()));
  EXPECT_FALSE(IsProceedFromBlockPage(true, true, true, GURL(), GURL()));
}

TEST(DocumentBlockTest, BlockPageNamesTheHostAndLinksToTheUrl) {
  const std::string html = BlockPageHtml(GURL("https://ads.example/x?a=1&b=2"));
  EXPECT_TRUE(Has(html, "<b>ads.example</b>"));
  EXPECT_TRUE(Has(html, "href=\"https://ads.example/x?a=1&amp;b=2\""));
  EXPECT_TRUE(Has(html, "This page was blocked"));
  EXPECT_TRUE(Has(html, "Strona została zablokowana"));
}

TEST(DocumentBlockTest, BlockPageEscapesTheUrl) {
  const std::string html = BlockPageHtml(
      GURL("https://evil.test/?x=\"><script>alert(1)</script>"));
  // Neither the URL's own escaping nor ours lets markup through. (The
  // template's own tags are not scripts.)
  EXPECT_FALSE(Has(html, "<script"));
  EXPECT_FALSE(Has(html, "alert(1)</"));
  EXPECT_TRUE(Has(html, "<b>evil.test</b>"));
}

}  // namespace
}  // namespace plainbrowser::adblock::document_block
