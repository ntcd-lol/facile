#!/usr/bin/env python3
"""Extract the vanilla 26.3 main-menu textures from a Minecraft jar.

The extracted PNGs are Mojang's files, kept only for local rendering checks
under the gitignored .local/ directory. Never commit them.
"""

import argparse
import shutil
import zipfile
from pathlib import Path

VERSION = "26.3"
DEFAULT_PROFILE = Path("C:/Users/Пользователь/AppData/Roaming/.minecraft")
REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO_ROOT / ".local" / "facile" / VERSION / "menu"

TEXTURES = "assets/minecraft/textures"
TITLE = f"{TEXTURES}/gui/title"
SPRITES = f"{TEXTURES}/gui/sprites"

# (jar member, local file name, required)
MENU_ASSETS = [
    (f"{TITLE}/minecraft.png", "logo.png", True),
    (f"{TITLE}/edition.png", "edition.png", False),
    *[
        (f"{TITLE}/background/panorama_{i}.png", f"panorama{i}.png", i == 0)
        for i in range(6)
    ],
    (f"{TITLE}/background/panorama_overlay.png", "panorama_overlay.png", False),
    (f"{SPRITES}/widget/button.png", "button.png", True),
    (f"{SPRITES}/widget/button_highlighted.png", "button_highlighted.png", False),
    (f"{SPRITES}/widget/realms_button.png", "realms_button.png", False),
    (f"{SPRITES}/friends/button.png", "friends_button.png", False),
    (f"{TEXTURES}/font/ascii.png", "font_ascii.png", True),
]

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def build_parser():
    parser = argparse.ArgumentParser(
        description=(
            "Extract vanilla 26.3 main-menu PNGs for local C++ rendering checks. "
            "These are Mojang files: do not commit the extracted assets."
        )
    )
    source = parser.add_mutually_exclusive_group()
    source.add_argument(
        "--jar",
        type=Path,
        help=f"path to the {VERSION}.jar",
    )
    source.add_argument(
        "--profile",
        type=Path,
        default=DEFAULT_PROFILE,
        help=f".minecraft directory (default: {DEFAULT_PROFILE})",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=DEFAULT_OUT,
        help=f"flat output directory (default: {DEFAULT_OUT})",
    )
    parser.add_argument(
        "--verify",
        action="store_true",
        help="check that the extracted files exist and have PNG signatures",
    )
    return parser


def main():
    parser = build_parser()
    args = parser.parse_args()

    jar = args.jar or (args.profile / "versions" / VERSION / f"{VERSION}.jar")
    out = args.out.resolve()
    if out == REPO_ROOT:
        parser.error(f"--out must not be the repo root ({REPO_ROOT})")
    if not jar.is_file():
        parser.error(
            f"Minecraft jar not found: {jar}\n"
            "Pass --jar <path> or --profile <.minecraft directory>."
        )

    print("Warning: these PNGs are Mojang files. Use them locally only; never commit them.")
    print(f"Jar: {jar}")
    print(f"Out: {out}")
    out.mkdir(parents=True, exist_ok=True)

    extracted = 0
    with zipfile.ZipFile(jar) as archive:
        members = set(archive.namelist())
        for member, name, required in MENU_ASSETS:
            if member not in members:
                if required:
                    parser.error(f"required jar entry missing: {member}")
                print(f"warning: optional entry missing, skipped: {member}")
                continue
            target = out / name
            with archive.open(member) as src, target.open("wb") as dst:
                shutil.copyfileobj(src, dst)
            print(f"  {member} -> {name}")
            extracted += 1
    print(f"Extracted {extracted} file(s).")

    if args.verify:
        problems = []
        for _, name, required in MENU_ASSETS:
            path = out / name
            if not path.is_file():
                if required:
                    problems.append(f"missing {name}")
                continue
            with path.open("rb") as fh:
                if fh.read(len(PNG_SIGNATURE)) != PNG_SIGNATURE:
                    problems.append(f"invalid PNG signature: {name}")
        if problems:
            parser.error("verify failed: " + "; ".join(problems))
        print("ok")


if __name__ == "__main__":
    main()
