#pragma once

// =====================================================================================
// BLOCKER #0: the native game module /Script/VotV is NOT in this repository.
//
// The Android port this repo is based on loads the PC build's cooked Blueprints, which call into
// native C++ classes compiled into VotV-Win64-Shipping.exe. The Android author reconstructed those
// natives in a private Plugins/VotV that was never published. Without them, loading /Game/maps/preLoad
// fails with missing /Script/VotV classes and functions. This placeholder only lets the project link.
//
// The user chose NOT to ask the game developer for sources, so the natives must be rebuilt by reversing
// the user's OWN copy of the game (BYOA), the same way docs/PROGRESS.md (stage 1) describes:
//   import tables of startup assets -> list of /Script/* symbols -> UFunction param layouts from
//   FFunctionParams / FPropertyParamsBase in VotV-Win64-Shipping.exe -> function bodies by RVA.
// Target game version: Alpha 0.10.0_2. Symbols known from the Android port were recovered for 0.9.0-n
// and must be re-checked against 0.10.0.
//
// Known so far (from docs/PROGRESS.md, game 0.9.0-n). Everything else is still unknown.
//
// TODO(blocker0) UCLASS UbpCodeLib : UBlueprintFunctionLibrary   (/Script/VotV.bpCodeLib)
//   TODO(blocker0) static void returnMeshTemplateData(int32 indexer, FString& rstring);
//                  0.9.0-n: metadata RVA 0x1128150, body RVA 0x1123DF0
//   TODO(blocker0) static void weightedRandomV2(TArray<float> weights, int32& index);
//                  0.9.0-n: metadata RVA 0x1128390, body RVA 0x11276A0
//   TODO(blocker0) the rest of bpCodeLib: enumerate from the 0.10.0 exe, not from memory.
//
// TODO(blocker0) UINTERFACE UcppInterface                         (/Script/VotV.cppInterface)
//   signatures unknown, recover from the exe.
//
// TODO(blocker0) physics helpers referenced by cooked BPs: processPhysImpact, boyoancy, scrapingMath
//   owning class and signatures unknown, recover from the exe.
//
// TODO(blocker0) LowEntry delay natives (6 x DelayFrames-style latent functions) that the Android port
//   re-implemented so Blueprint callbacks "Update Season", "updateLandscapeVT", "backroomsPass" return.
//
// TODO(blocker0) diff the startup-asset import tables of 0.9.0-n vs 0.10.0_2 (preLoad, main menu,
//   Untitled_1) to list /Script/VotV symbols that were added or changed in 0.10.0.
//
// When the real module exists, delete this placeholder and drop the real plugin into src/Plugins/VotV
// (that folder is git-ignored on purpose: decide separately whether its code may be published).
// =====================================================================================

#define VOTV_BLOCKER0_UNRESOLVED 1
