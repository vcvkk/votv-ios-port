// Bodies for the /Script/LowEntryExtendedStandardLibrary stand-in. Clean-room: written from the function names and
// parameters only, on top of engine APIs. Formats that the original defines itself (the byte-data reader, Pearson
// table) are this port's own choices and are not claimed to match the original byte for byte.
#include "LowEntryExtendedStandardLibraryStandin.h"
#include "Modules/ModuleManager.h"
#include "Misc/Base64.h"
#include "Misc/SecureHash.h"
#include "Internationalization/Regex.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Sound/SoundClass.h"
#include "LatentActions.h"
#include "GeneralProjectSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Algo/StableSort.h"
#include "StandinSha2.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, LowEntryExtendedStandardLibrary)
DEFINE_LOG_CATEGORY_STATIC(LogLowEntryESLStandin, Log, All);

namespace
{
	void Range(int32 Num, int32 Index, int32 Length, int32& Start, int32& Count)
	{
		Start = FMath::Clamp(Index, 0, Num);
		Count = FMath::Clamp(Length, 0, Num - Start);
	}

	TArray<uint8> Slice(const TArray<uint8>& A, int32 Index, int32 Length)
	{
		int32 Start, Count;
		Range(A.Num(), Index, Length, Start, Count);
		return TArray<uint8>(A.GetData() + Start, Count);
	}

	void Md5(const uint8_t* D, size_t L, uint8_t* O) { FMD5 M; M.Update(D, (uint64)L); M.Final(O); }
	void Sha1(const uint8_t* D, size_t L, uint8_t* O) { FSHA1::HashBuffer(D, (uint64)L, O); }

	EImageFormat ToEngine(ELowEntryImageFormat F)
	{
		switch (F)
		{
		case ELowEntryImageFormat::PNG: return EImageFormat::PNG;
		case ELowEntryImageFormat::JPEG: return EImageFormat::JPEG;
		case ELowEntryImageFormat::GrayscaleJPEG: return EImageFormat::GrayscaleJPEG;
		case ELowEntryImageFormat::BMP: return EImageFormat::BMP;
		case ELowEntryImageFormat::ICO: return EImageFormat::ICO;
		case ELowEntryImageFormat::EXR: return EImageFormat::EXR;
		case ELowEntryImageFormat::ICNS: return EImageFormat::ICNS;
		default: return EImageFormat::Invalid;
		}
	}

	IImageWrapperModule& Wrappers()
	{
		return FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	}

	// Decodes to BGRA8. Invalid format means "detect from the bytes".
	bool Decode(const TArray<uint8>& Bytes, ELowEntryImageFormat Format, TArray<uint8>& Raw, int32& W, int32& H)
	{
		if (Bytes.Num() == 0)
		{
			return false;
		}
		EImageFormat F = ToEngine(Format);
		if (F == EImageFormat::Invalid || F == EImageFormat::GrayscaleJPEG)
		{
			F = Wrappers().DetectImageFormat(Bytes.GetData(), Bytes.Num());
		}
		if (F == EImageFormat::Invalid)
		{
			return false;
		}
		TSharedPtr<IImageWrapper> Wrapper = Wrappers().CreateImageWrapper(F);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
		{
			return false;
		}
		W = Wrapper->GetWidth();
		H = Wrapper->GetHeight();
		return Raw.Num() == W * H * 4;
	}

