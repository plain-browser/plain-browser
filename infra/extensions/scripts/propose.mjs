#!/usr/bin/env node
// Copyright Plain Browser contributors. MPL-2.0.
// Moves pins.json to the latest upstream release of each extension and prints what changed, as Markdown. Nothing is
// signed or published here: build.mjs builds what pins.json names.
//
//   node scripts/propose.mjs [--only slug,...] [--summary FILE] [--min-age-days N] [--auto-out FILE --full-out FILE]
//
// Without --auto-out/--full-out it rewrites pins.json with every move (for a person to review). With them, pins.json
// is left alone and two files are written: --full-out has every move, --auto-out only the moves that
// classifyChange() allows to go out without review (the scheduled workflow commits that one to main and holds the rest
// for a pull request). A move that needs no review but whose release is younger than --min-age-days (default
// MIN_AGE_DAYS, extensions.mjs) is in neither: a later run takes it. Only the latest release counts: while it waits, an
// older one is not taken instead, since it may be the bad release that the latest one repairs. An urgent fix goes out
// by hand: `node scripts/propose.mjs --min-age-days 0`, review, commit.

// An extension whose release cannot be fetched or does not pass the manifest checks keeps its pin. Exit status 0
// whether or not pins.json changed (the caller looks at the file), 1 when nothing could be checked at all.
import { writeFileSync } from "node:fs";
import { parseArgs } from "node:util";
import { classifyChange, compareVersions, guardedOf, MIN_AGE_DAYS, permissionsOf, repack, SOURCES, waitingUntil } from "./extensions.mjs";
import { fetchUpstream, PINS_FILE, readPins, sha256 } from "./upstream.mjs";

const { values: args } = parseArgs({ options: { only: { type: "string" }, summary: { type: "string" }, "min-age-days": { type: "string", default: String(MIN_AGE_DAYS) }, "auto-out": { type: "string" }, "full-out": { type: "string" } } });
const slugs = args.only ? args.only.split(",") : Object.keys(SOURCES);
for (const s of slugs) if (!(s in SOURCES)) throw new Error(`unknown slug ${s}`);

const minAgeDays = Number(args["min-age-days"]);
if (!args["min-age-days"].trim() || !(minAgeDays >= 0)) throw new Error("--min-age-days must be a number, 0 or more");

const pins = readPins();
const autoPins = structuredClone(pins);
const lines = [];
let failed = 0;
for (const slug of slugs) {
  const old = pins[slug];
  try {
    const { release, asset, bytes } = await fetchUpstream(SOURCES[slug]);
    const { manifest } = repack(bytes);
    const pin = { tag: release.tag_name, version: manifest.version, sha256: sha256(bytes), permissions: permissionsOf(manifest), guarded: guardedOf(manifest) };
    if (old && JSON.stringify(old) === JSON.stringify(pin)) {
      lines.push(`- **${slug}**: unchanged (${pin.version})`);
      continue;
    }
    if (old && compareVersions(pin.version, old.version) < 0) {
      throw new Error(`latest release ${pin.tag} has version ${pin.version}, older than the pinned ${old.version}`);
    }
    const verdict = classifyChange(old, pin);
    const until = verdict.auto ? waitingUntil(release, asset, new Date(), minAgeDays) : null;
    if (until) {
      lines.push(`- **${slug}**: ${old.version} kept; [release ${pin.tag}](${release.html_url}) waits until ${until.toISOString()} (${minAgeDays} days old)`);
      continue;
    }
    pins[slug] = pin;
    if (verdict.auto) autoPins[slug] = pin;
    const url = `https://github.com/${SOURCES[slug].repo}`;
    lines.push(`- **${slug}**: ${old ? `${old.version} → ` : "new, "}${pin.version} ([release ${pin.tag}](${release.html_url})` +
      (old && old.tag !== pin.tag ? `, [source diff](${url}/compare/${encodeURIComponent(old.tag)}...${encodeURIComponent(pin.tag)})` : "") +
      `), \`${asset.name}\` sha256 \`${pin.sha256}\``);
    if (old && old.tag === pin.tag) lines.push(`  - **The asset of the same release changed** (was sha256 \`${old.sha256}\`). Ask upstream why before merging.`);
    const before = new Set(old?.permissions ?? []);
    const added = pin.permissions.filter((p) => !before.has(p));
    const removed = [...before].filter((p) => !pin.permissions.includes(p));
    if (old && added.length) lines.push(`  - **New permissions: ${added.map((p) => `\`${p}\``).join(", ")}**`);
    if (removed.length) lines.push(`  - Permissions dropped: ${removed.map((p) => `\`${p}\``).join(", ")}`);
    lines.push(verdict.auto ? "  - Published automatically (newer version, old enough, no new permissions beyond optional ones, guarded manifest fields unchanged)."
      : `  - **Held for review: ${verdict.reason}.**`);
  } catch (e) {
    failed++;
    lines.push(`- **${slug}**: not checked, pin kept${old ? ` (${old.version})` : ""}: ${e.message}`);
  }
}

const json = (o) => JSON.stringify(o, null, 2) + "\n";
if (args["auto-out"] || args["full-out"]) {
  if (!args["auto-out"] || !args["full-out"]) throw new Error("--auto-out and --full-out go together");
  writeFileSync(args["auto-out"], json(autoPins));
  writeFileSync(args["full-out"], json(pins));
} else {
  writeFileSync(PINS_FILE, json(pins));
}
const summary = lines.join("\n") + "\n";
if (args.summary) writeFileSync(args.summary, summary);
console.log(summary);
if (failed === slugs.length) process.exit(1);
