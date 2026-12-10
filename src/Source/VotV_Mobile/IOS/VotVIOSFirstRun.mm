// First-run gate for iOS: make sure the player's own game pak is in the sandbox before the engine
// needs it. Compiled only for iOS (UBT IOS/ folder rule).
//
// Two gates:
//  - RunPreEngineGate: runs through GVotVIOSPreEngineInitHook (engine fork, LaunchIOS.cpp) on the game thread
//    before GEngineLoop.PreInit. The engine reads its config, the project and all content from the player's
//    PC pak, so without it PreInit fails. The first device run (2026-12-10) showed exactly that: PreInit
//    returned early and FAppEntry::Init crashed on a null task graph. Foundation/UIKit only here.
//  - RunFirstRunGateBlocking: the old in-engine gate from StartupModule; now it only mounts the pak if the
//    engine did not.
// If PreInit still fails, GVotVIOSPreInitFailedHook shows the error and copies the log to Documents/Logs,
// which the player can open in the Files app (UIFileSharingEnabled, LSSupportsOpeningDocumentsInPlace).

#include "VotVIOSDocumentPicker.h"

#if PLATFORM_IOS

#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "IOS/IOSAppDelegate.h"

#import <UIKit/UIKit.h>

DEFINE_LOG_CATEGORY_STATIC(LogVotVIOSFirstRun, Log, All);

namespace
{
	NSString* ResultText(EVotVIOSImportResult Result)
	{
		switch (Result)
		{
		case EVotVIOSImportResult::NotEnoughSpace:
			return @"Not enough free space. The game file is about 9 GB; free up space and try again.";
		case EVotVIOSImportResult::NotAPak:
			return @"That file is not an Unreal pak. Pick VotV-WindowsNoEditor.pak from your PC copy of the game (WindowsNoEditor/VotV/Content/Paks).";
		case EVotVIOSImportResult::HashMismatch:
			return @"This pak is not a version supported by this build. Use the game version listed in the app's description.";
		case EVotVIOSImportResult::CopyFailed:
			return @"Copying the file failed. Keep the app open during the copy and try again.";
		default:
			return @"The game file was not imported.";
		}
	}