	bool Encode(int32 W, int32 H, const TArray<FColor>& Pixels, ELowEntryImageFormat Format, int32 Quality, TArray<uint8>& Out)
	{
		Out.Reset();
		if (W <= 0 || H <= 0 || Pixels.Num() < W * H)
		{
			return false;
		}
		const EImageFormat F = ToEngine(Format);
		if (F == EImageFormat::Invalid)
		{
			return false;
		}
		TSharedPtr<IImageWrapper> Wrapper = Wrappers().CreateImageWrapper(F);
		if (!Wrapper.IsValid())
		{
			return false;
		}
		bool bSet;
		if (F == EImageFormat::GrayscaleJPEG)
		{
			TArray<uint8> Gray;
			Gray.SetNumUninitialized(W * H);
			for (int32 i = 0; i < W * H; ++i)
			{
				const FColor& C = Pixels[i];
				Gray[i] = (uint8)FMath::Clamp(FMath::RoundToInt(0.299f * C.R + 0.587f * C.G + 0.114f * C.B), 0, 255);
			}
			bSet = Wrapper->SetRaw(Gray.GetData(), Gray.Num(), W, H, ERGBFormat::Gray, 8);
		}
		else
		{
			bSet = Wrapper->SetRaw(Pixels.GetData(), (int64)W * H * sizeof(FColor), W, H, ERGBFormat::BGRA, 8);
		}
		if (!bSet)
		{
			return false;
		}
		const TArray64<uint8>& Compressed = Wrapper->GetCompressed(Quality > 0 ? FMath::Clamp(Quality, 1, 100) : 0);
		Out.Append(Compressed.GetData(), (int32)Compressed.Num());
		return Out.Num() > 0;
	}

	UTexture2D* MakeTexture(const TArray<uint8>& Raw, int32 W, int32 H)
	{
		UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (!Tex)
		{
			return nullptr;
		}
		void* Dest = Tex->PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dest, Raw.GetData(), Raw.Num());
		Tex->PlatformData->Mips[0].BulkData.Unlock();
		Tex->UpdateResource();
		return Tex;
	}

	bool ReadRenderTarget(UTextureRenderTarget2D* RT, int32& W, int32& H, TArray<FColor>& Pixels)
	{
		W = H = 0;
		Pixels.Reset();
		if (!RT)
		{
			return false;
		}
		FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
		if (!Res || !Res->ReadPixels(Pixels))
		{
			return false;
		}
		W = RT->SizeX;
		H = RT->SizeY;
		return Pixels.Num() == W * H;
	}

	class FStandinDelayFrames : public FPendingLatentAction
	{
	public:
		int32 FramesLeft;
		FName ExecutionFunction;
		int32 OutputLink;
		FWeakObjectPtr CallbackTarget;

		FStandinDelayFrames(int32 Frames, const FLatentActionInfo& Info)
			: FramesLeft(Frames), ExecutionFunction(Info.ExecutionFunction), OutputLink(Info.Linkage), CallbackTarget(Info.CallbackTarget)
		{
		}

		virtual void UpdateOperation(FLatentResponse& Response) override
		{
			--FramesLeft;
			Response.FinishAndTriggerIf(FramesLeft <= 0, ExecutionFunction, OutputLink, CallbackTarget);
		}
	};

	void StartDelayFrames(UObject* WorldContextObject, int32 Frames, const FLatentActionInfo& Info, bool bRetrigger)
	{
		UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
		if (!World)
		{
			return;
		}
		FLatentActionManager& Manager = World->GetLatentActionManager();
		if (FStandinDelayFrames* Existing = Manager.FindExistingAction<FStandinDelayFrames>(Info.CallbackTarget, Info.UUID))
		{
			if (bRetrigger)
			{
				Existing->FramesLeft = Frames;
			}
			return;
		}
		Manager.AddNewAction(Info.CallbackTarget, Info.UUID, new FStandinDelayFrames(Frames, Info));
	}

	UGameViewportClient* GameViewport()
	{
		return GEngine ? GEngine->GameViewport : nullptr;
	}

	// The reader's own encoding (this port's choice): an unsigned count is one byte below 128,
	// otherwise four bytes big endian with the top bit set.
	bool ReadCount(ULowEntryByteDataReader* R, int32& Out)
	{
		if (R->Position >= R->Bytes.Num())
		{
			return false;
		}
		const uint8 B0 = R->Bytes[R->Position];
		if ((B0 & 0x80) == 0)
		{
			Out = B0;
			R->Position += 1;
			return true;
		}
		if (R->Position + 4 > R->Bytes.Num())
		{
			return false;
		}
		Out = (int32)((uint32)(B0 & 0x7f) << 24 | (uint32)R->Bytes[R->Position + 1] << 16 | (uint32)R->Bytes[R->Position + 2] << 8 | R->Bytes[R->Position + 3]);
		R->Position += 4;
		return true;
	}

	FString JavaStyleToUnreal(const FString& Format)
	{
		struct FToken { const TCHAR* Key; const TCHAR* Value; };
		static const FToken Tokens[] = {
			{ TEXT("yyyy"), TEXT("%Y") }, { TEXT("yy"), TEXT("%y") }, { TEXT("MM"), TEXT("%m") }, { TEXT("dd"), TEXT("%d") },
			{ TEXT("HH"), TEXT("%H") }, { TEXT("hh"), TEXT("%I") }, { TEXT("mm"), TEXT("%M") }, { TEXT("ss"), TEXT("%S") },
			{ TEXT("SSS"), TEXT("%s") }, { TEXT("a"), TEXT("%p") } };
		FString Out;
		int32 i = 0;
		while (i < Format.Len())
		{
			bool bMatched = false;
			for (const auto& T : Tokens)
			{
				const int32 L = FCString::Strlen(T.Key);
				if (FCString::Strncmp(*Format + i, T.Key, L) == 0)
				{
					Out += T.Value;
					i += L;
					bMatched = true;
					break;
				}
			}
			if (!bMatched)
			{
				Out.AppendChar(Format[i++]);
			}
		}
		return Out;
	}
}

