// iOS glue: import the player's own game pak through the Files app (UIDocumentPicker).
// Replaces Android SAF (VotVPhoneSetupActivity.java). Compiled only for iOS (UBT IOS/ folder rule).
//
// Written without an engine or a device: NOT built, NOT tested. TODO(verify) on a device:
//   - picking from iCloud Drive (file not downloaded yet): coordinated read should trigger the download;
//   - copy speed and memory use with 8 MiB chunks on an 8+ GB file;
//   - that the app stays alive long enough (beginBackgroundTask only buys ~30 s if the user leaves the app).
// Still open: accepting a zip of our own re-cooked patch paks (no unzip in the engine on iOS; needs a
// small zip reader or shipping patches as plain .pak files).

#include "VotVIOSDocumentPicker.h"

#if PLATFORM_IOS

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFilemanager.h"
#include "IOS/IOSAppDelegate.h"
#include "IPlatformFilePak.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

#import <CommonCrypto/CommonDigest.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

DEFINE_LOG_CATEGORY_STATIC(LogVotVIOSImport, Log, All);

static const TCHAR* GVotVGamePakName = TEXT("VotV-WindowsNoEditor.pak");
static const int64 GVotVCopyChunk = 8ll * 1024 * 1024;
static const int64 GVotVProgressStep = 64ll * 1024 * 1024;
static const int64 GVotVSpaceMargin = 512ll * 1024 * 1024;

// FPakInfo::PakFile_Magic. The footer of every UE4 pak ends near this value; scanning the last
// 1 KiB avoids depending on the exact footer size of each pak version.
static const uint32 GVotVPakMagic = 0x5A6F12E1;

namespace
{
	void RunOnGameThread(TFunction<void()> Fn)
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(Fn));
	}

	bool TailHasPakMagic(NSFileHandle* Handle, int64 Size)
	{
		const int64 Tail = FMath::Min<int64>(Size, 1024);
		if (Tail < 4)
		{
			return false;
		}
		// NSError-based NSFileHandle API (iOS 13+): UE builds without ObjC exceptions, so no @try here.
		NSError* Err = nil;
		if (![Handle seekToOffset:(unsigned long long)(Size - Tail) error:&Err])
		{
			return false;
		}
		NSData* Data = [Handle readDataUpToLength:(NSUInteger)Tail error:&Err];
		if (Data == nil)
		{
			return false;
		}
		const uint8* Bytes = (const uint8*)Data.bytes;
		for (NSUInteger i = 0; i + 4 <= Data.length; ++i)
		{
			const uint32 V = (uint32)Bytes[i] | ((uint32)Bytes[i + 1] << 8) | ((uint32)Bytes[i + 2] << 16) | ((uint32)Bytes[i + 3] << 24);
			if (V == GVotVPakMagic)
			{
				return true;
			}
		}
		return false;
	}

	FString HexDigest(const uint8* Digest)
	{
		FString Out;
		for (int32 i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i)
		{
			Out += FString::Printf(TEXT("%02x"), Digest[i]);
		}
		return Out;
	}
}

typedef void (^FVotVImportProgressBlock)(int64 Copied, int64 Total);
typedef void (^FVotVImportDoneBlock)(EVotVIOSImportResult Result, const FString& Path, const FString& Sha);

// Callbacks are plain blocks invoked on the main queue, so the first-run gate can use them while the
// game thread is blocked. The public FOnVotVIOSImport* API wraps them and hops to the game thread.
@interface VotVPakPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, copy) FVotVImportDoneBlock OnDone;
@property (nonatomic, copy) FVotVImportProgressBlock OnProgress;
@end

@implementation VotVPakPickerDelegate

- (void)finishWith:(EVotVIOSImportResult)Result path:(const FString&)Path sha:(const FString&)Sha
{
	FVotVImportDoneBlock Done = self.OnDone;
	self.OnDone = nil;
	self.OnProgress = nil;
	const FString PathCopy = Path;
	const FString ShaCopy = Sha;
	UE_LOG(LogVotVIOSImport, Display, TEXT("Pak import finished: result=%d path=%s sha256=%s"), (int32)Result, *PathCopy, *ShaCopy);
	dispatch_async(dispatch_get_main_queue(), ^{
		if (Done)
		{
			Done(Result, PathCopy, ShaCopy);
		}
	});
}