	// Presents on the main queue once the app window is up (the game thread can get here first).
	void PresentWhenReady(UIViewController* Controller)
	{
		dispatch_async(dispatch_get_main_queue(), ^{
			UIViewController* Top = VotVIOS::GetTopViewController();
			if (Top == nil)
			{
				dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.25 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
					PresentWhenReady(Controller);
				});
				return;
			}
			[Top presentViewController:Controller animated:YES completion:nil];
		});
	}

	// Shows the explanation (or the last error) with one button that opens the picker.
	void ShowPrompt(NSString* Title, NSString* Message, void (^OnPick)(void))
	{
		dispatch_async(dispatch_get_main_queue(), ^{
			UIAlertController* Alert = [UIAlertController alertControllerWithTitle:Title message:Message preferredStyle:UIAlertControllerStyleAlert];
			[Alert addAction:[UIAlertAction actionWithTitle:@"Choose file" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) { OnPick(); }]];
			PresentWhenReady(Alert);
		});
	}

	NSString* DocumentsDir()
	{
		return [NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES) objectAtIndex:0];
	}

	// Copies the engine logs (Library/VotV/Saved/Logs, or Documents/VotV/Saved/Logs) to Documents/Logs,
	// so the player can send them from the Files app: On My iPhone > VotV > Logs.
	void ExportLogs()
	{
		NSFileManager* Fm = [NSFileManager defaultManager];
		NSString* Library = [NSSearchPathForDirectoriesInDomains(NSLibraryDirectory, NSUserDomainMask, YES) objectAtIndex:0];
		NSString* OutDir = [DocumentsDir() stringByAppendingPathComponent:@"Logs"];
		[Fm createDirectoryAtPath:OutDir withIntermediateDirectories:YES attributes:nil error:nil];
		for (NSString* Base in @[Library, DocumentsDir()])
		{
			NSString* LogDir = [Base stringByAppendingPathComponent:@"VotV/Saved/Logs"];
			for (NSString* Name in [Fm contentsOfDirectoryAtPath:LogDir error:nil])
			{
				if (![Name.pathExtension.lowercaseString isEqualToString:@"log"])
				{
					continue;
				}
				NSString* Dst = [OutDir stringByAppendingPathComponent:Name];
				[Fm removeItemAtPath:Dst error:nil];
				[Fm copyItemAtPath:[LogDir stringByAppendingPathComponent:Name] toPath:Dst error:nil];
			}
		}
	}

	bool FileHasPakMagic(NSString* Path)
	{
		NSFileHandle* Handle = [NSFileHandle fileHandleForReadingAtPath:Path];
		if (Handle == nil)
		{
			return false;
		}
		NSError* Err = nil;
		unsigned long long Size = 0;
		bool bFound = false;
		if ([Handle seekToEndReturningOffset:&Size error:&Err] && Size >= 4)
		{
			const unsigned long long Tail = Size < 1024 ? Size : 1024;
			if ([Handle seekToOffset:Size - Tail error:&Err])
			{
				NSData* Data = [Handle readDataUpToLength:(NSUInteger)Tail error:&Err];
				const uint8* Bytes = (const uint8*)Data.bytes;
				for (NSUInteger i = 0; Data != nil && i + 4 <= Data.length; ++i)
				{
					uint32 V;
					memcpy(&V, Bytes + i, 4);
					if (V == 0x5A6F12E1) // FPakInfo::PakFile_Magic
					{
						bFound = true;
						break;
					}
				}
			}
		}
		[Handle closeAndReturnError:nil];
		return bFound;
	}

	// The player may also copy paks into the app folder with the Files app (no picker, no second copy).
	// Moves every real .pak found in Documents (outside Logs) into Library/VotV/Saved/Paks: same volume,
	// so it is a rename, and the engine mounts that folder at startup.
	void AdoptPaksFromDocuments()
	{
		NSFileManager* Fm = [NSFileManager defaultManager];
		NSString* Docs = DocumentsDir();
		NSString* PakDir = VotVIOS::GetNativePakDir();
		NSDirectoryEnumerator* It = [Fm enumeratorAtPath:Docs];
		NSMutableArray<NSString*>* Found = [NSMutableArray array];
		for (NSString* Rel in It)
		{
			if ([Rel hasPrefix:@"Logs"] || It.level > 4)
			{
				[It skipDescendants];
				continue;
			}
			if ([Rel.pathExtension.lowercaseString isEqualToString:@"pak"])
			{
				[Found addObject:Rel];
			}
		}
		for (NSString* Rel in Found)
		{
			NSString* Src = [Docs stringByAppendingPathComponent:Rel];
			if (!FileHasPakMagic(Src))
			{
				NSLog(@"[VotV] %@ is not an Unreal pak, left where it is", Rel);
				continue;
			}
			NSString* Name = Rel.lastPathComponent;
			if ([Name.lowercaseString hasPrefix:@"votv-windowsnoeditor"] && ![Name.lowercaseString containsString:@"_p"])
			{
				Name = @"VotV-WindowsNoEditor.pak";
			}
			[Fm createDirectoryAtPath:PakDir withIntermediateDirectories:YES attributes:nil error:nil];
			NSString* Dst = [PakDir stringByAppendingPathComponent:Name];
			[Fm removeItemAtPath:Dst error:nil];
			NSError* Err = nil;
			const BOOL bMoved = [Fm moveItemAtPath:Src toPath:Dst error:&Err];
			NSLog(@"[VotV] Adopted %@ -> %@: %d %@", Rel, Dst, bMoved ? 1 : 0, Err ? Err.localizedDescription : @"");
		}
		[[NSURL fileURLWithPath:PakDir isDirectory:YES] setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
	}
}

namespace VotVIOS
{
	static UIAlertController* GProgressAlert = nil;

	static void ShowProgress(int64 Copied, int64 Total)
	{
		const double Pct = Total > 0 ? 100.0 * (double)Copied / (double)Total : 0.0;
		NSString* Text = [NSString stringWithFormat:@"Copying the game file... %.0f%%\nKeep the app open.", Pct];
		dispatch_async(dispatch_get_main_queue(), ^{
			if (GProgressAlert == nil)
			{
				GProgressAlert = [UIAlertController alertControllerWithTitle:@"Importing" message:Text preferredStyle:UIAlertControllerStyleAlert];
				PresentWhenReady(GProgressAlert);
			}
			else
			{
				GProgressAlert.message = Text;
			}
		});
	}

	static void HideProgress(void (^Then)(void))
	{
		dispatch_async(dispatch_get_main_queue(), ^{
			if (GProgressAlert != nil)
			{
				UIAlertController* Alert = GProgressAlert;
				GProgressAlert = nil;
				[Alert dismissViewControllerAnimated:YES completion:Then];
			}
			else if (Then)
			{
				Then();
			}
		});
	}

