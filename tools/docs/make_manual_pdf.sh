#!/usr/bin/env bash
# Print the user manual (docs/release/manual.html) to docs/release/SebAudio-Manual.pdf with Chromium (A4, page breaks and
# margins from the manual's CSS). Needs node with the playwright package and its Chromium.
#   tools/docs/make_manual_pdf.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
node -e '
const { chromium } = require("playwright");
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage();
  await p.goto("file://" + require("path").resolve("docs/release/manual.html"), { waitUntil: "networkidle" });
  await p.pdf({ path: "docs/release/SebAudio-Manual.pdf", format: "A4", printBackground: true, preferCSSPageSize: true });
  await b.close();
})();'
echo "docs/release/SebAudio-Manual.pdf written"
