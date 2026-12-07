<# End-to-end adblock test for a Plain Browser package (run on the Windows build VM).
   Serves six hostnames from a local HTTP server (chrome --host-resolver-rules maps them to 127.0.0.1, so
   DNS filters such as Pi-hole cannot interfere) and loads a page that fetches one URL from each:
   four known ad/tracker hosts (EasyList rules) and two controls. The result is read from the tab title
   over the remote-debugging port. Run once with the filter on and once with --disable-features=PlainBrowserAdblock.
   Expected ON: ad_* error, never reach the server; ctl_* allowed. Expected OFF: all six allowed, none hang.
   WebSockets (patches/20-hooks/0002, adblock/browser/websocket_filter): ws_duckdns (EasyPrivacy
   ||duckdns.org^$third-party,websocket; a rule with a path such as ||neowin.net/ws/ does not match a URL with a port)
   and ws_control are opened too. The local server (scripts\test-http-ws-server.py) accepts a handshake. The browser
   decides before it opens a socket. Expected ON: ws_duckdns=error AND no `GET /ws/chat` in the server log, ws_control=open
   with `GET /ws`. Expected OFF_killswitch: both open, both in the log.
   Frame documents and redirects (adblock/browser/subframe_navigation_throttle, renderer throttle): the page loads an
   <iframe> whose document is on a blocked host (fr_adnxs: /pb-iframe-ad.html) and fetches an allowed URL that
   redirects (scripts\test-http-ws-server.py /redirect?to=) to a blocked host (rd_adnxs: /pb-redirect-target.js).
   Expected ON: rd_adnxs=error and neither path in the server log. Expected OFF_killswitch: rd_adnxs allowed and both
   paths in the log.
   Main-frame navigations (adblock/browser/subframe_navigation_throttle, document_block): after the result, three more
   tabs are opened over the debugging port, each on a page that sets its own title. doc_document is a host EasyList
   blocks with `||0i0i0i0.com^$document`, doc_plain one with a plain hostname rule (`||0019x.com^`), doc_control an
   allowed host. A blocked navigation shows our block page (title "Plain Browser"), a loaded one the page's own title.
   Expected ON: doc_document=blocked, doc_plain=blocked, doc_control=loaded and neither blocked page in the server log.
   OFF_killswitch and OFF_documentblock (feature PlainBrowserDocumentBlock disabled; ad_* are still blocked there): all loaded.
   Workers (fingerprint protection): the page is served over http (file:// pages are never protected) and also
   starts a blob: Worker; pg_* and wk_* are hardwareConcurrency and the pixel sum of an OffscreenCanvas/canvas fill.
   Expected ON: wk_hwc = pg_hwc in {2,4,8}, wk_cv = pg_cv (both noised, not 218880). OFF_fingerprint (feature
   PlainBrowserFingerprintProtection disabled): the machine's real core count and wk_cv = pg_cv = 218880.
   Usage: powershell -File scripts\test-adblock.ps1 [-Zip <package.zip> | -ExePath <path to chrome.exe, e.g. out\Default>] #>
param([string]$Zip = "C:\dw-build\ucw\build\PlainBrowser_0.1.0-alpha.1_x64.zip", [string]$ExePath = "")
$ErrorActionPreference = "Continue"
Get-Process chrome,python -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "C:\dw-test*" -or $_.Path -like "C:\dw-build\ucw\build\src\out\*" -or $_.Name -eq "python" } | Stop-Process -Force -ErrorAction SilentlyContinue
Remove-Item C:\dw-test3 -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory C:\dw-test3\srv | Out-Null
if ($ExePath) {
  $exe = Get-Item $ExePath
} else {
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  [IO.Compression.ZipFile]::ExtractToDirectory($Zip, "C:\dw-test3")
  $exe = Get-ChildItem C:\dw-test3 -Recurse -Filter chrome.exe | Select-Object -First 1
}
$exeDir = (Split-Path $exe.FullName) + "\*"
$py = (Get-ChildItem "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" | Select-Object -First 1).FullName
if (-not $py) { $py = (Get-Command python -ErrorAction SilentlyContinue).Source }   # a CI runner has no per-user Python
Set-Content C:\dw-test3\srv\index.html "ok"
foreach ($d in "document","plain","control") { Set-Content "C:\dw-test3\srv\pb-doc-$d.html" "<html><head><title>PB-DOC-LOADED-$d</title></head><body>$d</body></html>" }
@'
<html><head><title>pending</title></head><body><script>
async function t(u){ const c = new AbortController(); const id = setTimeout(() => c.abort(), 6000); const t0 = performance.now();
  try { await fetch(u,{mode:"no-cors",signal:c.signal}); clearTimeout(id); return "allowed(" + Math.round(performance.now()-t0) + "ms)"; }
  catch(e) { clearTimeout(id); return e.name === "AbortError" ? "TIMEOUT" : "error"; } }
