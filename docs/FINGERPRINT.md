# Fingerprint protection

Status 2026-10-26: builds on Chromium 156 and verified headless on the build VM with `scripts/test-privacy.ps1`:
`hardwareConcurrency` 2 instead of 12, generic WebGL renderer string, native-looking `toString`; a site from the
compatibility list (mbank.pl) sees the real values; the kill switch restores everything.

## What it does
`src/plainbrowser/fingerprint` injects `renderer/fingerprint_script.js` into the main world of every document, from
`FingerprintAgent::DidCreateScriptContext`, before any page script runs. The script wraps a few APIs with
deterministic noise:

| Surface | Change |
|---|---|
| 2D canvas readback (`getImageData`, `toDataURL`, `toBlob`, `convertToBlob`) | low bit of one channel flipped in about 3 % of pixels; same input gives the same output within a session |
| WebGL `UNMASKED_VENDOR_WEBGL` / `UNMASKED_RENDERER_WEBGL` | one common Intel/ANGLE string for everyone (bucketing, not noise) |
| Web Audio (`getChannelData`, `copyFromChannel`, `AnalyserNode.get*Data`) | values scaled by a per-site factor in [0.99, 1) |
| `navigator.hardwareConcurrency`, `navigator.deviceMemory` | rounded down to 2, 4 or 8 |

The seed is `FastHash(session_key + "|" + top-level site)`. The browser process draws a 128-bit session key for
each profile once per run, and another for each private session (`fingerprint/browser/session_key.cc`, kept with the
`BrowserContext`), and passes it to that profile's renderers on the command line
(`--plainbrowser-fingerprint-session-key`, `fingerprint/browser/renderer_switches.cc`). One site sees the same values in
every tab of a profile for the whole session; two sites, two profiles, or a normal and a private window see different
values, and a restart (or closing the last private window) changes them. The site is the eTLD+1 of the top-level frame, so an embedded
tracker frame sees the noise of the page it is on, not its own.

Wrappers report `[native code]` from `Function.prototype.toString` and keep the original `name` and `length`.

## Compatibility exceptions
Some sites need a stable device fingerprint to work: they use it for fraud detection or strong customer
authentication, and a fingerprint that changes every session triggers extra verification or blocks the login.
Online banking and payment services are the typical example. Sites on the compatibility list get no script at all:
- built-in list in `renderer/fingerprint_exceptions.cc` (today: Polish banks, BLIK, Przelewy24, PayU, PayPal,
  Revolut, Wise; any site with the same problem belongs there);
- `--fingerprint-exceptions=mbank.pl,example.com` (eTLD+1, comma-separated) is forwarded to renderers;
- **the user's per-site exception list** (profile pref `plainbrowser.shields.exceptions`, edited with the toggle in
  the toolbar bubble; the same list turns off ad blocking and tracking-parameter stripping for the site, see
  [ADBLOCK.md](ADBLOCK.md), "UI and per-site exceptions"). The renderer needs the list synchronously (the script is
  injected when the document's script context is created), so the browser pushes it into every renderer process
  over `shields.mojom.ShieldsConfig` when the process starts and again on every change
  (`//plainbrowser/shields/renderer/shields_config_impl.*`); a new renderer gets the list at creation as
  `--plainbrowser-shields-exceptions` (`browser/renderer_switches.cc`), only as the initial value that the first
  push replaces (a list merged into `--fingerprint-exceptions` would stay for the life of the process, so a site
  could never be un-excepted in a running renderer). The bubble reloads the tab after a change, so the next
  document already sees the new state.

Which list matched does not matter: `IsExceptedSite(site)` checks the three in that order.

Kill switch: `--disable-features=PlainBrowserFingerprintProtection`.

## Limits
- Page-world JavaScript overrides are easier to detect than Blink-level changes (Brave's approach). A determined
  script can snapshot a pristine iframe early or compare timing. This slice buys protection against the common
  fingerprinting libraries at near-zero rebase cost; Blink patches for canvas and audio are the next step if needed.
- Workers (merged, shipped since 0.2.2-beta.2; built and checked 2026-11-10 with `scripts/test-adblock.ps1`: a blob worker and its page report the same `hardwareConcurrency` bucket and the same noised OffscreenCanvas pixel sum, the real 12 cores and the unmodified sum with the feature off): the same script runs in dedicated, shared and
  service workers, from `ChromeContentRendererClient::DidInitializeWorkerContextOnWorkerThread` (a new override,
  `patches/20-hooks/0001`; chrome does not override it) before the worker's script. It covers `WorkerNavigator`
  (`hardwareConcurrency`, `deviceMemory`), `OffscreenCanvas` readback and WebGL strings in workers, so a page and its
  worker report the same values. The hook gets no frame, so the seed uses the site of the worker's own origin
  (`self.origin`, read by the agent before anything of the worker runs): for a worker started by a top-level page that
  is the page's site; **a worker started by a third-party iframe gets its own site's noise, not the embedding page's**,
  so it differs from its iframe (a Blink change would fix it). `data:` workers (opaque origin) get nothing. The Node test
  runs the script in a worker-like scope and checks that page and worker agree.
- Not covered: worklets (`AudioWorkletGlobalScope`), WebGL `readPixels`, fonts, screen size, `navigator.plugins`.
- UI: the toolbar bubble toggles a site, and "Sites with protections off" on `chrome://settings/privacy` lists,
  adds and removes them (`patches/60-ui/0009`). The built-in compatibility list cannot be edited from the UI.

## Wiring
- No patch of its own: `patches/20-hooks` calls `//plainbrowser/hooks` (`renderer_hooks.cc`, `browser_hooks.cc`), which
  creates `FingerprintAgent` in `ChromeContentRendererClient::RenderFrameCreated` (next to the adblock cosmetic
  agent) and calls `AppendRendererCommandLineSwitches` from
  `ChromeContentBrowserClient::AppendExtraCommandLineSwitches` (it gets the renderer's process id to find its
  profile's exception list).
- The renderer's `ShieldsConfig` receiver is exposed by `hooks::ExposeInterfacesToBrowser`; the browser binds it per
  renderer process in `hooks::ExposeInterfacesToRenderer`.
- `patches/00-build/0001-gn-deps.patch`: `//plainbrowser:browser` and `//plainbrowser:renderer` groups.
- `renderer/embed_text.py` turns the `.js` into a C++ constant at build time (GN action).

## Test
```bash
node src/plainbrowser/fingerprint/renderer/fingerprint_script_test.js src/plainbrowser/fingerprint/renderer/fingerprint_script.js
```
The Node harness (stubbed `navigator`, canvas, audio and WebGL) checks determinism per seed, difference between
seeds, that only low bits change in few pixels, native-looking `toString`, and single application of the audio
factor. In the browser: `scripts/test-privacy.ps1` on the build VM (headless, see its header for the expected output), or open
`https://browserleaks.com/canvas` in two tabs (same hash) and after a restart (different hash); open a site from
the compatibility list, for example a bank (hash equals a stock ungoogled-chromium). `navigator.deviceMemory` only exists in secure contexts, so
an http:// test page cannot show it.
