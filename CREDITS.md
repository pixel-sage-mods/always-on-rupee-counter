# Credits — Always-On Rupee Counter

- **PixelSage** — design, testing, releases. Community testers confirmed the wallet colours.
- Development assistance: Claude (Anthropic) — listed as contributor on GameBanana; Codex (OpenAI) — original counter module; the v1.0 wallet-colour build pipeline was prepared with AI assistance outside this workspace.
- **ostapvelgan** — Linux port (native `.so` build, CI)

## Third-party components and references
- **HSML** runtime mod loader by **Clausioporosis** (copyright notice "Copyright (c) 2026 ClaudioSchmidt"), MIT —
  https://gamebanana.com/mods/741559. Only its API header is included; HSML itself is installed separately.
- **Zstandard** — Meta Platforms, Inc. and affiliates, BSD-3-Clause.
- **Longshot** (Magic Bean) — GPL-3.0-or-later. One helper (`gamedata_entry()` in `hhs_core.c`) is adapted from Longshot's
  `host/oot_state_tap.c`; `hos.h` re-declares Longshot/Hookshot's host interface. https://git.magicbean.dev/MagicBeanDev/Longshot
- **a64-kit** guest model (via Longshot/Hookshot; translator from suyu, GPL-2.0-or-later) — the register-context layout `hos.h` mirrors.
- **Hookshot** — the recompilation the HSML editions were first played on.
