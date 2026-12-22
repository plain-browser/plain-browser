// Copyright Plain Browser contributors. MPL-2.0.
#ifndef PLAINBROWSER_FINGERPRINT_BROWSER_RENDERER_SWITCHES_H_
#define PLAINBROWSER_FINGERPRINT_BROWSER_RENDERER_SWITCHES_H_

namespace base {
class CommandLine;
}

namespace plainbrowser::fingerprint {

// Called from ChromeContentBrowserClient::AppendExtraCommandLineSwitches for
// renderer processes (patches/80-fingerprint). Passes the session key of
// the process's BrowserContext (session_key.h: one random value per profile and
// browser run, another for each private session), forwards the
// browser's --fingerprint-exceptions switch, and passes the per-site exception
// list of the profile the process belongs to (`child_process_id` is the
// renderer's RenderProcessHost id) as --plainbrowser-shields-exceptions: the
// initial value of the renderer's ShieldsConfig list, which later changes of
// the pref replace over mojom::ShieldsConfig.
void AppendRendererCommandLineSwitches(base::CommandLine* command_line,
                                       int child_process_id);

}  // namespace plainbrowser::fingerprint

#endif  // PLAINBROWSER_FINGERPRINT_BROWSER_RENDERER_SWITCHES_H_