function w(u){ return new Promise(res => { let done = false; const fin = v => { if (!done) { done = true; res(v); } };
  try { const s = new WebSocket(u); s.onopen = () => { s.close(); fin("open"); }; s.onerror = () => fin("error"); s.onclose = () => fin("error"); setTimeout(() => fin("TIMEOUT"), 6000); }
  catch(e) { fin("exception"); } }); }
(async () => {
  const tests = {
    ad_adnxs: "http://ib.adnxs.com:8000/ttj",
    ad_criteo: "http://static.criteo.net:8000/js/ld/publishertag.js",
    ad_scorecard: "http://sb.scorecardresearch.com:8000/beacon.js",
    ad_pubmatic: "http://ads.pubmatic.com:8000/AdServer/js/showad.js",
    ctl_example_com: "http://example.com:8000/index.html",
    ctl_example_org: "http://example.org:8000/index.html"
  };
  const out = [];
  for (const k in tests) out.push(k + "=" + await t(tests[k]));
  const wkr = await new Promise(res => { try {
    const wsrc = "const c=new OffscreenCanvas(16,16);const x=c.getContext('2d');x.fillStyle='#c8c8c8';x.fillRect(0,0,16,16);const d=x.getImageData(0,0,16,16).data;let s=0;for(let i=0;i<d.length;i++)s+=d[i];postMessage({hwc:navigator.hardwareConcurrency,cv:s,origin:self.origin});";
    const w = new Worker(URL.createObjectURL(new Blob([wsrc]))); w.onmessage = e => res(e.data); w.onerror = () => res({err:"error"}); setTimeout(() => res({err:"timeout"}), 6000);
  } catch (e) { res({err:String(e)}); } });
  const cv = document.createElement("canvas"); cv.width = 16; cv.height = 16; const cx = cv.getContext("2d"); cx.fillStyle = "#c8c8c8"; cx.fillRect(0,0,16,16);
  const pd = cx.getImageData(0,0,16,16).data; let ps = 0; for (let i = 0; i < pd.length; i++) ps += pd[i];
  out.push("pg_hwc=" + navigator.hardwareConcurrency, "pg_cv=" + ps, "wk_hwc=" + wkr.hwc, "wk_cv=" + wkr.cv, "wk_origin=" + wkr.origin, "wk_err=" + (wkr.err || "none"));
  out.push("rd_adnxs=" + await t("http://example.com:8000/redirect?to=" + encodeURIComponent("http://ib.adnxs.com:8000/pb-redirect-target.js")));
  const fr = document.createElement("iframe"); fr.src = "http://ib.adnxs.com:8000/pb-iframe-ad.html"; document.body.appendChild(fr);
  await new Promise(res => setTimeout(res, 2500));
  out.push("fr_adnxs=requested");
  out.push("ws_duckdns=" + await w("ws://pb-test.duckdns.org:8000/ws/chat"));
  out.push("ws_control=" + await w("ws://example.com:8000/ws"));
  document.title = "RESULT " + out.join(" ");
})();
</script></body></html>
'@ | Set-Content C:\dw-test3\srv\t.html -Encoding utf8
$rules = "MAP 0i0i0i0.com 127.0.0.1, MAP 0019x.com 127.0.0.1, MAP ib.adnxs.com 127.0.0.1, MAP static.criteo.net 127.0.0.1, MAP sb.scorecardresearch.com 127.0.0.1, MAP ads.pubmatic.com 127.0.0.1, MAP example.com 127.0.0.1, MAP example.org 127.0.0.1, MAP pb-test.duckdns.org 127.0.0.1"
# Opens a new tab on $url over the debugging port and says whether the page loaded or our block page took its place.
function DocTab($port, $url) {
  try { $t = Invoke-RestMethod -Method Put "http://127.0.0.1:$port/json/new?$url" -TimeoutSec 5 } catch { return "(no tab)" }
  Start-Sleep 4
  try { $x = (Invoke-RestMethod "http://127.0.0.1:$port/json/list" -TimeoutSec 3) | Where-Object { $_.id -eq $t.id } | Select-Object -First 1 } catch { return "(no answer)" }
  if ($x.title -like "PB-DOC-LOADED*") { "loaded" } elseif ($x.title -eq "Plain Browser") { "blocked" } else { "other(" + $x.title + ")" }
}
function Run($extra, $tag, $port) {
  $log = "C:\dw-test3\srv_$tag.log"
  $srv = Start-Process -FilePath $py -ArgumentList @((Join-Path $PSScriptRoot "test-http-ws-server.py"),"8000","C:\dw-test3\srv") -PassThru -WindowStyle Hidden -RedirectStandardError $log
  Start-Sleep 2
  $ud = "C:\dw-test3\p_$tag"
  $a = @("--headless=new","--disable-gpu","--user-data-dir=$ud","--remote-debugging-port=$port",("--host-resolver-rules=" + [char]34 + $rules + [char]34)) + $extra + @("http://example.org:8000/t.html")
  $p = Start-Process -FilePath $exe.FullName -ArgumentList $a -PassThru -RedirectStandardError "C:\dw-test3\e_$tag.txt"
  $title = "(no answer)"
  for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Seconds 2
    try { $j = Invoke-RestMethod "http://127.0.0.1:$port/json/list" -TimeoutSec 3; $t = ($j | Where-Object { $_.type -eq "page" } | Select-Object -First 1).title; $title = $t; if ($t -like "RESULT*") { break } } catch { }
  }
  $docs = "doc_document=" + (DocTab $port "http://0i0i0i0.com:8000/pb-doc-document.html") + " doc_plain=" + (DocTab $port "http://0019x.com:8000/pb-doc-plain.html") + " doc_control=" + (DocTab $port "http://example.com:8000/pb-doc-control.html")
  Get-Process chrome -ErrorAction SilentlyContinue | Where-Object { $_.Path -like $exeDir } | Stop-Process -Force -ErrorAction SilentlyContinue
  Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue
  Start-Sleep 1
  $seen = (Get-Content $log -ErrorAction SilentlyContinue | Out-String)
  "[$tag] frame document requested: " + ($seen -match "GET /pb-iframe-ad.html") + ", redirect target requested: " + ($seen -match "GET /pb-redirect-target.js")
  "[$tag] $title"
  "[$tag] $docs, blocked pages requested: " + ($seen -match "GET /pb-doc-document.html" -or $seen -match "GET /pb-doc-plain.html")
  "   server received: " + ((Get-Content $log -ErrorAction SilentlyContinue | Select-String "GET" | ForEach-Object { ($_.Line -split '"')[1] }) -join " | ")
}
Run @() "ON" 9351
Run @("--disable-features=PlainBrowserAdblock") "OFF_killswitch" 9352
Run @("--disable-features=PlainBrowserFingerprintProtection") "OFF_fingerprint" 9353
Run @("--disable-features=PlainBrowserDocumentBlock") "OFF_documentblock" 9354
"DONE"