- (void)reportProgress:(int64)Copied total:(int64)Total
{
	FVotVImportProgressBlock Progress = self.OnProgress;
	if (Progress)
	{
		dispatch_async(dispatch_get_main_queue(), ^{ Progress(Copied, Total); });
	}
}

- (void)documentPicker:(UIDocumentPickerViewController*)Controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)Urls
{
	NSURL* Source = Urls.firstObject;
	if (Source == nil)
	{
		[self finishWith:EVotVIOSImportResult::Cancelled path:FString() sha:FString()];
		return;
	}

	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
		[self copyPakFrom:Source];
	});
}

- (void)copyPakFrom:(NSURL*)Source
{
	// Absolute sandbox paths: this also runs before GEngineLoop.PreInit, where engine paths are not set up yet.
	NSString* DestDir = VotVIOS::GetNativePakDir();
	NSString* DestPath = VotVIOS::GetNativeGamePakPath();
	NSString* PartPath = [DestPath stringByAppendingString:@".part"];
	NSFileManager* Fm = [NSFileManager defaultManager];

	const BOOL bScoped = [Source startAccessingSecurityScopedResource];
	__block EVotVIOSImportResult Result = EVotVIOSImportResult::CopyFailed;
	__block FString Sha;

	UIApplication* App = [UIApplication sharedApplication];
	__block UIBackgroundTaskIdentifier BgTask = [App beginBackgroundTaskWithName:@"VotVPakImport" expirationHandler:^{
		[App endBackgroundTask:BgTask];
		BgTask = UIBackgroundTaskInvalid;
	}];

	// Coordinated read: for iCloud Drive files this waits for the download instead of failing.
	NSFileCoordinator* Coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
	NSError* CoordError = nil;
	[Coordinator coordinateReadingItemAtURL:Source options:NSFileCoordinatorReadingWithoutChanges error:&CoordError byAccessor:^(NSURL* ReadUrl)
	{
		NSError* Err = nil;
		NSDictionary* Attrs = [[NSFileManager defaultManager] attributesOfItemAtPath:ReadUrl.path error:&Err];
		const int64 Size = Attrs ? (int64)[Attrs fileSize] : -1;
		if (Size <= 0)
		{
			Result = EVotVIOSImportResult::CopyFailed;
			return;
		}

		NSFileHandle* In = [NSFileHandle fileHandleForReadingFromURL:ReadUrl error:&Err];
		if (In == nil)
		{
			Result = EVotVIOSImportResult::CopyFailed;
			return;
		}
		if (!TailHasPakMagic(In, Size))
		{
			[In closeFile];
			Result = EVotVIOSImportResult::NotAPak;
			return;
		}
		[In seekToFileOffset:0];

		// An existing pak of the same name is replaced at the end, so its bytes count as free space.
		int64 Free = VotVIOS::GetFreeDiskBytes();
		NSDictionary* OldAttrs = [Fm attributesOfItemAtPath:DestPath error:nil];
		if (OldAttrs)
		{
			Free += (int64)[OldAttrs fileSize];
		}
		if (Free >= 0 && Free < Size + GVotVSpaceMargin)
		{
			[In closeFile];
			Result = EVotVIOSImportResult::NotEnoughSpace;
			return;
		}

		[Fm createDirectoryAtPath:DestDir withIntermediateDirectories:YES attributes:nil error:nil];
		[Fm removeItemAtPath:PartPath error:nil];
		[Fm createFileAtPath:PartPath contents:nil attributes:nil];
		NSFileHandle* Out = [NSFileHandle fileHandleForWritingAtPath:PartPath];
		if (Out == nil)
		{
			[In closeFile];
			Result = EVotVIOSImportResult::CopyFailed;
			return;
		}

		CC_SHA256_CTX Ctx;
		CC_SHA256_Init(&Ctx);
		int64 Copied = 0;
		int64 NextReport = 0;
		bool bOk = true;
		while (Copied < Size)
		{
			@autoreleasepool
			{
				NSError* ReadErr = nil;
				NSData* Chunk = [In readDataUpToLength:(NSUInteger)GVotVCopyChunk error:&ReadErr];
				if (Chunk == nil || Chunk.length == 0)
				{
					bOk = false;
					break;
				}
				CC_SHA256_Update(&Ctx, Chunk.bytes, (CC_LONG)Chunk.length);
				NSError* WriteErr = nil;
				if (![Out writeData:Chunk error:&WriteErr])
				{
					bOk = false;
					break;
				}
				Copied += (int64)Chunk.length;
			}
			if (Copied >= NextReport)
			{
				[self reportProgress:Copied total:Size];
				NextReport = Copied + GVotVProgressStep;
			}
		}
		[In closeFile];
		[Out synchronizeFile];
		[Out closeFile];

		if (!bOk || Copied != Size)
		{
			[Fm removeItemAtPath:PartPath error:nil];
			Result = EVotVIOSImportResult::CopyFailed;
			return;
		}

		uint8 Digest[CC_SHA256_DIGEST_LENGTH];
		CC_SHA256_Final(Digest, &Ctx);
		Sha = HexDigest(Digest);

		const TArray<FString> Accepted = VotVIOS::GetAcceptedPakSha256();
		if (Accepted.Num() > 0 && !Accepted.Contains(Sha))
		{
			[Fm removeItemAtPath:PartPath error:nil];
			Result = EVotVIOSImportResult::HashMismatch;
			return;
		}

		[Fm removeItemAtPath:DestPath error:nil];
		if (![Fm moveItemAtPath:PartPath toPath:DestPath error:nil])
		{
			[Fm removeItemAtPath:PartPath error:nil];
			Result = EVotVIOSImportResult::CopyFailed;
			return;
		}

		// Several GB of re-downloadable data must not go into the user's iCloud backup.
		NSURL* DirUrl = [NSURL fileURLWithPath:DestDir isDirectory:YES];
		[DirUrl setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
		Result = EVotVIOSImportResult::Ok;
	}];

	if (CoordError != nil)
	{
		Result = EVotVIOSImportResult::CopyFailed;
	}
	if (bScoped)
	{
		[Source stopAccessingSecurityScopedResource];
	}
	if (BgTask != UIBackgroundTaskInvalid)
	{
		[App endBackgroundTask:BgTask];
	}
	[self finishWith:Result path:(Result == EVotVIOSImportResult::Ok ? FString(DestPath) : FString()) sha:Sha];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)Controller
{
	[self finishWith:EVotVIOSImportResult::Cancelled path:FString() sha:FString()];
}

@end

namespace VotVIOS
{
	static VotVPakPickerDelegate* GPickerDelegate = nil;

	FString GetImportedPakDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Paks"));
	}

	FString GetInstalledGamePakPath()
	{
		return FPaths::Combine(GetImportedPakDir(), GVotVGamePakName);
	}

	NSString* GetNativePakDir()
	{
		NSString* Library = [NSSearchPathForDirectoriesInDomains(NSLibraryDirectory, NSUserDomainMask, YES) objectAtIndex:0];
		return [Library stringByAppendingPathComponent:@"VotV/Saved/Paks"];
	}

	NSString* GetNativeGamePakPath()
	{
		return [GetNativePakDir() stringByAppendingPathComponent:FString(GVotVGamePakName).GetNSString()];
	}

	bool HasInstalledGamePak()
	{
		return [[NSFileManager defaultManager] fileExistsAtPath:GetNativeGamePakPath()];
	}

	UIViewController* GetTopViewController()
	{
		IOSAppDelegate* Delegate = [IOSAppDelegate GetDelegate];
		UIViewController* Top = Delegate.Window.rootViewController;
		if (Top == nil || Top.view.window == nil)
		{
			Top = Delegate.IOSController;
		}
		if (Top == nil || Top.view.window == nil)
		{
			return nil;
		}
		while (Top.presentedViewController != nil && !Top.presentedViewController.isBeingDismissed)
		{
			Top = Top.presentedViewController;
		}
		return Top;
	}

	int64 GetFreeDiskBytes()
	{
		NSString* Home = NSHomeDirectory();
		// Prefer the "important usage" figure: iOS may purge caches to make room for a user-initiated import.
		NSURL* HomeUrl = [NSURL fileURLWithPath:Home isDirectory:YES];
		NSNumber* Important = nil;
		if ([HomeUrl getResourceValue:&Important forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:nil] && Important)
		{
			return (int64)Important.longLongValue;
		}
		NSDictionary* Attrs = [[NSFileManager defaultManager] attributesOfFileSystemForPath:Home error:nil];
		NSNumber* Free = Attrs[NSFileSystemFreeSize];
		return Free ? (int64)Free.longLongValue : -1;
	}

	TArray<FString> GetAcceptedPakSha256()
	{
		TArray<FString> Values;
		if (GConfig)
		{
			GConfig->GetArray(TEXT("/Script/VotV_Mobile.VotVIOSImport"), TEXT("AcceptedPakSha256"), Values, GGameIni);
		}
		for (FString& V : Values)
		{
			V = V.TrimStartAndEnd().ToLower();
		}
		Values.RemoveAll([](const FString& V) { return V.Len() != 64; });
		return Values;
	}

	static void PresentPicker(FVotVImportProgressBlock OnProgress, FVotVImportDoneBlock OnDone)
	{
		FVotVImportProgressBlock ProgressCopy = [OnProgress copy];
		FVotVImportDoneBlock DoneCopy = [OnDone copy];
		dispatch_async(dispatch_get_main_queue(), ^{
			if (GPickerDelegate == nil)
			{
				GPickerDelegate = [[VotVPakPickerDelegate alloc] init];
			}
			GPickerDelegate.OnProgress = ProgressCopy;
			GPickerDelegate.OnDone = DoneCopy;

			// Open in place (asCopy:NO): with asCopy:YES iOS would first duplicate the 8+ GB file into
			// tmp/Inbox, doubling the space needed. We copy it ourselves with progress and a hash.
			UIDocumentPickerViewController* Picker =
				[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:NO];
			Picker.delegate = GPickerDelegate;
			Picker.allowsMultipleSelection = NO;

			UIViewController* Top = GetTopViewController();
			if (Top == nil)
			{
				NSLog(@"[VotV] No window to show the file picker on");
				[GPickerDelegate documentPickerWasCancelled:Picker];
				return;
			}
			[Top presentViewController:Picker animated:YES completion:nil];
		});
	}

	void PresentPakImportPickerOnMainQueue(void (^OnProgress)(int64, int64), void (^OnDone)(EVotVIOSImportResult))
	{
		void (^DoneCopy)(EVotVIOSImportResult) = [OnDone copy];
		PresentPicker(OnProgress, ^(EVotVIOSImportResult Result, const FString&, const FString&) {
			if (DoneCopy)
			{
				DoneCopy(Result);
			}
		});
	}

	void PresentPakImportPicker(FOnVotVIOSImportDone OnDone, FOnVotVIOSImportProgress OnProgress)
	{
		// Shared refs keep the delegates alive for every game-thread hop queued by the blocks.
		TSharedRef<FOnVotVIOSImportProgress, ESPMode::ThreadSafe> Progress = MakeShared<FOnVotVIOSImportProgress, ESPMode::ThreadSafe>(MoveTemp(OnProgress));
		TSharedRef<FOnVotVIOSImportDone, ESPMode::ThreadSafe> Done = MakeShared<FOnVotVIOSImportDone, ESPMode::ThreadSafe>(MoveTemp(OnDone));
		PresentPicker(
			^(int64 Copied, int64 Total) {
				RunOnGameThread([Progress, Copied, Total]() { Progress->ExecuteIfBound(Copied, Total); });
			},
			^(EVotVIOSImportResult Result, const FString& Path, const FString& Sha) {
				const FString P = Path;
				const FString H = Sha;
				RunOnGameThread([Done, Result, P, H]() { Done->ExecuteIfBound(Result, P, H); });
			});
	}

	bool MountInstalledGamePak()
	{
		if (!HasInstalledGamePak())
		{
			return false;
		}
		FPakPlatformFile* PakPlatform = static_cast<FPakPlatformFile*>(FPlatformFileManager::Get().FindPlatformFile(TEXT("PakFile")));
		if (PakPlatform == nullptr)
		{
			UE_LOG(LogVotVIOSImport, Warning, TEXT("PakFile platform file is not active; cannot mount %s"), *GetInstalledGamePakPath());
			return false;
		}
		TArray<FString> Mounted;
		PakPlatform->GetMountedPakFilenames(Mounted);
		for (const FString& M : Mounted)
		{
			if (M.EndsWith(GVotVGamePakName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		// Order 4 is what the engine gives paks found under ProjectSavedDir()/Paks at startup.
		const bool bOk = PakPlatform->Mount(*GetInstalledGamePakPath(), 4);
		UE_LOG(LogVotVIOSImport, Display, TEXT("Runtime mount of %s: %d"), *GetInstalledGamePakPath(), bOk ? 1 : 0);
		return bOk;
	}
}

#endif // PLATFORM_IOS
