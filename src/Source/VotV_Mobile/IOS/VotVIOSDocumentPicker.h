#pragma once

// iOS replacement for the Android SAF setup flow (VotVPhoneSetupActivity.java + MobileTouch_UPL.xml).
// BYOA: the player picks their OWN VotV-WindowsNoEditor.pak (free copy from itch.io) in the Files app;
// we copy it into the app sandbox. The app never ships or downloads game content.
//
// STATUS: written, never built or run on a device. See VotVIOSDocumentPicker.mm and VotVIOSFirstRun.cpp.

#include "CoreMinimal.h"

#if PLATFORM_IOS

#ifdef __OBJC__
@class NSString;
@class UIViewController;
#else
typedef struct objc_object NSString;
typedef struct objc_object UIViewController;
#endif

enum class EVotVIOSImportResult : uint8
{
	Ok,
	Cancelled,
	NotEnoughSpace,
	CopyFailed,
	HashMismatch,
	NotAPak,
	NotImplemented
};

/** Result, destination path, lowercase hex SHA-256 of the copied file (empty if the copy did not finish). */
DECLARE_DELEGATE_ThreeParams(FOnVotVIOSImportDone, EVotVIOSImportResult /*Result*/, const FString& /*DestinationPath*/, const FString& /*Sha256*/);

/** Bytes copied so far, total bytes. Called on the game thread, at most about every 64 MiB. */
DECLARE_DELEGATE_TwoParams(FOnVotVIOSImportProgress, int64 /*Copied*/, int64 /*Total*/);

namespace VotVIOS
{
	/** Where imported paks go. Equals FPaths::ProjectSavedDir()/Paks, which the engine mounts at startup. */
	FString GetImportedPakDir();

	/**
	 * The same folder as an absolute sandbox path, without engine APIs (safe before GEngineLoop.PreInit):
	 * <app>/Library/VotV/Saved/Paks. FIOSPlatformFile reads ../../../VotV/Saved/... from Library/VotV/Saved/...
	 */
	NSString* GetNativePakDir();

	/** Absolute path of the installed game pak (may not exist). */
	NSString* GetNativeGamePakPath();

	/** Top view controller of the app window, or nil while the window is not up yet. Main thread only. */
	UIViewController* GetTopViewController();

	/** Full path of the installed game pak (may not exist). */
	FString GetInstalledGamePakPath();

	/** True if a user-supplied game pak is already installed in the sandbox. */
	bool HasInstalledGamePak();

	/** Free bytes on the data volume (NSFileManager attributesOfFileSystemForPath). -1 if unknown. */
	int64 GetFreeDiskBytes();

	/**
	 * Optional allow-list of SHA-256 hashes (lowercase hex). Read from
	 * [/Script/VotV_Mobile.VotVIOSImport] AcceptedPakSha256=... in IOSGame.ini.
	 * Empty list = accept any file that looks like a UE pak (the hash is still logged).
	 */
	TArray<FString> GetAcceptedPakSha256();

	/**
	 * Presents UIDocumentPickerViewController (UTType public.data, opened in place, not asCopy, so the
	 * 8+ GB file is not duplicated in tmp/Inbox), then on a background queue:
	 *   free-space check -> chunked copy to <dir>/<name>.part with SHA-256 -> pak footer magic check ->
	 *   optional hash allow-list check -> rename -> exclude Saved/Paks from iCloud backup.
	 * OnProgress / OnDone run on the game thread.
	 */
	void PresentPakImportPicker(FOnVotVIOSImportDone OnDone, FOnVotVIOSImportProgress OnProgress = FOnVotVIOSImportProgress());

	/** Same picker, but both callbacks run on the main queue (used while the game thread is blocked). */
	void PresentPakImportPickerOnMainQueue(void (^OnProgress)(int64 Copied, int64 Total), void (^OnDone)(EVotVIOSImportResult Result));

	/** Mounts the installed game pak at runtime (first run imports the pak after engine start). */
	bool MountInstalledGamePak();

	/**
	 * Pre-engine gate (VotVIOSFirstRun.mm), run through GVotVIOSPreEngineInitHook on the game thread before
	 * GEngineLoop.PreInit: the engine reads its config and content from the player's pak, so the pak must be
	 * in place before PreInit. Copies the previous run's logs to Documents/Logs, adopts paks the player put in
	 * the app folder with the Files app, and if there is still no game pak, shows the picker and waits.
	 * Uses only Foundation/UIKit.
	 */
	void RunPreEngineGate();

	/** Shown through GVotVIOSPreInitFailedHook when GEngineLoop.PreInit fails: copies the log, shows the error. */
	void OnPreInitFailed(int32 ErrorLevel);

	/**
	 * First-run gate (VotVIOSFirstRun.mm). Called from FVotV_MobileModule::StartupModule on the game thread,
	 * i.e. before GEngine creates the GameInstance and browses to /Game/maps/preLoad, both of which live in
	 * the player's pak. If no pak is installed, shows a native explanation + the picker and blocks the game
	 * thread until a pak is imported and mounted (UIKit runs on the main thread, so this does not deadlock).
	 */
	void RunFirstRunGateBlocking();
}

#endif // PLATFORM_IOS