// ---------------------------------------------------------------- byte data reader

TArray<bool> ULowEntryByteDataReader::GetBooleanArray()
{
	TArray<bool> Out;
	int32 Count = 0;
	if (!ReadCount(this, Count) || Count <= 0)
	{
		return Out;
	}
	const int32 NumBytes = (Count + 7) / 8;
	if (Position + NumBytes > Bytes.Num())
	{
		Position = Bytes.Num();
		return Out;
	}
	Out.Reserve(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		Out.Add((Bytes[Position + i / 8] >> (7 - i % 8)) & 1);
	}
	Position += NumBytes;
	return Out;
}

TArray<FString> ULowEntryByteDataReader::GetStringUtf8Array()
{
	TArray<FString> Out;
	int32 Count = 0;
	if (!ReadCount(this, Count))
	{
		return Out;
	}
	for (int32 i = 0; i < Count; ++i)
	{
		int32 Len = 0;
		if (!ReadCount(this, Len) || Position + Len > Bytes.Num())
		{
			Position = Bytes.Num();
			break;
		}
		const FUTF8ToTCHAR Conv((const ANSICHAR*)Bytes.GetData() + Position, Len);
		Out.Add(FString(Conv.Length(), Conv.Get()));
		Position += Len;
	}
	return Out;
}

ULowEntryByteDataReader* ULowEntryExtendedStandardLibrary::ByteDataReader_Create(const TArray<uint8>& Bytes, int32 Index, int32 Length)
{
	ULowEntryByteDataReader* Reader = NewObject<ULowEntryByteDataReader>();
	Reader->Bytes = Slice(Bytes, Index, Length);
	Reader->Position = 0;
	return Reader;
}

// ---------------------------------------------------------------- encodings

