"""Check offline Android launcher strings, optionally against a built APK."""
import base64
import json
from pathlib import Path
import re
import sys
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1] / "launcher"
JAVA = ROOT / "java/org/keeperrecomped/launcher"
WEB = ROOT / "assets/launcher"


def settings():
    source = (JAVA / "Settings.java").read_text(encoding="utf-8")
    source = re.sub(r'"\s*\+\s*"', '', source)
    choices = set()
    labels = set()
    for kind, args in re.findall(r"^        (choice|bool|text|slider|integer)\((.*?)\);", source, re.M | re.S):
        values = [json.loads(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"|true|false|null|-?\d+', args)]
        labels.add(values[1])
        index = {"integer": 6, "slider": 7}.get(kind, 4)
        labels.update(values[index:index + 2])
        for item in values[index + 2:]:
            code, label = item.split("|", 1)
            labels.add(label)
            if values[2] == "language":
                choices.add(code)
    labels -= {None, "Endless Keeper", "Vulkan", "OpenGL ES", "API", "PNG", "BMP", "keeperfx.net"}
    choices.remove("ENG")  # English is the original text.
    return choices, {s for s in labels if re.search("[A-Za-z]", s)}


def check(apk=None):
    languages, labels = settings()
    catalog = {p.stem: json.loads(p.read_text(encoding="utf-8")) for p in (WEB / "locales").glob("*.json")}
    if set(catalog) != languages or catalog["KOR"].get("@lang") != "ko":
        raise ValueError("Language settings and launcher catalogs disagree")
    for name in ("Prepare", "LauncherActivity", "GameLauncher", "PrepareService"):
        source = (JAVA / (name + ".java")).read_text(encoding="utf-8")
        for key in re.findall(r'(?:\bstep\([^,\n]+,[^,\n]+,\s*|\b(?:err|finish)\(|\breturn\s+)'
                              r'("(?:[^"\\]|\\.)+")(?=\s*[,);])', source):
            if key[1].isupper():
                labels.add(json.loads(key))
    script = (WEB / "launcher.js").read_text(encoding="utf-8")
    labels.update(re.findall(r"\b(?:htmlText|tr|showBranchMessage|toast)\('([^'\\]+)'", script))
    for code, entries in catalog.items():
        if set(entries) != set(catalog["KOR"]) or labels - entries.keys():
            raise ValueError(f"{code}: missing or inconsistent keys {sorted(labels - entries.keys())}")
        for key, value in entries.items():
            if not value.strip() or "\ufffd" in value or key.count("%s") != value.count("%s"):
                raise ValueError(f"{code}: bad translation for {key!r}")
    # A file:// WebView must load the font without network or file-access privileges.
    css = (WEB / "hangul.css").read_text(encoding="utf-8")
    data = re.search('data:font/woff2;base64,([^"]+)', css)
    if not data or base64.b64decode(data[1], validate=True)[:4] != b"wOF2":
        raise ValueError("Missing offline Korean font")
    if apk:
        with ZipFile(apk) as archive:
            files = [WEB / f for f in ("launcher.js", "launcher.css", "hangul.css")]
            files.append(ROOT / "assets/licenses/NotoSansKR-OFL.txt")
            files.extend((WEB / "locales").glob("*.json"))
            for path in files:
                if archive.read(path.relative_to(ROOT).as_posix()) != path.read_bytes():
                    raise ValueError(f"Outdated APK asset: {path.name}")
    print(f"Checked {len(catalog)} translations of {len(catalog['KOR']) - 1} launcher strings and the offline font.")


if __name__ == "__main__":
    check(sys.argv[1] if len(sys.argv) > 1 else None)
