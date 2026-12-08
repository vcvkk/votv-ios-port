// Shared helpers for the reconstructed /Script/VotV natives. Clean-room code.
#include "VotVNativeShared.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/Compression.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Package.h"

namespace VotVNative
{
	static const uint8 GMagic[6] = { 'V', 'O', 'T', 'V', 'Z', '1' };

	UWorld* WorldFrom(const UObject* WorldContextObject)
	{
		return (GEngine && WorldContextObject)
			? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
			: nullptr;
	}

	void Compress(const TArray<uint8>& Raw, TArray<uint8>& Out)
	{
		const int32 RawSize = Raw.Num();
		int32 Bound = FCompression::CompressMemoryBound(NAME_Zlib, RawSize);
		Out.SetNumUninitialized(sizeof(GMagic) + sizeof(int64) + Bound);
		FMemory::Memcpy(Out.GetData(), GMagic, sizeof(GMagic));
		const int64 RawSize64 = RawSize;
		FMemory::Memcpy(Out.GetData() + sizeof(GMagic), &RawSize64, sizeof(int64));
		int32 CompressedSize = Bound;
		const int32 Header = sizeof(GMagic) + sizeof(int64);
		if (!FCompression::CompressMemory(NAME_Zlib, Out.GetData() + Header, CompressedSize, Raw.GetData(), RawSize))
		{
			UE_LOG(LogVotVNative, Error, TEXT("[VotV] zlib compression failed (%d bytes)"), RawSize);
			Out.Reset();
			return;
		}
		Out.SetNum(Header + CompressedSize);
	}

	bool Decompress(const TArray<uint8>& In, TArray<uint8>& OutRaw)
	{
		const int32 Header = sizeof(GMagic) + sizeof(int64);
		if (In.Num() < Header || FMemory::Memcmp(In.GetData(), GMagic, sizeof(GMagic)) != 0)
		{
			// Not ours: most likely a blob written by the PC build (format unknown) or an uncompressed one.
			UE_LOG(LogVotVNative, Warning, TEXT("[VotV] blob without VOTVZ1 header (%d bytes), using it as is"), In.Num());
			OutRaw = In;
			return false;
		}
		int64 RawSize64 = 0;
		FMemory::Memcpy(&RawSize64, In.GetData() + sizeof(GMagic), sizeof(int64));
		if (RawSize64 < 0 || RawSize64 > MAX_int32)
		{
			OutRaw.Reset();
			return false;
		}
		OutRaw.SetNumUninitialized((int32)RawSize64);
		if (!FCompression::UncompressMemory(NAME_Zlib, OutRaw.GetData(), (int32)RawSize64, In.GetData() + Header, In.Num() - Header))
		{
			UE_LOG(LogVotVNative, Error, TEXT("[VotV] zlib decompression failed"));
			OutRaw.Reset();
			return false;
		}
		return true;
	}

	void SerializeObject(UObject* Object, bool bSaveGameOnly, TArray<uint8>& OutRaw)
	{
		OutRaw.Reset();
		if (!Object) { return; }
		FMemoryWriter Writer(OutRaw, true);
		FObjectAndNameAsStringProxyArchive Ar(Writer, false);
		Ar.ArIsSaveGame = bSaveGameOnly;
		Ar.ArNoDelta = true;
		Object->Serialize(Ar);
	}

	bool DeserializeObject(UObject* Object, bool bSaveGameOnly, const TArray<uint8>& Raw)
	{
		if (!Object || Raw.Num() == 0) { return false; }
		FMemoryReader Reader(Raw, true);
		FObjectAndNameAsStringProxyArchive Ar(Reader, true);
		Ar.ArIsSaveGame = bSaveGameOnly;
		Ar.ArNoDelta = true;
		Object->Serialize(Ar);
		return !Reader.IsError();
	}

	UObject* MakeObjectFromBytes(UClass* Class, const TArray<uint8>& Bytes, bool bCompressed)
	{
		if (!Class) { return nullptr; }
		// TODO(verify): for AActor subclasses the PC build may use another path. A transient NewObject
		// outside any level is enough to read and write tagged properties.
		UObject* Obj = NewObject<UObject>(GetTransientPackage(), Class, NAME_None, RF_Transient);
		TArray<uint8> Raw;
		Unpack(Bytes, bCompressed, Raw);
		DeserializeObject(Obj, true, Raw);
		return Obj;
	}

	void WriteObjectToBytes(UObject* Object, bool bCompressed, TArray<uint8>& OutBytes)
	{
		TArray<uint8> Raw;
		SerializeObject(Object, true, Raw);
		Pack(Raw, bCompressed, OutBytes);
	}

	FProperty* FindPropertyByName(const UObject* Object, FName Name)
	{
		return Object ? Object->GetClass()->FindPropertyByName(Name) : nullptr;
	}

	FString ExportPropertyValue(const UObject* Object, const FProperty* Property)
	{
		FString Out;
		if (Object && Property)
		{
			Property->ExportTextItem(Out, Property->ContainerPtrToValuePtr<void>(Object), nullptr,
				const_cast<UObject*>(Object), PPF_None);
		}
		return Out;
	}

	bool ImportPropertyValue(UObject* Object, const FProperty* Property, const FString& Value)
	{
		if (!Object || !Property) { return false; }
		return Property->ImportText(*Value, Property->ContainerPtrToValuePtr<void>(Object), PPF_None, Object) != nullptr;
	}
}