TArray<uint8> ULowEntryExtendedStandardLibrary::Base64ToBytes(FString Base64)
{
	FString S = Base64.TrimStartAndEnd();
	while (S.Len() % 4 != 0)
	{
		S.AppendChar(TEXT('='));
	}
	TArray<uint8> Out;
	if (!FBase64::Decode(S, Out))
	{
		Out.Reset();
	}
	return Out;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::Base64UrlToBytes(FString Base64Url)
{
	return Base64ToBytes(Base64Url.Replace(TEXT("-"), TEXT("+")).Replace(TEXT("_"), TEXT("/")));
}

FString ULowEntryExtendedStandardLibrary::BytesToBase64(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	return FBase64::Encode(Slice(ByteArray, Index, Length));
}

FString ULowEntryExtendedStandardLibrary::BytesToBase64Url(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	FString S = BytesToBase64(ByteArray, Index, Length).Replace(TEXT("+"), TEXT("-")).Replace(TEXT("/"), TEXT("_"));
	while (S.EndsWith(TEXT("=")))
	{
		S.LeftChopInline(1, false);
	}
	return S;
}

FString ULowEntryExtendedStandardLibrary::BytesToBinary(const TArray<uint8>& ByteArray, const bool AddSpaces, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	FString Out;
	for (int32 i = 0; i < Count; ++i)
	{
		if (AddSpaces && i > 0)
		{
			Out.AppendChar(TEXT(' '));
		}
		for (int32 b = 7; b >= 0; --b)
		{
			Out.AppendChar((ByteArray[Start + i] >> b) & 1 ? TEXT('1') : TEXT('0'));
		}
	}
	return Out;
}

FString ULowEntryExtendedStandardLibrary::BytesToHex(const TArray<uint8>& ByteArray, const bool AddSpaces, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	FString Out;
	for (int32 i = 0; i < Count; ++i)
	{
		if (AddSpaces && i > 0)
		{
			Out.AppendChar(TEXT(' '));
		}
		Out += FString::Printf(TEXT("%02X"), ByteArray[Start + i]);
	}
	return Out;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::HexToBytes(FString Hex)
{
	TArray<uint8> Out;
	int32 Nibble = -1;
	for (TCHAR C : Hex)
	{
		if (!FChar::IsHexDigit(C))
		{
			continue;
		}
		const int32 V = FParse::HexDigit(C);
		if (Nibble < 0)
		{
			Nibble = V;
		}
		else
		{
			Out.Add((uint8)(Nibble << 4 | V));
			Nibble = -1;
		}
	}
	return Out;
}

int32 ULowEntryExtendedStandardLibrary::BytesToInteger(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	Count = FMath::Min(Count, 4);
	uint32 V = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		V = V << 8 | ByteArray[Start + i];
	}
	return (int32)V;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::IntegerToBytes(const int32 Value)
{
	const uint32 V = (uint32)Value;
	return TArray<uint8>({ (uint8)(V >> 24), (uint8)(V >> 16), (uint8)(V >> 8), (uint8)V });
}

FString ULowEntryExtendedStandardLibrary::BytesToStringUtf8(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	if (Count == 0)
	{
		return FString();
	}
	const FUTF8ToTCHAR Conv((const ANSICHAR*)ByteArray.GetData() + Start, Count);
	return FString(Conv.Length(), Conv.Get());
}

TArray<uint8> ULowEntryExtendedStandardLibrary::StringToBytesUtf8(FString String)
{
	const FTCHARToUTF8 Conv(*String);
	return TArray<uint8>((const uint8*)Conv.Get(), Conv.Length());
}

void ULowEntryExtendedStandardLibrary::BitsToByte(const bool Bit1, const bool Bit2, const bool Bit3, const bool Bit4, const bool Bit5, const bool Bit6, const bool Bit7, const bool Bit8, uint8& Byte)
{
	Byte = (uint8)(Bit1 << 7 | Bit2 << 6 | Bit3 << 5 | Bit4 << 4 | Bit5 << 3 | Bit6 << 2 | Bit7 << 1 | (uint8)Bit8);
}

void ULowEntryExtendedStandardLibrary::ByteToBits(const uint8 Byte, bool& Bit1, bool& Bit2, bool& Bit3, bool& Bit4, bool& Bit5, bool& Bit6, bool& Bit7, bool& Bit8)
{
	Bit1 = (Byte >> 7) & 1; Bit2 = (Byte >> 6) & 1; Bit3 = (Byte >> 5) & 1; Bit4 = (Byte >> 4) & 1;
	Bit5 = (Byte >> 3) & 1; Bit6 = (Byte >> 2) & 1; Bit7 = (Byte >> 1) & 1; Bit8 = Byte & 1;
}

void ULowEntryExtendedStandardLibrary::SplitBytes(const TArray<uint8>& ByteArray, const int32 LengthA, TArray<uint8>& A, TArray<uint8>& B)
{
	const int32 N = FMath::Clamp(LengthA, 0, ByteArray.Num());
	A = TArray<uint8>(ByteArray.GetData(), N);
	B = TArray<uint8>(ByteArray.GetData() + N, ByteArray.Num() - N);
}

void ULowEntryExtendedStandardLibrary::GenerateRandomBytes(const int32 Length, TArray<uint8>& ByteArray)
{
	ByteArray.SetNumUninitialized(FMath::Max(Length, 0));
	for (uint8& B : ByteArray)
	{
		B = (uint8)FMath::RandRange(0, 255);
	}
}

// ---------------------------------------------------------------- hashes

TArray<uint8> ULowEntryExtendedStandardLibrary::Sha256(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	TArray<uint8> Out;
	Out.SetNumUninitialized(32);
	StandinSha2::Sha256(ByteArray.GetData() + Start, Count, Out.GetData());
	return Out;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::Sha512(const TArray<uint8>& ByteArray, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	TArray<uint8> Out;
	Out.SetNumUninitialized(64);
	StandinSha2::Sha512(ByteArray.GetData() + Start, Count, Out.GetData());
	return Out;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::HMAC(const TArray<uint8>& ByteArray, const TArray<uint8>& Key, ELowEntryHmacAlgorithm Algorithm, int32 Index, int32 Length)
{
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	const uint8* D = ByteArray.GetData() + Start;
	TArray<uint8> Out;
	switch (Algorithm)
	{
	case ELowEntryHmacAlgorithm::MD5:
		Out.SetNumUninitialized(16);
		StandinSha2::Hmac<64, 16, Md5>(Key.GetData(), Key.Num(), D, Count, Out.GetData());
		break;
	case ELowEntryHmacAlgorithm::SHA1:
		Out.SetNumUninitialized(20);
		StandinSha2::Hmac<64, 20, Sha1>(Key.GetData(), Key.Num(), D, Count, Out.GetData());
		break;
	case ELowEntryHmacAlgorithm::SHA256:
		Out.SetNumUninitialized(32);
		StandinSha2::Hmac<64, 32, StandinSha2::Sha256>(Key.GetData(), Key.Num(), D, Count, Out.GetData());
		break;
	case ELowEntryHmacAlgorithm::SHA512:
		Out.SetNumUninitialized(64);
		StandinSha2::Hmac<128, 64, StandinSha2::Sha512>(Key.GetData(), Key.Num(), D, Count, Out.GetData());
		break;
	}
	return Out;
}

TArray<uint8> ULowEntryExtendedStandardLibrary::Pearson(const TArray<uint8>& ByteArray, const int32 HashLength, int32 Index, int32 Length)
{
	// Pearson hashing over a fixed permutation of 0..255 (built once from a small LCG shuffle).
	static uint8 Table[256];
	static bool bInit = false;
	if (!bInit)
	{
		for (int32 i = 0; i < 256; ++i) Table[i] = (uint8)i;
		uint32 Seed = 0x2545F491u;
		for (int32 i = 255; i > 0; --i)
		{
			Seed = Seed * 1664525u + 1013904223u;
			Swap(Table[i], Table[(Seed >> 8) % (uint32)(i + 1)]);
		}
		bInit = true;
	}
	int32 Start, Count;
	Range(ByteArray.Num(), Index, Length, Start, Count);
	TArray<uint8> Out;
	for (int32 j = 0; j < FMath::Max(HashLength, 0); ++j)
	{
		uint8 H = Table[(uint8)((Count > 0 ? ByteArray[Start] : 0) + j)];
		for (int32 i = 1; i < Count; ++i)
		{
			H = Table[H ^ ByteArray[Start + i]];
		}
		Out.Add(H);
	}
	return Out;
}

// ---------------------------------------------------------------- strings, numbers, sorting

void ULowEntryExtendedStandardLibrary::DateTime_ToString(const FDateTime& DateTime, FString& String, FString Format)
{
	if (Format.IsEmpty())
	{
		String = DateTime.ToString();
		return;
	}
	String = DateTime.ToString(*(Format.Contains(TEXT("%")) ? Format : JavaStyleToUnreal(Format)));
}

bool ULowEntryExtendedStandardLibrary::LessStringString(FString A, FString B)
{
	return A < B;
}

FString ULowEntryExtendedStandardLibrary::RegexReplace(FString String, FString Pattern, FString Replacement)
{
	const FRegexPattern P(Pattern);
	FRegexMatcher M(P, String);
	FString Out;
	int32 Last = 0;
	while (M.FindNext())
	{
		const int32 Begin = M.GetMatchBeginning();
		const int32 End = M.GetMatchEnding();
		if (Begin < Last)
		{
			break;
		}
		Out += String.Mid(Last, Begin - Last);
		Out += Replacement;
		Last = End;
		if (End == Begin && End >= String.Len())
		{
			break;
		}
	}
	Out += String.Mid(Last);
	return Out;
}

FString ULowEntryExtendedStandardLibrary::RemoveCharactersExcept(FString String, const bool KeepLowercaseAZ, const bool KeepUppercaseAZ, const bool KeepNumbers, FString OtherCharactersToKeep)
{
	FString Out;
	Out.Reserve(String.Len());
	for (TCHAR C : String)
	{
		const bool bKeep = (KeepLowercaseAZ && C >= TEXT('a') && C <= TEXT('z')) || (KeepUppercaseAZ && C >= TEXT('A') && C <= TEXT('Z'))
			|| (KeepNumbers && C >= TEXT('0') && C <= TEXT('9')) || OtherCharactersToKeep.Contains(FString(1, &C), ESearchCase::CaseSensitive);
		if (bKeep)
		{
			Out.AppendChar(C);
		}
	}
	return Out;
}

float ULowEntryExtendedStandardLibrary::RoundDecimals(float Number, int32 Decimals)
{
	const double Scale = FMath::Pow(10.0, (double)FMath::Clamp(Decimals, 0, 9));
	return (float)(FMath::RoundHalfFromZero((double)Number * Scale) / Scale);
}

void ULowEntryExtendedStandardLibrary::SortFloatArrayDirectly(TArray<float>& FloatArray, const bool Reversed)
{
	if (Reversed)
	{
		FloatArray.Sort([](float A, float B) { return A > B; });
	}
	else
	{
		FloatArray.Sort();
	}
}

void ULowEntryExtendedStandardLibrary::SortObjectArrayDirectly(TArray<UObject*>& ObjectArray, FDelegateULowEntryExtendedStandardLibraryCompareObjects Comparator, const bool Reversed)
{
	if (!Comparator.IsBound())
	{
		return;
	}
	Algo::StableSort(ObjectArray, [&](UObject* A, UObject* B)
	{
		bool bResult = false;
		if (Reversed)
		{
			Comparator.Execute(B, A, bResult);
		}
		else
		{
			Comparator.Execute(A, B, bResult);
		}
		return bResult;
	});
}

// ---------------------------------------------------------------- frames, focus, window, mouse

void ULowEntryExtendedStandardLibrary::DelayFrames(UObject* WorldContextObject, int32 Frames, FLatentActionInfo LatentInfo)
{
	StartDelayFrames(WorldContextObject, Frames, LatentInfo, false);
}

void ULowEntryExtendedStandardLibrary::RetriggerableDelayFrames(UObject* WorldContextObject, int32 Frames, FLatentActionInfo LatentInfo)
{
	StartDelayFrames(WorldContextObject, Frames, LatentInfo, true);
}

void ULowEntryExtendedStandardLibrary::ClearAllUserFocus()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().ClearAllUserFocus(EFocusCause::Cleared);
	}
}

void ULowEntryExtendedStandardLibrary::ClearKeyboardFocus()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
	}
}

