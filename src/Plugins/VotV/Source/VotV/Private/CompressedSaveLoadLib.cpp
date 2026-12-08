// /Script/VotV.CompressedSaveLoadLib: function bodies (new in 0.10). Clean-room code.
// A SaveGame object is serialized with UE's own SaveGameToMemory, compressed and written as
// <SavePath>/<SlotName>.<SaveFiletype>. TODO(verify): the PC file format and path rules are unknown,
// so saves copied from the PC game do not load (LoadGameCompressed returns null for them).
#include "CompressedSaveLoadLib.h"
#include "VotVNativeShared.h"

#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString SaveFile(const FString& SavePath, const FString& SlotName, const FString& SaveFiletype)
	{
		// Relative paths go under Saved/ (writable inside the iOS app sandbox); absolute ones are kept.
		FString Dir = SavePath.IsEmpty() ? FPaths::ProjectSavedDir() / TEXT("SaveGames") : SavePath;
		if (FPaths::IsRelative(Dir)) { Dir = FPaths::ProjectSavedDir() / Dir; }
		FString Ext = SaveFiletype;
		Ext.RemoveFromStart(TEXT("."));
		return Dir / (Ext.IsEmpty() ? SlotName : SlotName + TEXT(".") + Ext);
	}
}

bool UCompressedSaveLoadLib::SaveGameCompressed(USaveGame* SaveGameObject, FString SavePath, FString SlotName,
	FString SaveFiletype, int32 UserIndex)
{
	TArray<uint8> Raw;
	if (!SaveGameObject || SlotName.IsEmpty() || !UGameplayStatics::SaveGameToMemory(SaveGameObject, Raw)) { return false; }
	TArray<uint8> Packed;
	VotVNative::Compress(Raw, Packed);
	if (Packed.Num() == 0) { return false; }
	const FString File = SaveFile(SavePath, SlotName, SaveFiletype);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
	return FFileHelper::SaveArrayToFile(Packed, *File);
}

USaveGame* UCompressedSaveLoadLib::LoadGameCompressed(FString SlotName, FString SavePath, FString SaveFiletype, int32 UserIndex)
{
	TArray<uint8> Packed, Raw;
	if (SlotName.IsEmpty() || !FFileHelper::LoadFileToArray(Packed, *SaveFile(SavePath, SlotName, SaveFiletype))) { return nullptr; }
	if (!VotVNative::Decompress(Packed, Raw)) { return nullptr; }
	return UGameplayStatics::LoadGameFromMemory(Raw);
}
