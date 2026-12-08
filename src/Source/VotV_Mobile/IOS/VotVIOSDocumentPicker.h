#pragma once

// iOS replacement for the Android SAF setup flow (VotVPhoneSetupActivity.java + MobileTouch_UPL.xml).
// BYOA: the player picks their OWN VotV-WindowsNoEditor.pak (free copy from itch.io) in the Files app;
// we copy it into the app sandbox. The app never ships or downloads game content.
//
// STATUS: skeleton. Interface is stable, the implementation in VotVIOSDocumentPicker.mm is a stub
// with TODO markers. Nothing here has been built or run on a device yet.

#include "CoreMinimal.h"

#if PLATFORM_IOS

enum class EVotVIOSImportResult : uint8
{
	Ok,
	Cancelled,
	NotEnoughSpace,
	CopyFailed,
	HashMismatch,
	NotImplemented
};

DECLARE_DELEGATE_TwoParams(FOnVotVIOSImportDone, EVotVIOSImportResult /*Result*/, const FString& /*DestinationPath*/);

namespace VotVIOS
{
	/** Where imported paks go. Equals FPaths::ProjectSavedDir()/Paks, which the engine mounts at startup. */
	FString GetImportedPakDir();

	/** True if a user-supplied game pak is already installed in the sandbox. */
	bool HasInstalledGamePak();

	/** Free bytes on the data volume (NSFileManager attributesOfFileSystemForPath). -1 if unknown. */
	int64 GetFreeDiskBytes();

	/**
	 * Presents UIDocumentPickerViewController (UTType public.data, asCopy) on the main thread
	 * and copies the chosen file to GetImportedPakDir(). Calls OnDone on the game thread.
	 */
	void PresentPakImportPicker(FOnVotVIOSImportDone OnDone);
}

#endif // PLATFORM_IOS