void ULowEntryExtendedStandardLibrary::GetMousePosition(bool& Success, int32& X, int32& Y)
{
	X = Y = 0;
	FVector2D Pos;
	UGameViewportClient* VC = GameViewport();
	Success = VC && VC->GetMousePosition(Pos);
	if (Success)
	{
		X = FMath::RoundToInt(Pos.X);
		Y = FMath::RoundToInt(Pos.Y);
	}
}

void ULowEntryExtendedStandardLibrary::GetMousePositionInPercentages(bool& Success, float& X, float& Y)
{
	X = Y = 0.f;
	FVector2D Pos, Size;
	UGameViewportClient* VC = GameViewport();
	Success = false;
	if (VC && VC->GetMousePosition(Pos))
	{
		VC->GetViewportSize(Size);
		if (Size.X > 0 && Size.Y > 0)
		{
			X = Pos.X / Size.X;
			Y = Pos.Y / Size.Y;
			Success = true;
		}
	}
}

void ULowEntryExtendedStandardLibrary::SetMousePosition(const int32 X, const int32 Y)
{
	UGameViewportClient* VC = GameViewport();
	if (VC && VC->Viewport)
	{
		VC->Viewport->SetMouse(X, Y);
	}
}

void ULowEntryExtendedStandardLibrary::SetMousePositionInPercentages(const float X, const float Y)
{
	UGameViewportClient* VC = GameViewport();
	if (VC && VC->Viewport)
	{
		const FIntPoint Size = VC->Viewport->GetSizeXY();
		VC->Viewport->SetMouse(FMath::RoundToInt(X * Size.X), FMath::RoundToInt(Y * Size.Y));
	}
}

