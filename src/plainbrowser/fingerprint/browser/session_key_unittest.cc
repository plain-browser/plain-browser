// Copyright Plain Browser contributors. MPL-2.0.
#include "plainbrowser/fingerprint/browser/session_key.h"

#include <string>

#include "base/supports_user_data.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace plainbrowser::fingerprint {
namespace {

// Stands in for a content::BrowserContext.
class FakeContext : public base::SupportsUserData {};

TEST(SessionKeyTest, StableForOneContext) {
  FakeContext context;
  const std::string key = SessionKeyFor(context);
  EXPECT_EQ(32u, key.size());
  EXPECT_EQ(key, SessionKeyFor(context));
}

// A second profile, or the off-the-record context of a private window.
TEST(SessionKeyTest, DifferentForAnotherContext) {
  FakeContext profile;
  FakeContext private_window;
  EXPECT_NE(SessionKeyFor(profile), SessionKeyFor(private_window));
}

TEST(SessionKeyTest, NewKeysDiffer) {
  EXPECT_NE(NewSessionKey(), NewSessionKey());
}

}  // namespace
}  // namespace plainbrowser::fingerprint
