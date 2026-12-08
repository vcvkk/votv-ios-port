// First-run gate for iOS: make sure the player's own game pak is in the sandbox before the engine
// needs /Game content. Compiled only for iOS (UBT IOS/ folder rule). NOT built, NOT run on a device.
//
// Why it blocks in StartupModule: VotV_Mobile loads in the Default phase, which runs during
// FEngineLoop::PreInit, before GEngine->Init() resolves GameInstanceClass (/Game/main/mainGameInstance)
// and before GEngine->Start() browses to GameDefaultMap (/Game/maps/preLoad). Without the pak both
// are missing and the engine stops with "Failed to enter ...". The Android port solves the same problem
// in Java before the native activity starts; on iOS there is no such earlier hook we own.
//
// TODO(verify) on a device: that IOSController's view is on screen at this point (we present over it),
// and that the watchdog does not kill the app while the game thread waits (it should not: the main
// thread stays responsive, only the game thread waits).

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

	UIViewController* TopController()
	{
		UIViewController* Top = [IOSAppDelegate GetDelegate].IOSController;
		while (Top.presentedViewController != nil)
		{
			Top = Top.presentedViewController;
		}
		return Top;
	}

	// Shows the explanation (or the last error) with one button that opens the picker.
	void ShowPrompt(NSString* Title, NSString* Message, void (^OnPick)(void))
	{
		dispatch_async(dispatch_get_main_queue(), ^{
			UIAlertController* Alert = [UIAlertController alertControllerWithTitle:Title message:Message preferredStyle:UIAlertControllerStyleAlert];
			[Alert addAction:[UIAlertAction actionWithTitle:@"Choose file" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) { OnPick(); }]];
			[TopController() presentViewController:Alert animated:YES completion:nil];
		});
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
				[TopController() presentViewController:GProgressAlert animated:YES completion:nil];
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

#endif // PLATFORM_IOS