void ULowEntryExtendedStandardLibrary::GetPrimaryMonitorResolution(int32& Width, int32& Height)
{
	FDisplayMetrics Metrics;
	FDisplayMetrics::RebuildDisplayMetrics(Metrics);
	Width = Metrics.PrimaryDisplayWidth;
	Height = Metrics.PrimaryDisplayHeight;
}

FString ULowEntryExtendedStandardLibrary::GetProjectVersion()
{
	return GetDefault<UGeneralProjectSettings>()->ProjectVersion;
}

void ULowEntryExtendedStandardLibrary::GetWindowMode(bool& Success, bool& Fullscreen, bool& IsFullscreenWindowed)
{
	Success = Fullscreen = IsFullscreenWindowed = false;
	UGameViewportClient* VC = GameViewport();
	TSharedPtr<SWindow> Window = VC ? VC->GetWindow() : nullptr;
	if (Window.IsValid())
	{
		const EWindowMode::Type Mode = Window->GetWindowMode();
		Fullscreen = Mode != EWindowMode::Windowed;
		IsFullscreenWindowed = Mode == EWindowMode::WindowedFullscreen;
		Success = true;
	}
}

void ULowEntryExtendedStandardLibrary::GetWindowSize(bool& Success, int32& Width, int32& Height)
{
	Width = Height = 0;
	UGameViewportClient* VC = GameViewport();
	Success = VC && VC->Viewport;
	if (Success)
	{
		const FIntPoint Size = VC->Viewport->GetSizeXY();
		Width = Size.X;
		Height = Size.Y;
	}
}

