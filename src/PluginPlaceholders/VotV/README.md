# Plugins/VotV placeholder (blocker #0)

This folder is a **compile-only stand-in** for the native game module `/Script/VotV`. It exists so the
iOS project and the GitHub Actions compile check can link while the real module does not exist yet.

**It does not make the game run.** The PC build's cooked Blueprints call native classes and functions
(`bpCodeLib`, `cppInterface`, physics helpers, LowEntry delay natives) that live in
`VotV-Win64-Shipping.exe`. The Android port reconstructed them in a private `Plugins/VotV` that was
never published. Until they are rebuilt, loading `/Game/maps/preLoad` fails on missing `/Script/VotV` symbols.

What is known and what is still needed: `Source/VotV/Public/VotVBlocker0.h`.

## How it is used
- UE only discovers plugins under `src/Plugins/`. This folder is outside it, so it never shadows a real module.
- For a compile check without the real module, copy it in: `cp -R src/PluginPlaceholders/VotV src/Plugins/VotV`.
  The GitHub Actions workflow does this only when its `use_votv_placeholder` input is on.
- `src/Plugins/` is git-ignored. Whether reconstructed natives may be published is a separate decision.

## BYOA
Natives are rebuilt by reversing the player's own copy of the game. No game binary, pak, or asset goes into git.
