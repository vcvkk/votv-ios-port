// Bodies for the /Script/RuntimeAudioImporter stand-in. Clean-room. Only the calls VotV content makes:
// a capturable (microphone) sound wave that stays silent until real capture is written, and an empty device list.
#include "RuntimeAudioImporterStandin.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, RuntimeAudioImporter)
DEFINE_LOG_CATEGORY_STATIC(LogRuntimeAudioImporterStandin, Log, All);

bool UImportedSoundWave::RewindPlaybackTime(float PlaybackTime)
{
	// Procedural waves here hold no buffered PCM yet, so there is nothing to seek in.
	return PlaybackTime <= 0.f;
}

bool UImportedSoundWave::SetInitialDesiredSampleRate(int32 DesiredSampleRate)
{
	if (DesiredSampleRate <= 0)
	{
		return false;
	}
	SetSampleRate(DesiredSampleRate);
	return true;
}

UCapturableSoundWave* UCapturableSoundWave::CreateCapturableSoundWave()
{
	UE_LOG(LogRuntimeAudioImporterStandin, Log, TEXT("CreateCapturableSoundWave: microphone capture not implemented on this platform yet; the wave stays silent"));
	UCapturableSoundWave* Wave = NewObject<UCapturableSoundWave>();
	Wave->NumChannels = 1;
	Wave->SetSampleRate(48000);
	Wave->Duration = INDEFINITELY_LOOPING_DURATION;
	Wave->bLooping = false;
	return Wave;
}

void UCapturableSoundWave::GetAvailableAudioInputDevices(const FOnGetAvailableAudioInputDevicesResult& Result)
{
	Result.ExecuteIfBound(TArray<FRuntimeAudioInputDeviceInfo>());
}
