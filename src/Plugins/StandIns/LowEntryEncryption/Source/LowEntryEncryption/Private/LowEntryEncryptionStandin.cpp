// Bodies for the /Script/LowEntryEncryption stand-in. Clean-room: written from the function names and parameters only.
// AES here is self-consistent (what this build encrypts, it decrypts); it is not claimed to read data encrypted by the
// original plugin. RSA is only used by a test Blueprint (test/crypto2) and stays a stub.
#include "LowEntryEncryptionStandin.h"
#include "Modules/ModuleManager.h"
#include "Misc/AES.h"
#include "StandinSha2.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, LowEntryEncryption)
DEFINE_LOG_CATEGORY_STATIC(LogLowEntryEncryptionStandin, Log, All);

#define STANDIN_TODO(Name) { static bool bLogged = false; if (!bLogged) { bLogged = true; UE_LOG(LogLowEntryEncryptionStandin, Warning, TEXT("TODO(stub) %s"), TEXT(Name)); } }

namespace
{
	// Layout before encryption: [uint32 length, little endian][data][SHA-256 of data, if hashed][zero padding to 16].
	FAES::FAESKey KeyFrom(const TArray<uint8>& Key)
	{
		FAES::FAESKey Out;
		StandinSha2::Sha256(Key.GetData(), Key.Num(), Out.Key);
		return Out;
	}
}

TArray<uint8> ULowEntryEncryptionLibrary::EncryptAes(const TArray<uint8>& Data, const TArray<uint8>& Key, const bool AddHash)
{
	TArray<uint8> Buf;
	const uint32 Len = (uint32)Data.Num();
	Buf.Add(Len & 0xff); Buf.Add((Len >> 8) & 0xff); Buf.Add((Len >> 16) & 0xff); Buf.Add((Len >> 24) & 0xff);
	Buf.Append(Data);
	if (AddHash)
	{
		uint8 Hash[32];
		StandinSha2::Sha256(Data.GetData(), Data.Num(), Hash);
		Buf.Append(Hash, 32);
	}
	Buf.AddZeroed(Align(Buf.Num(), FAES::AESBlockSize) - Buf.Num());
	FAES::EncryptData(Buf.GetData(), Buf.Num(), KeyFrom(Key));
	return Buf;
}

TArray<uint8> ULowEntryEncryptionLibrary::DecryptAes(const TArray<uint8>& EncryptedData, const TArray<uint8>& Key, const bool AddedHash)
{
	if (EncryptedData.Num() < (int32)FAES::AESBlockSize || EncryptedData.Num() % FAES::AESBlockSize != 0)
	{
		return TArray<uint8>();
	}
	TArray<uint8> Buf = EncryptedData;
	FAES::DecryptData(Buf.GetData(), Buf.Num(), KeyFrom(Key));
	const uint32 Len = (uint32)Buf[0] | (uint32)Buf[1] << 8 | (uint32)Buf[2] << 16 | (uint32)Buf[3] << 24;
	const int64 Needed = 4 + (int64)Len + (AddedHash ? 32 : 0);
	if (Needed > Buf.Num())
	{
		return TArray<uint8>();
	}
	TArray<uint8> Out(Buf.GetData() + 4, (int32)Len);
	if (AddedHash)
	{
		uint8 Hash[32];
		StandinSha2::Sha256(Out.GetData(), Out.Num(), Hash);
		if (FMemory::Memcmp(Hash, Buf.GetData() + 4 + Len, 32) != 0)
		{
			return TArray<uint8>();
		}
	}
	return Out;
}

void ULowEntryEncryptionLibrary::BytesToRsaPrivateKey(bool& Success, ULowEntryRsaPrivateKey*& PrivateKey, const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::BytesToRsaPrivateKey");
	Success = false;
	PrivateKey = nullptr;
}

void ULowEntryEncryptionLibrary::BytesToRsaPublicKey(bool& Success, ULowEntryRsaPublicKey*& PublicKey, const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::BytesToRsaPublicKey");
	Success = false;
	PublicKey = nullptr;
}

void ULowEntryEncryptionLibrary::GenerateKeysRsa(ULowEntryRsaPublicKey*& PublicKey, ULowEntryRsaPrivateKey*& PrivateKey, const int32 Bits)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::GenerateKeysRsa");
	PublicKey = NewObject<ULowEntryRsaPublicKey>();
	PrivateKey = NewObject<ULowEntryRsaPrivateKey>();
}

TArray<uint8> ULowEntryEncryptionLibrary::RsaPrivateKeyToBytes(ULowEntryRsaPrivateKey* PrivateKey)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::RsaPrivateKeyToBytes");
	return TArray<uint8>();
}

TArray<uint8> ULowEntryEncryptionLibrary::RsaPublicKeyToBytes(ULowEntryRsaPublicKey* PublicKey)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::RsaPublicKeyToBytes");
	return TArray<uint8>();
}

TArray<uint8> ULowEntryEncryptionLibrary::SignRsa(const TArray<uint8>& Hash, ULowEntryRsaPrivateKey* PrivateKey)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::SignRsa");
	return TArray<uint8>();
}

bool ULowEntryEncryptionLibrary::VerifySignatureRsa(const TArray<uint8>& Signature, const TArray<uint8>& ExpectedHash, ULowEntryRsaPublicKey* PublicKey)
{
	STANDIN_TODO("LowEntryEncryptionLibrary::VerifySignatureRsa");
	return false;
}
