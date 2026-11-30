# C++ main-menu port — 26.3 spec

Scope: the first C++ milestone draws a **simplified static panorama** (one face plus the
overlay tint), not the animated vanilla sky cube. Everything else below is the 26.3 layout
from `crates/horizon-client/src/title.rs` (`draw_logo`, `Title::buttons`, `Mode::Main` render).

GUI coordinates are pixels. With viewport `w × h`: `cx = floor(w / 2)`,
`y = floor(h / 4) + 48`. Labels come from translation keys; the English strings below are
fallbacks (`lang::get_or`).

## Buttons (`Title::buttons`, `Mode::Main`)

Button height is the vanilla 20 px; `x` is the left edge, `w` the width.

| ID | Key / English fallback | x | y | w | Enabled |
|---|---|---:|---:|---:|---|
| 1 | `menu.singleplayer` / `Singleplayer` | `cx - 100` | `y` | 200 | always |
| 4 | `menu.multiplayer` / `Multiplayer` | `cx - 100` | `y + 24` | 200 | `allows_multiplayer` |
| 8 | `menu.online` / `Minecraft Realms` | `cx - 100` | `y + 48` | 200 | `allows_multiplayer` (off when multiplayer is off) |
| 3 | `menu.options` / `Options...` | `cx - 100` | `y + 96` | 98 | always |
| 2 | `menu.quit` / `Quit Game` | `cx + 2` | `y + 96` | 98 | always |

Icon row (`y + 72`, 20 px wide each, 15 px icon inside, spaced 24 px):

| ID | Key / English fallback | x | Icon sprite | Enabled |
|---|---|---:|---|---|
| 5 | `gui.friends.open` / `Friends` | `cx - 34` | `friends/friends` | `has_title_entry()` |
| 6 | `options.language` / `Language...` | `cx - 10` | `icon/language` | always |
| 7 | `options.accessibility` / `Accessibility Settings...` | `cx + 14` | `icon/accessibility` | always |

Button textures: normal `gui/sprites/widget/button`, hover/focus
`gui/sprites/widget/button_highlighted`, disabled `gui/sprites/widget/button_disabled`.

## Logo (`draw_logo`)

| Sprite | Source crop (128×16 / 256×64 sheet) | Destination rect |
|---|---|---|
| `gui/title/minecraft` | `[0, 0, 256, 44]` — top 44 of 64 rows | `[cx - 128, 30, 256, 44]` |
| `gui/title/edition` (Rust `title_edition::SPRITE`) | `[0, 0, 128, 14]` — top 14 of 16 rows | `[cx - 64, 67, 128, 14]` |

The banner overlaps the logo's bottom by 7 px (`30 + 44 - 7 = 67`). Horizon rebuilds the
banner as "RUST EDITION" from the player's texture; the C++ milestone should use the same
crop geometry and the vanilla `edition.png` bytes from the player's own resources.

## Bottom text (`Mode::Main` render)

- Left: `Horizon {VANILLA_VERSION} (Rust)` at `(2, h - 10)`, white, with drop shadow.
  An optional nightly label is drawn at `(2, 2)`; ignore for the first milestone.
- Right: key `horizon.title.not_affiliated`, fallback **"Not affiliated with Mojang or Microsoft"**.
  Let `tw = ceil(text_width(notice))`; rect is `[w - tw - 2, h - 10, tw, 10]`. White with
  drop shadow; underline on hover/focus; clicking opens the credits/attribution screen.

## Vanilla 26.3 jar asset paths

All paths are inside the jar (and mirrored under the prepared resources' `assets/`):

- Panorama faces: `assets/minecraft/textures/gui/title/background/panorama_0.png` … `panorama_5.png`
- Overlay: `assets/minecraft/textures/gui/title/background/panorama_overlay.png`
- Logo: `assets/minecraft/textures/gui/title/minecraft.png` (256×64)
- Edition: `assets/minecraft/textures/gui/title/edition.png` (128×16)
- Buttons: `assets/minecraft/textures/gui/sprites/widget/button.png`,
  `button_highlighted.png`, `button_disabled.png`
- Realms logo: `assets/minecraft/textures/gui/title/realms.png` (128×64; top 128×34 used by
  Realms screens, the main-menu Realms button itself is a normal labelled button)
- Friends icon: `assets/minecraft/textures/gui/sprites/friends/friends.png`
- Language / accessibility icons: `assets/minecraft/textures/gui/sprites/icon/language.png`,
  `icon/accessibility.png`
- ASCII font: `assets/minecraft/textures/font/ascii.png`

Mojang assets are **never committed**: load them from the player's own 26.3 jar/prepared
resources at runtime (`.local/` is ignored by the public-tree check).
