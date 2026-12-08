// iOS glue: import the player's own game pak through the Files app (UIDocumentPicker).
// Replaces Android SAF (VotVPhoneSetupActivity.java). Compiled only for iOS (UBT IOS/ folder rule).
//
// =====================================================================================
// TODO(ios) STUB. Not built or tested. What is still missing:
//   1. Wire PresentPakImportPicker() into the first-run flow in VotV_Mobile.cpp
//      (where the Android build checks for the pak before loading /Game/maps/preLoad).
//   2. Stream-copy large files (the PC pak is ~8.7 GB) off the main thread with progress UI,
//      and check free space first (~18 GB needed during install, as on Android).
//   3. SHA-256 check against the known hashes (same list as scripts/install_android.ps1).
//   4. Also accept the patch zip (our own re-cooked patch paks), unpack into Saved/Paks.
//   5. Exclude Saved/Paks from iCloud backup (NSURLIsExcludedFromBackupKey).
// =====================================================================================

#include "VotVIOSDocumentPicker.h"

#if PLATFORM_IOS

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "IOS/IOSAppDelegate.h"
#include "Misc/Paths.h"

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static const TCHAR* GVotVGamePakName = TEXT("VotV-WindowsNoEditor.pak");

@interface VotVPakPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, assign) FOnVotVIOSImportDone* OnDone;
@end

@implementation VotVPakPickerDelegate

- (void)finishWith:(EVotVIOSImportResult)Result path:(const FString&)Path
{
	FOnVotVIOSImportDone* Callback = self.OnDone;
	self.OnDone = nullptr;
	FString PathCopy = Path;
	AsyncTask(ENamedThreads::GameThread, [Callback, Result, PathCopy]()
	{
		if (Callback)
		{
			Callback->ExecuteIfBound(Result, PathCopy);
			delete Callback;
		}
	});
}

- (void)documentPicker:(UIDocumentPickerViewController*)Controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)Urls
{
	NSURL* Source = Urls.firstObject;
	if (Source == nil)
	{
		[self finishWith:EVotVIOSImportResult::Cancelled path:FString()];
		return;
	}

	// TODO(ios): free-space check, background copy with progress, SHA-256 verification (see header TODO).
	const FString DestDir = VotVIOS::GetImportedPakDir();
	IFileManager::Get().MakeDirectory(*DestDir, true);
	const FString DestPath = FPaths::Combine(DestDir, GVotVGamePakName);

	NSURL* Dest = [NSURL fileURLWithPath:DestPath.GetNSString()];
	[[NSFileManager defaultManager] removeItemAtURL:Dest error:nil];
	NSError* Error = nil;
	const BOOL bMoved = [[NSFileManager defaultManager] moveItemAtURL:Source toURL:Dest error:&Error];
	[self finishWith:(bMoved ? EVotVIOSImportResult::Ok : EVotVIOSImportResult::CopyFailed) path:DestPath];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)Controller
{
	[self finishWith:EVotVIOSImportResult::Cancelled path:FString()];
}

@end

namespace VotVIOS
{
	static VotVPakPickerDelegate* GPickerDelegate = nil;

	FString GetImportedPakDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Paks"));
	}

	bool HasInstalledGamePak()
	{
		return IFileManager::Get().FileExists(*FPaths::Combine(GetImportedPakDir(), GVotVGamePakName));
	}

	int64 GetFreeDiskBytes()
	{
		NSString* Home = NSHomeDirectory();
		NSDictionary* Attrs = [[NSFileManager defaultManager] attributesOfFileSystemForPath:Home error:nil];
		NSNumber* Free = Attrs[NSFileSystemFreeSize];
		return Free ? (int64)Free.longLongValue : -1;
	}

	void PresentPakImportPicker(FOnVotVIOSImportDone OnDone)
	{
		FOnVotVIOSImportDone* Callback = new FOnVotVIOSImportDone(MoveTemp(OnDone));
		dispatch_async(dispatch_get_main_queue(), ^{
			if (GPickerDelegate == nil)
			{
				GPickerDelegate = [[VotVPakPickerDelegate alloc] init];
			}
			GPickerDelegate.OnDone = Callback;

			// asCopy: iOS hands us a private copy in our tmp/Inbox, which we then move into Saved/Paks.
			UIDocumentPickerViewController* Picker =
				[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES];
			Picker.delegate = GPickerDelegate;
			Picker.allowsMultipleSelection = NO;

			UIViewController* Root = [IOSAppDelegate GetDelegate].IOSController;
			[Root presentViewController:Picker animated:YES completion:nil];
		});
	}
}

#endif // PLATFORM_IOS