bool ULowEntryExtendedStandardLibrary::WithEditor()
{
	return WITH_EDITOR != 0;
}

// ---------------------------------------------------------------- engine objects

void ULowEntryExtendedStandardLibrary::SceneCaptureComponent2D_GetFov(USceneCaptureComponent2D* SceneCaptureComponent2D, float& Fov)
{
	Fov = SceneCaptureComponent2D ? SceneCaptureComponent2D->FOVAngle : 0.f;
}

void ULowEntryExtendedStandardLibrary::SceneCaptureComponent2D_SetFov(USceneCaptureComponent2D* SceneCaptureComponent2D, const float Fov)
{
	if (SceneCaptureComponent2D)
	{
		SceneCaptureComponent2D->FOVAngle = Fov;
	}
}

void ULowEntryExtendedStandardLibrary::SoundClass_SetVolume(USoundClass* SoundClass, const float Volume)
{
	if (SoundClass)
	{
		SoundClass->Properties.Volume = Volume;
	}
}

void ULowEntryExtendedStandardLibrary::TextureUpdateResource(UTexture* Texture)
{
	if (Texture)
	{
		Texture->UpdateResource();
	}
}

// ---------------------------------------------------------------- images

UTexture2D* ULowEntryExtendedStandardLibrary::BytesToImage(const TArray<uint8>& ByteArray, const ELowEntryImageFormat ImageFormat, int32 Index, int32 Length)
{
	TArray<uint8> Raw;
	int32 W = 0, H = 0;
	if (!Decode(Slice(ByteArray, Index, Length), ImageFormat, Raw, W, H))
	{
		return nullptr;
	}
	return MakeTexture(Raw, W, H);
}

