"""Build the user manual: docs/manual/manual.html -> one HTML file with its images, and a PDF.

Needs Chrome or Edge 131 or later for the PDF. Usage: python tools/build_manual.py
"""
import base64
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DOCS = Path(__file__).resolve().parent.parent / "docs"
NAME = "lemonade-manager-manual"
BROWSERS = [
    "google-chrome", "chromium", "chromium-browser", "microsoft-edge",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
]


def image(match):
    name = match[1]
    path = DOCS / "dashboard.png" if name == "dashboard" else DOCS / "manual" / f"{name}.png"
    return "data:image/png;base64," + base64.b64encode(path.read_bytes()).decode()


def build(pages):
    text = (DOCS / "manual" / "manual.html").read_text(encoding="utf-8")
    chapters = re.findall(r'<section id="(\w+)"><h2>(.*?)</h2>', text)
    toc = "".join(f'<li><a href="#{i}"><span>{title}</span><i>{pages.get(i, "")}</i></a></li>' for i, title in chapters)
    return re.sub(r"\{\{([\w-]+)\}\}", image, text.replace("{{toc}}", toc)), [i for i, _ in chapters]


def print_pdf(browser, html, pdf):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:
        subprocess.run([browser, "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={profile}",
                        "--generate-pdf-document-outline", "--no-pdf-header-footer", f"--print-to-pdf={pdf}",
                        html.as_uri()], check=True, capture_output=True, timeout=120)


def find_pages(pdf, chapters):
    """Page of each chapter, from the link targets in the PDF."""
    data = pdf.read_bytes().decode("latin-1")
    objects = dict(re.findall(r"(?:^|\n)(\d+) 0 obj\s*(.*?)\s*endobj", data, re.S))

    def leaves(number):
        kids = re.search(r"/Kids\s*\[(.*?)\]", objects[number], re.S)
        if not kids:
            return [number]
        return [leaf for kid in re.findall(r"(\d+) 0 R", kids[1]) for leaf in leaves(kid)]

    root = next(n for n, o in objects.items() if "/Type /Pages" in o and "/Parent" not in o)
    order = leaves(root)
    pages = {}
    for chapter in chapters:
        target = re.search(rf"[/(]{chapter}\)?\s*\[(\d+) 0 R", data)
        if target:
            pages[chapter] = order.index(target[1]) + 1
    return pages


def main():
    browser = next((shutil.which(b) for b in BROWSERS if shutil.which(b)), None)
    html, pdf = DOCS / f"{NAME}.html", DOCS / f"{NAME}.pdf"
    text, chapters = build({})
    html.write_text(text, encoding="utf-8", newline="\n")
    print(html)
    if browser is None:
        sys.exit("Chrome or Edge not found: no PDF")
    print_pdf(browser, html, pdf)
    pages = find_pages(pdf, chapters)
    if len(pages) != len(chapters):
        sys.exit(f"Page numbers not found for the table of contents: {pages}")
    html.write_text(build(pages)[0], encoding="utf-8", newline="\n")
    print_pdf(browser, html, pdf)
    if find_pages(pdf, chapters) != pages:
        sys.exit("The page numbers changed after filling in the table of contents")
    print(pdf, pages)


if __name__ == "__main__":
    main()
