"""Makes the page of examples, docs/index.html, and its recordings, docs/audio/, from docs/examples.tsv.

usage: python3 tools/examples.py build/holly      (needs lame)

Each line of docs/examples.tsv is a heading, a tab and a sentence.  The page carries the fingerprint of the voice
that spoke it, from tests/golden.txt, and tests/test_golden.sh refuses a page made with any other voice.
"""

import html
import pathlib
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
RATE = 24000
KILOBITS = 96  # a second of mono speech: more than the ear can tell from the original at this rate
# Words the engine gets wrong, spelt so that it says them right.  The page says that this was done.
RESPELT = {
    "airlock": "air lock",
    "Arnold": "Arnald",
    "bagel": "baygel",
    "hologram": "hollow gram",
    "kebab": "ki bab",
    "Kochanski": "cuh chanskee",
    "lager": "larger",
    "polymorph": "polly morph",
    "Starbug": "Star bug",
    "stasis": "staysis",
}
HEAD = """<!doctype html>
<html lang="en-GB">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Holly: {count} examples</title>
<meta name="description" content="Hear Holly, a British English text-to-speech voice in about 150 KB.">
<style>
:root {{ color-scheme: light dark; --ink: #1d2433; --quiet: #5a6478; --page: #fbfaf7; --line: #dcd8cd; --accent: #9b2d30; }}
@media (prefers-color-scheme: dark) {{
  :root {{ --ink: #ece9e1; --quiet: #a7adba; --page: #171a21; --line: #333947; --accent: #f0908f; }}
}}
body {{ margin: 0 auto; max-width: 52rem; padding: 2.5rem 1.25rem 4rem; background: var(--page); color: var(--ink);
  font: 1.0625rem/1.5 Georgia, "Times New Roman", serif; }}
h1 {{ margin: 0; font-size: 2.5rem; line-height: 1.15; }}
h2 {{ margin: 2.5rem 0 0.25rem; font-size: 1.375rem; }}
p {{ margin: 0.75rem 0; }}
a {{ color: var(--accent); }}
nav a {{ margin-right: 1rem; white-space: nowrap; }}
.quiet {{ color: var(--quiet); }}
ol {{ margin: 0; padding: 0; list-style: none; }}
li {{ display: flex; flex-wrap: wrap; align-items: center; gap: 0.5rem 1.25rem; padding: 0.7rem 0;
  border-bottom: 1px solid var(--line); }}
li a {{ flex: 1 1 18rem; color: inherit; text-decoration-color: var(--accent); text-underline-offset: 0.2em; }}
audio {{ flex: 0 1 17rem; height: 2.25rem; }}
</style>
</head>
<!-- voice {voice} -->
<body>
<h1>Holly</h1>
<p>British English text-to-speech in about 150 KB, with no neural network and nothing to install.</p>
<p class="quiet">{count} examples, all made by <a href="https://github.com/crowdwave/holly">the current version</a>.
Press play, or select a sentence to open its recording.</p>
<p class="quiet">The lines are new, written in affectionate tribute to <cite>Red Dwarf</cite>. This is a fan's nod, not connected
with or approved by the makers of the programme, and the voice is not based on any of its actors. A few words, such as
Kochanski, were spelt as they sound for Holly to read.</p>
"""


def main() -> None:
    program = pathlib.Path(sys.argv[1]).resolve()
    rows = [line.split("\t", 1) for line in (DOCS / "examples.tsv").read_text().splitlines()]
    voice = (ROOT / "tests" / "golden.txt").read_text().split()[-1]
    (DOCS / "audio").mkdir(exist_ok=True)

    def record(number: int, text: str) -> None:
        text = re.sub(r"\w+", lambda word: RESPELT.get(word[0], word[0]), text)
        with tempfile.TemporaryDirectory() as folder:
            wav = pathlib.Path(folder) / "speech.wav"
            subprocess.run([program, "--rate", str(RATE), "--text", text, "--wav", wav], check=True)
            mp3 = DOCS / "audio" / f"{number:03d}.mp3"
            subprocess.run(["lame", "--quiet", "-m", "m", "-b", str(KILOBITS), wav, mp3], check=True)

    with ThreadPoolExecutor() as pool:
        for done in [pool.submit(record, i, text) for i, (_, text) in enumerate(rows, 1)]:
            done.result()

    headings = list(dict.fromkeys(heading for heading, _ in rows))
    page = [HEAD.format(count=len(rows), voice=voice), "<nav>"]
    page += [f'<a href="#{h.lower().replace(" ", "-")}">{html.escape(h)}</a>' for h in headings]
    page.append("</nav>")
    for heading in headings:
        page.append(f'<h2 id="{heading.lower().replace(" ", "-")}">{html.escape(heading)}</h2>\n<ol>')
        for i, (group, text) in enumerate(rows, 1):
            if group == heading:
                said = html.escape(text)
                page.append(
                    f'<li><a href="audio/{i:03d}.mp3">{said}</a>'
                    f'<audio controls preload="none" src="audio/{i:03d}.mp3" aria-label="{said}"></audio></li>'
                )
        page.append("</ol>")
    page.append("</body>\n</html>\n")
    (DOCS / "index.html").write_text("\n".join(page))
    print(f"docs/index.html: {len(rows)} examples")


main()