UTexture2D* ULowEntryExtendedStandardLibrary::BytesToExistingImage(bool& ReusedGivenTexture2D, UTexture2D* Texture2D, const TArray<uint8>& ByteArray, const ELowEntryImageFormat ImageFormat, int32 Index, int32 Length)
{
	ReusedGivenTexture2D = false;
	TArray<uint8> Raw;
	int32 W = 0, H = 0;
	if (!Decode(Slice(ByteArray, Index, Length), ImageFormat, Raw, W, H))
	{
		return nullptr;
	}
	if (Texture2D && Texture2D->GetSizeX() == W && Texture2D->GetSizeY() == H && Texture2D->GetPixelFormat() == PF_B8G8R8A8)
	{
		uint8* Data = (uint8*)FMemory::Malloc(Raw.Num());
		FMemory::Memcpy(Data, Raw.GetData(), Raw.Num());
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, W, H);
		Texture2D->UpdateTextureRegions(0, 1, Region, W * 4, 4, Data, [](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			FMemory::Free(SrcData);
			delete Regions;
		});
		ReusedGivenTexture2D = true;
		return Texture2D;
	}
	return MakeTexture(Raw, W, H);
}

void ULowEntryExtendedStandardLibrary::PixelsToBytes(const int32 Width, const int32 Height, const TArray<FColor>& Pixels, const ELowEntryImageFormat ImageFormat, TArray<uint8>& ByteArray, const int32 CompressionQuality)
{
	Encode(Width, Height, Pixels, ImageFormat, CompressionQuality, ByteArray);
}

void ULowEntryExtendedStandardLibrary::Texture2DToBytes(UTexture2D* Texture2D, const ELowEntryImageFormat ImageFormat, TArray<uint8>& ByteArray, const int32 CompressionQuality)
{
	ByteArray.Reset();
	if (!Texture2D || !Texture2D->PlatformData || Texture2D->PlatformData->Mips.Num() == 0 || Texture2D->GetPixelFormat() != PF_B8G8R8A8)
	{
		UE_LOG(LogLowEntryESLStandin, Warning, TEXT("Texture2DToBytes: only uncompressed BGRA8 textures with CPU data are supported"));
		return;
	}
	FTexture2DMipMap& Mip = Texture2D->PlatformData->Mips[0];
	const int32 W = Mip.SizeX, H = Mip.SizeY;
	const void* Src = Mip.BulkData.LockReadOnly();
	if (!Src)
	{
		Mip.BulkData.Unlock();
		return;
	}
	TArray<FColor> Pixels((const FColor*)Src, W * H);
	Mip.BulkData.Unlock();
	Encode(W, H, Pixels, ImageFormat, CompressionQuality, ByteArray);
}

void ULowEntryExtendedStandardLibrary::TextureRenderTarget2DToPixels(UTextureRenderTarget2D* TextureRenderTarget2D, int32& Width, int32& Height, TArray<FColor>& Pixels)
{
	ReadRenderTarget(TextureRenderTarget2D, Width, Height, Pixels);
}

void ULowEntryExtendedStandardLibrary::TextureRenderTarget2DToBytes(UTextureRenderTarget2D* TextureRenderTarget2D, const ELowEntryImageFormat ImageFormat, TArray<uint8>& ByteArray, const int32 CompressionQuality)
{
	ByteArray.Reset();
	int32 W, H;
	TArray<FColor> Pixels;
	if (ReadRenderTarget(TextureRenderTarget2D, W, H, Pixels))
	{
		Encode(W, H, Pixels, ImageFormat, CompressionQuality, ByteArray);
	}
}

void ULowEntryExtendedStandardLibrary::SceneCaptureComponent2DToBytes(USceneCaptureComponent2D* SceneCaptureComponent2D, const ELowEntryImageFormat ImageFormat, TArray<uint8>& ByteArray, const int32 CompressionQuality)
{
	ByteArray.Reset();
	if (!SceneCaptureComponent2D || !SceneCaptureComponent2D->TextureTarget)
	{
		return;
	}
	SceneCaptureComponent2D->CaptureScene();
	TextureRenderTarget2DToBytes(SceneCaptureComponent2D->TextureTarget, ImageFormat, ByteArray, CompressionQuality);
}
