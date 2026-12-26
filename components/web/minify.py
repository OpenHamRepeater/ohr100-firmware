#!/usr/bin/env python3
"""Write a minified copy of a web file. The build runs this; see CMakeLists.txt."""
import sys
from pathlib import Path

try:
    import minify_html
    import rcssmin
    import rjsmin
except ImportError as error:
    sys.exit(f"{error}. Install the web build tools with:\n"
             f"  python -m pip install -r {Path(__file__).with_name('requirements.txt')}")

MINIFIERS = {
    ".html": lambda text: minify_html.minify(
        text, keep_closing_tags=True, keep_html_and_head_opening_tags=True,
        minify_css=True, minify_js=True),
    ".css": rcssmin.cssmin,
    ".js": rjsmin.jsmin,
}


def main() -> None:
    source, output = map(Path, sys.argv[1:])
    text = source.read_text(encoding="utf-8")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(MINIFIERS[source.suffix](text), encoding="utf-8", newline="")


if __name__ == "__main__":
    main()
