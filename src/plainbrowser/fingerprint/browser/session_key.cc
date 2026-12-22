// Copyright Plain Browser contributors. MPL-2.0.
#include "plainbrowser/fingerprint/browser/session_key.h"

#include <memory>
#include <string>
#include <utility>

#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/supports_user_data.h"

namespace plainbrowser::fingerprint {

namespace {

const void* const kSessionKeyUserDataKey = &kSessionKeyUserDataKey;

struct SessionKeyData : public base::SupportsUserData::Data {
  const std::string key = NewSessionKey();
};

}  // namespace

std::string NewSessionKey() {
  return base::HexEncode(base::RandBytesAsVector(16));
}

std::string SessionKeyFor(base::SupportsUserData& context) {
  auto* data =
      static_cast<SessionKeyData*>(context.GetUserData(kSessionKeyUserDataKey));
  if (!data) {
    auto created = std::make_unique<SessionKeyData>();
    data = created.get();
    context.SetUserData(kSessionKeyUserDataKey, std::move(created));
  }
  return data->key;
}

}  // namespace plainbrowser::fingerprint