	void RunPreEngineGate()
	{
		ExportLogs();
		AdoptPaksFromDocuments();
		if (HasInstalledGamePak())
		{
			NSLog(@"[VotV] Game pak found: %@", GetNativeGamePakPath());
			return;
		}
		NSLog(@"[VotV] No game pak in %@; asking the player for it", GetNativePakDir());

		dispatch_semaphore_t Done = dispatch_semaphore_create(0);
		__block void (^Ask)(NSString*) = nil;
		Ask = ^(NSString* Message) {
			ShowPrompt(@"Voices of the Void", Message, ^{
				PresentPakImportPickerOnMainQueue(
					^(int64 Copied, int64 Total) { ShowProgress(Copied, Total); },
					^(EVotVIOSImportResult Result) {
						HideProgress(^{
							if (Result == EVotVIOSImportResult::Ok)
							{
								dispatch_semaphore_signal(Done);
							}
							else
							{
								Ask(ResultText(Result));
							}
						});
					});
			});
		};

		Ask(@"This app does not include the game. Pick your own VotV-WindowsNoEditor.pak "
			@"(free from mrdrnose.itch.io, PC version, WindowsNoEditor/VotV/Content/Paks). "
			@"It is copied into the app once. You can also copy it into the VotV folder with the Files app and restart.");

		dispatch_semaphore_wait(Done, DISPATCH_TIME_FOREVER);
		Ask = nil;
		NSLog(@"[VotV] Game pak imported: %@", GetNativeGamePakPath());
	}

	void OnPreInitFailed(int32 ErrorLevel)
	{
		ExportLogs();
		NSString* Text = [NSString stringWithFormat:
			@"The engine stopped during startup (code %d). The log is in the Files app: On My iPhone > VotV > Logs. "
			@"Please send VotV.log to the developer.", ErrorLevel];
		dispatch_async(dispatch_get_main_queue(), ^{
			UIAlertController* Alert = [UIAlertController alertControllerWithTitle:@"Startup failed" message:Text preferredStyle:UIAlertControllerStyleAlert];
			PresentWhenReady(Alert);
		});
	}

	void RunFirstRunGateBlocking()
	{
		if (HasInstalledGamePak())
		{
			// Normally the engine already mounted it from ProjectSavedDir()/Paks at startup.
			MountInstalledGamePak();
			return;
		}

		UE_LOG(LogVotVIOSFirstRun, Display, TEXT("No game pak in %s; asking the player to import their own copy."), *GetImportedPakDir());

		FEvent* Done = FPlatformProcess::GetSynchEventFromPool(false);
		__block void (^Ask)(NSString*) = nil;

		// The import callbacks run through AsyncTask(GameThread), which cannot run while the game thread
		// is blocked here. So this gate uses its own main-queue callbacks instead: the delegate wrappers
		// below only touch UIKit and the FEvent.
		Ask = ^(NSString* Message) {
			ShowPrompt(@"Voices of the Void", Message, ^{
				PresentPakImportPickerOnMainQueue(
					^(int64 Copied, int64 Total) { ShowProgress(Copied, Total); },
					^(EVotVIOSImportResult Result) {
						HideProgress(^{
							if (Result == EVotVIOSImportResult::Ok)
							{
								Done->Trigger();
							}
							else
							{
								Ask(ResultText(Result));
							}
						});
					});
			});
		};

		Ask(@"This app does not include the game. Pick your own VotV-WindowsNoEditor.pak "
			@"(free from mrdrnose.itch.io, PC version) in the Files app. It is copied into the app once.");

		Done->Wait();
		FPlatformProcess::ReturnSynchEventToPool(Done);
		Ask = nil;

		MountInstalledGamePak();
	}
}

// Defined in the engine fork (Runtime/Launch/Private/IOS/LaunchIOS.cpp); filled in before main() runs.
extern void (*GVotVIOSPreEngineInitHook)();
extern void (*GVotVIOSPreInitFailedHook)(int32 ErrorLevel);

namespace
{
	void PreEngineInitHook() { VotVIOS::RunPreEngineGate(); }
	void PreInitFailedHook(int32 ErrorLevel) { VotVIOS::OnPreInitFailed(ErrorLevel); }

	struct FVotVIOSLaunchHooks
	{
		FVotVIOSLaunchHooks()
		{
			GVotVIOSPreEngineInitHook = &PreEngineInitHook;
			GVotVIOSPreInitFailedHook = &PreInitFailedHook;
		}
	} GVotVIOSLaunchHooks;
}

#endif // PLATFORM_IOS
