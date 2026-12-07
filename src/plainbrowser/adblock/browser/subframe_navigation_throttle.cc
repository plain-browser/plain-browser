// Copyright Plain Browser contributors. MPL-2.0.
#include "plainbrowser/adblock/browser/subframe_navigation_throttle.h"

#include <memory>
#include <optional>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/task/bind_post_task.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "plainbrowser/adblock/browser/ad_block_service.h"
#include "plainbrowser/adblock/browser/adblock_filter_impl.h"
#include "plainbrowser/adblock/browser/document_block.h"
#include "plainbrowser/adblock/browser/engine_launcher.h"
#include "plainbrowser/adblock/browser/renderer_interfaces.h"
#include "plainbrowser/shields/browser/shields_service.h"
#include "plainbrowser/shields/common/site_util.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace plainbrowser::adblock {

namespace {

// The document that asked for the frame: the initiator when it is a real
// origin, else (browser-initiated, e.g. a restored session, or a sandboxed
// opaque initiator) the parent frame, so `$third-party` still compares the
// frame with the page that embeds it.
GURL SourceUrlFor(const std::optional<url::Origin>& initiator,
                  content::RenderFrameHost* parent) {
  if (initiator && !initiator->opaque()) {
    return initiator->GetURL();
  }
  return parent->GetLastCommittedOrigin().GetURL();
}

}  // namespace

// static
void SubframeNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  if (!base::FeatureList::IsEnabled(kPlainBrowserAdblock)) {
    return;
  }
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if (handle.IsInMainFrame()) {
    if (!base::FeatureList::IsEnabled(kPlainBrowserDocumentBlock)) {
      return;
    }
  } else if (!handle.GetParentFrame()) {
    return;
  }
  EnsureEngineLauncher();
  registry.AddThrottle(std::make_unique<SubframeNavigationThrottle>(registry));
}

SubframeNavigationThrottle::SubframeNavigationThrottle(
    content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

SubframeNavigationThrottle::~SubframeNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
SubframeNavigationThrottle::WillStartRequest() {
  return Check();
}

content::NavigationThrottle::ThrottleCheckResult
SubframeNavigationThrottle::WillRedirectRequest() {
  return Check();
}

const char* SubframeNavigationThrottle::GetNameForLogging() {
  return "PlainBrowserSubframeNavigationThrottle";
}

content::NavigationThrottle::ThrottleCheckResult
SubframeNavigationThrottle::Check() {
  content::NavigationHandle* handle = navigation_handle();
  const GURL& url = handle->GetURL();
  AdBlockService* service = AdBlockService::GetInstance();
  if (!url.SchemeIsHTTPOrHTTPS() || !service->blocking_enabled()) {
    return PROCEED;
  }
  if (handle->IsInMainFrame()) {
    return CheckMainFrame(url, service);
  }
  content::RenderFrameHost* parent = handle->GetParentFrame();
  if (!parent) {
    return PROCEED;
  }
  // The page's top-level origin, like the renderer throttle's and the
  // WebSocket filter's: the per-site exception list is keyed by it.
  const GURL top_level_url =
      parent->GetOutermostMainFrame()->GetLastCommittedOrigin().GetURL();
  if (shields::ShieldsService::GetInstance()->IsExcepted(
          shields::SiteFor(top_level_url))) {
    return PROCEED;
  }
  const GURL source_url = SourceUrlFor(handle->GetInitiatorOrigin(), parent);
  decided_ = false;
  failsafe_timer_.Start(
      FROM_HERE, kDecisionTimeout,
      base::BindOnce(&SubframeNavigationThrottle::OnDecision,
                     base::Unretained(this), false));
  // The requesting frame for the per-tab counter is the embedding one. The
  // service lives on its own sequence and answers false when the engine is not
  // there; the answer comes back here.
  service->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &DecideRequest, url, source_url, "sub_frame", top_level_url,
          parent->GetProcess()->GetDeprecatedID(),
          std::make_optional(parent->GetFrameToken()),
          base::BindPostTaskToCurrentDefault(base::BindOnce(
              &SubframeNavigationThrottle::OnDecision,
              weak_factory_.GetWeakPtr()))));
  return DEFER;
}

content::NavigationThrottle::ThrottleCheckResult
SubframeNavigationThrottle::CheckMainFrame(const GURL& url,
                                           AdBlockService* service) {
  content::NavigationHandle* handle = navigation_handle();
  content::WebContents* web_contents = handle->GetWebContents();
  if (!web_contents || proceeded_) {
    return PROCEED;
  }
  content::RenderFrameHost* current = web_contents->GetPrimaryMainFrame();
  if (document_block::IsProceedFromBlockPage(
          handle->IsRendererInitiated(), handle->HasUserGesture(),
          current->IsErrorDocument(), url,
          web_contents->GetLastCommittedURL())) {
    proceeded_ = true;
    return PROCEED;
  }
  // The per-site exception is keyed by the site the tab is going to, like the
  // parameter stripping of a main-frame navigation.
  if (shields::ShieldsService::GetInstance()->IsExcepted(
          shields::SiteFor(url))) {
    return PROCEED;
  }
  decided_ = false;
  failsafe_timer_.Start(
      FROM_HERE, kDecisionTimeout,
      base::BindOnce(&SubframeNavigationThrottle::OnDecision,
                     base::Unretained(this), false));
  // The document is its own source and top-level page. The process is the one
  // of the page the user is leaving (for the log's profile); no frame token,
  // so the block is not counted against that page's tab counter.
  service->task_runner()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &DecideRequest, url, /*source_url=*/url, "main_frame",
          /*top_level_url=*/url, current->GetProcess()->GetDeprecatedID(),
          std::optional<blink::LocalFrameToken>(),
          base::BindPostTaskToCurrentDefault(base::BindOnce(
              &SubframeNavigationThrottle::OnDecision,
              weak_factory_.GetWeakPtr()))));
  return DEFER;
}

void SubframeNavigationThrottle::OnDecision(bool block) {
  if (decided_) {
    return;  // The answer and the fail-open timer can both fire; act once.
  }
  decided_ = true;
  failsafe_timer_.Stop();
  if (block) {
    content::NavigationHandle* handle = navigation_handle();
    if (handle->IsInMainFrame()) {
      CancelDeferredNavigation(ThrottleCheckResult(
          BLOCK_REQUEST, net::ERR_BLOCKED_BY_CLIENT,
          document_block::BlockPageHtml(handle->GetURL())));
      return;
    }
    CancelDeferredNavigation(
        ThrottleCheckResult(CANCEL, net::ERR_BLOCKED_BY_CLIENT));
    return;
  }
  Resume();
}

}  // namespace plainbrowser::adblock
