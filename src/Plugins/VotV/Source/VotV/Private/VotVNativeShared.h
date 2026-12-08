// Shared helpers for the reconstructed /Script/VotV natives. Clean-room code.
#pragma once

#include "CoreMinimal.h"
#include "UObject/UnrealType.h"

DECLARE_LOG_CATEGORY_EXTERN(LogVotVNative, Log, All);

// Logs once per call site that a native is still a TODO stub, so a run shows which ones the
// Blueprints actually reached. Use at the top of every stub body.
#define VOTV_TODO_STUB(What) \
	do { static bool bVotVStubLogged = false; if (!bVotVStubLogged) { bVotVStubLogged = true; \
		UE_LOG(LogVotVNative, Warning, TEXT("[VotV] TODO stub reached: %s (%s). See docs/ios/NATIVES-VotV.md."), TEXT(What), ANSI_TO_TCHAR(__FUNCTION__)); } } while (0)

namespace VotVNative
{
	class UWorld* WorldFrom(const UObject* WorldContextObject);

	// Byte blobs used by thingsAndStuffLib and CompressedSaveLoadLib.
	// Format of a compressed blob: "VOTVZ1" magic, int64 raw size, zlib stream.
	// TODO(verify): the PC build's format is unknown, so blobs (and saves) made by the PC game do not load here.
	void Compress(const TArray<uint8>& Raw, TArray<uint8>& Out);
	bool Decompress(const TArray<uint8>& In, TArray<uint8>& OutRaw);
	inline bool Unpack(const TArray<uint8>& In, bool bCompressed, TArray<uint8>& OutRaw)
	{
		if (bCompressed) { return Decompress(In, OutRaw); }
		OutRaw = In; return true;
	}
	inline void Pack(const TArray<uint8>& Raw, bool bCompressed, TArray<uint8>& Out)
	{
		if (bCompressed) { Compress(Raw, Out); } else { Out = Raw; }
	}

	// Tagged-property serialization of a UObject through FObjectAndNameAsStringProxyArchive.
	// bSaveGameOnly: only properties flagged SaveGame (UE's usual "save game" convention).
	void SerializeObject(UObject* Object, bool bSaveGameOnly, TArray<uint8>& OutRaw);
	bool DeserializeObject(UObject* Object, bool bSaveGameOnly, const TArray<uint8>& Raw);

	// A transient instance of Class with Bytes applied, for reading and editing properties by name.
	UObject* MakeObjectFromBytes(UClass* Class, const TArray<uint8>& Bytes, bool bCompressed);
	void WriteObjectToBytes(UObject* Object, bool bCompressed, TArray<uint8>& OutBytes);

	FProperty* FindPropertyByName(const UObject* Object, FName Name);
	FString ExportPropertyValue(const UObject* Object, const FProperty* Property);
	bool ImportPropertyValue(UObject* Object, const FProperty* Property, const FString& Value);
}
