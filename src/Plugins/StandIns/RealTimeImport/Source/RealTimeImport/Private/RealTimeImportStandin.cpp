// Bodies for the /Script/RealTimeImport stand-in. Clean-room: written from the function names and parameters only,
// on top of engine APIs. Files, images and render-target export work; mesh import is not implemented yet.
// The async nodes finish inside Activate (the work is small and the texture must be made on the game thread).
#include "RealTimeImportStandin.h"
#include "Modules/ModuleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, RealTimeImport)
DEFINE_LOG_CATEGORY_STATIC(LogRealTimeImportStandin, Log, All);

namespace
{
	// E_gd: relative to the game's directory (the platform layer maps writes into the app sandbox); E_ad: absolute.
	FString Resolve(ERTIDirectoryType Type, const FString& Path)
	{
		return Type == ERTIDirectoryType::E_ad ? Path : FPaths::Combine(FPaths::ProjectDir(), Path);
	}

	IPlatformFile& PF() { return FPlatformFileManager::Get().GetPlatformFile(); }

	IImageWrapperModule& Wrappers()
	{
		return FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	}

	bool DoLoadFile(ERTIDirectoryType Type, const FString& FilePath, FString& FileName, TArray<uint8>& Bytes, int32& ErrorCode, FString& ErrorMessage)
	{
		const FString Full = Resolve(Type, FilePath);
		FileName = FPaths::GetCleanFilename(Full);
		Bytes.Reset();
		if (!PF().FileExists(*Full))
		{
			ErrorCode = 1;
			ErrorMessage = FString::Printf(TEXT("File not found: %s"), *Full);
			return false;
		}
		if (!FFileHelper::LoadFileToArray(Bytes, *Full, FILEREAD_Silent))
		{
			ErrorCode = 2;
			ErrorMessage = FString::Printf(TEXT("Could not read: %s"), *Full);
			return false;
		}
		ErrorCode = 0;
		ErrorMessage.Reset();
		return true;
	}

	bool DoSaveFile(ERTIDirectoryType Type, const FString& FilePath, bool bCreateDirectories, bool bOverwrite, const TArray<uint8>& Bytes, FString& FileName, FString& FullPath, int32& ErrorCode, FString& ErrorMessage)
	{
		FullPath = Resolve(Type, FilePath);
		FileName = FPaths::GetCleanFilename(FullPath);
		const FString Dir = FPaths::GetPath(FullPath);
		if (!PF().DirectoryExists(*Dir))
		{
			if (!bCreateDirectories || !PF().CreateDirectoryTree(*Dir))
			{
				ErrorCode = 1;
				ErrorMessage = FString::Printf(TEXT("Directory does not exist: %s"), *Dir);
				return false;
			}
		}
		if (!bOverwrite && PF().FileExists(*FullPath))
		{
			ErrorCode = 2;
			ErrorMessage = FString::Printf(TEXT("File exists: %s"), *FullPath);
			return false;
		}
		if (!FFileHelper::SaveArrayToFile(Bytes, *FullPath))
		{
			ErrorCode = 3;
			ErrorMessage = FString::Printf(TEXT("Could not write: %s"), *FullPath);
			return false;
		}
		ErrorCode = 0;
		ErrorMessage.Reset();
		return true;
	}

	UTexture2D* DoLoadImage(const FString& Name, const TArray<uint8>& Bytes, TEnumAsByte<TextureCompressionSettings> Compression, bool bSRGB, ERTIERGBFormat RgbFormat, int32& ErrorCode, FString& ErrorMessage)
	{
		const EImageFormat Format = Bytes.Num() > 0 ? Wrappers().DetectImageFormat(Bytes.GetData(), Bytes.Num()) : EImageFormat::Invalid;
		TSharedPtr<IImageWrapper> Wrapper = Format != EImageFormat::Invalid ? Wrappers().CreateImageWrapper(Format) : nullptr;
		TArray<uint8> Raw;
		const ERGBFormat Want = RgbFormat == ERTIERGBFormat::E_RGBA ? ERGBFormat::RGBA : ERGBFormat::BGRA;
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Wrapper->GetRaw(Want, 8, Raw))
		{
			ErrorCode = 1;
			ErrorMessage = FString::Printf(TEXT("Not a readable image: %s"), *Name);
			return nullptr;
		}
		const int32 W = Wrapper->GetWidth(), H = Wrapper->GetHeight();
		UTexture2D* Tex = UTexture2D::CreateTransient(W, H, Want == ERGBFormat::RGBA ? PF_R8G8B8A8 : PF_B8G8R8A8);
		if (!Tex)
		{
			ErrorCode = 2;
			ErrorMessage = TEXT("Could not create the texture");
			return nullptr;
		}
		void* Dest = Tex->PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dest, Raw.GetData(), FMath::Min<int64>(Raw.Num(), (int64)W * H * 4));
		Tex->PlatformData->Mips[0].BulkData.Unlock();
		Tex->CompressionSettings = Compression;
		Tex->SRGB = bSRGB;
		Tex->UpdateResource();
		ErrorCode = 0;
		ErrorMessage.Reset();
		return Tex;
	}
}

// ---------------------------------------------------------------- file functions

bool UFileFunctionsRealTimeImport::createDirectory(ERTIDirectoryType directoryType, FString path)
{
	const FString Full = Resolve(directoryType, path);
	return PF().DirectoryExists(*Full) || PF().CreateDirectoryTree(*Full);
}

bool UFileFunctionsRealTimeImport::deleteFile(ERTIDirectoryType directoryType, FString filePath)
{
	const FString Full = Resolve(directoryType, filePath);
	return PF().FileExists(*Full) && PF().DeleteFile(*Full);
}

bool UFileFunctionsRealTimeImport::directoryExists(ERTIDirectoryType directoryType, FString path)
{
	return PF().DirectoryExists(*Resolve(directoryType, path));
}

bool UFileFunctionsRealTimeImport::fileExists(ERTIDirectoryType directoryType, FString filePath)
{
	return PF().FileExists(*Resolve(directoryType, filePath));
}

TArray<uint8> UFileFunctionsRealTimeImport::readBytesFromFile(ERTIDirectoryType directoryType, FString filePath, bool& success)
{
	TArray<uint8> Bytes;
	success = FFileHelper::LoadFileToArray(Bytes, *Resolve(directoryType, filePath), FILEREAD_Silent);
	return Bytes;
}

void UFileFunctionsRealTimeImport::readStringFromFile(ERTIDirectoryType directoryType, FString filePath, bool& success, FString& data)
{
	data.Reset();
	success = FFileHelper::LoadFileToString(data, *Resolve(directoryType, filePath));
}

void UFileFunctionsRealTimeImport::writeBytesToFile(ERTIDirectoryType directoryType, FString filePath, TArray<uint8> bytes, bool& success)
{
	const FString Full = Resolve(directoryType, filePath);
	PF().CreateDirectoryTree(*FPaths::GetPath(Full));
	success = FFileHelper::SaveArrayToFile(bytes, *Full);
}

void UFileFunctionsRealTimeImport::writeStringToFile(ERTIDirectoryType directoryType, FString data, FString filePath, bool& success)
{
	const FString Full = Resolve(directoryType, filePath);
	PF().CreateDirectoryTree(*FPaths::GetPath(Full));
	success = FFileHelper::SaveStringToFile(data, *Full, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

// ---------------------------------------------------------------- async nodes

URealTimeImportAsyncNodeLoadFile* URealTimeImportAsyncNodeLoadFile::LoadFileAsyncNode(ERTIDirectoryType directoryType, FString filePath)
{
	URealTimeImportAsyncNodeLoadFile* Node = NewObject<URealTimeImportAsyncNodeLoadFile>();
	Node->DirectoryType = directoryType;
	Node->FilePath = filePath;
	return Node;
}

void URealTimeImportAsyncNodeLoadFile::Activate()
{
	FString FileName, Message;
	TArray<uint8> Bytes;
	int32 Code = 0;
	if (DoLoadFile(DirectoryType, FilePath, FileName, Bytes, Code, Message))
	{
		OnSuccess.Broadcast(FileName, Bytes, Code, Message);
	}
	else
	{
		OnFail.Broadcast(FileName, Bytes, Code, Message);
	}
	SetReadyToDestroy();
}

URealTimeImportAsyncNodeLoadImageBytes* URealTimeImportAsyncNodeLoadImageBytes::LoadImageBytesAsyncNode(FString name, TArray<uint8> bytes, TEnumAsByte<TextureCompressionSettings> compressionSettings, bool SRGB, bool createMipMaps, ERTIERGBFormat rgbFormat)
{
	URealTimeImportAsyncNodeLoadImageBytes* Node = NewObject<URealTimeImportAsyncNodeLoadImageBytes>();
	Node->Name = name;
	Node->Bytes = MoveTemp(bytes);
	Node->CompressionSettings = compressionSettings;
	Node->bSRGB = SRGB;
	Node->bCreateMipMaps = createMipMaps;
	Node->RgbFormat = rgbFormat;
	return Node;
}

void URealTimeImportAsyncNodeLoadImageBytes::Activate()
{
	int32 Code = 0;
	FString Message;
	UTexture2D* Tex = DoLoadImage(Name, Bytes, CompressionSettings, bSRGB, RgbFormat, Code, Message);
	Bytes.Empty();
	if (Tex)
	{
		OnSuccess.Broadcast(Tex, Code, Message);
	}
	else
	{
		OnFail.Broadcast(nullptr, Code, Message);
	}
	SetReadyToDestroy();
}

URealTimeImportAsyncNodeSaveFile* URealTimeImportAsyncNodeSaveFile::SaveFileAsyncNode(ERTIDirectoryType directoryType, FString filePath, TArray<uint8> bytes, bool createDirectories, bool overwriteFile)
{
	URealTimeImportAsyncNodeSaveFile* Node = NewObject<URealTimeImportAsyncNodeSaveFile>();
	Node->DirectoryType = directoryType;
	Node->FilePath = filePath;
	Node->Bytes = MoveTemp(bytes);
	Node->bCreateDirectories = createDirectories;
	Node->bOverwriteFile = overwriteFile;
	return Node;
}

void URealTimeImportAsyncNodeSaveFile::Activate()
{
	FString FileName, FullPath, Message;
	int32 Code = 0;
	const bool bOk = DoSaveFile(DirectoryType, FilePath, bCreateDirectories, bOverwriteFile, Bytes, FileName, FullPath, Code, Message);
	Bytes.Empty();
	if (bOk)
	{
		OnSuccess.Broadcast(FileName, FullPath, Code, Message);
	}
	else
	{
		OnFail.Broadcast(FileName, FullPath, Code, Message);
	}
	SetReadyToDestroy();
}

// ---------------------------------------------------------------- library

void URealTimeImportBPLibrary::breakMaterialStruct(FRTIMaterialStruct materialData, bool& hasTexture, FString& materialName, FString& textureName, TArray<FRTITextureStruct>& textures, FColor& ambient, FColor& diffuse, FColor& specular, float& specularExponent, float& dissolved, float& dissolvedInverted)
{
	hasTexture = materialData.textures.Num() > 0 || !materialData.textureName.IsEmpty();
	materialName = materialData.materialName;
	textureName = materialData.textureName;
	materialData.textures.GenerateValueArray(textures);
	ambient = materialData.ambient;
	diffuse = materialData.diffuse;
	specular = materialData.specular;
	specularExponent = materialData.specularExponent;
	dissolved = materialData.dissolved;
	dissolvedInverted = materialData.dissolvedInverted;
}

void URealTimeImportBPLibrary::breakMeshStruct(FRTIMeshStruct meshStruct, FString& geometryName, TArray<FVector>& vertices, TArray<int32>& triangles, TArray<FVector>& normals, TArray<FVector2D>& UV0, TArray<FLinearColor>& vertexColors, FRTIMaterialStruct& materialStruct)
{
	geometryName = meshStruct.geometryName;
	vertices = meshStruct.vertices;
	triangles = meshStruct.triangles;
	normals = meshStruct.normals;
	UV0 = meshStruct.UV0;
	vertexColors = meshStruct.vertexColors;
	materialStruct = meshStruct.materialData;
}

void URealTimeImportBPLibrary::breakModelStruct(FRTIModelStruct modelStruct, FString& name, FTransform& relativeTransform, TArray<FRTIMeshStruct>& meshStructs)
{
	name = modelStruct.name;
	relativeTransform = modelStruct.relativeTransform;
	meshStructs = modelStruct.meshStructs;
}

bool URealTimeImportBPLibrary::LoadAllFilesFromDirectory(ERTIDirectoryType directoryType, ERTIFileType fileType, FString dirPath, bool recursiveSearch, int32& count, TArray<FString>& files, TArray<FString>& filePaths)
{
	count = 0;
	files.Reset();
	filePaths.Reset();
	const FString Dir = Resolve(directoryType, dirPath);
	if (!PF().DirectoryExists(*Dir))
	{
		return false;
	}
	static const TCHAR* Ext[] = { TEXT("wav"), TEXT("ogg"), TEXT("png"), TEXT("bmp"), TEXT("jpg"), TEXT("exr"), TEXT("obj"), TEXT("fbx"), TEXT("stl") };
	auto Visit = [&](const TCHAR* Path, bool bIsDirectory)
	{
		if (bIsDirectory)
		{
			return true;
		}
		const FString E = FPaths::GetExtension(Path);
		bool bMatch = fileType == ERTIFileType::E_all;
		if (!bMatch && (uint8)fileType < UE_ARRAY_COUNT(Ext))
		{
			bMatch = E.Equals(Ext[(uint8)fileType], ESearchCase::IgnoreCase) || (fileType == ERTIFileType::E_jpg && E.Equals(TEXT("jpeg"), ESearchCase::IgnoreCase));
		}
		if (bMatch)
		{
			files.Add(FPaths::GetCleanFilename(Path));
			filePaths.Add(Path);
		}
		return true;
	};
	if (recursiveSearch)
	{
		PF().IterateDirectoryRecursively(*Dir, Visit);
	}
	else
	{
		PF().IterateDirectory(*Dir, Visit);
	}
	count = files.Num();
	return true;
}

void URealTimeImportBPLibrary::LoadFile(ERTIDirectoryType directoryType, FString filePath, FString& fileName, TArray<uint8>& bytes, int32& errorCode, FString& errorMessage)
{
	DoLoadFile(directoryType, filePath, fileName, bytes, errorCode, errorMessage);
}

void URealTimeImportBPLibrary::LoadImageBytes(FString name, TArray<uint8> bytes, UTexture2D*& texture, int32& errorCode, FString& errorMessage, TEnumAsByte<TextureCompressionSettings> compressionSettings, bool SRGB, bool createMipMaps, ERTIERGBFormat rgbFormat)
{
	texture = DoLoadImage(name, bytes, compressionSettings, SRGB, rgbFormat, errorCode, errorMessage);
}

void URealTimeImportBPLibrary::LoadImageFile(ERTIDirectoryType directoryType, FString filePath, UTexture2D*& texture, FString& fileName, int32& errorCode, FString& errorMessage, TEnumAsByte<TextureCompressionSettings> compressionSettings, bool SRGB, bool createMipMaps, ERTIERGBFormat rgbFormat)
{
	texture = nullptr;
	TArray<uint8> Bytes;
	if (DoLoadFile(directoryType, filePath, fileName, Bytes, errorCode, errorMessage))
	{
		texture = DoLoadImage(fileName, Bytes, compressionSettings, SRGB, rgbFormat, errorCode, errorMessage);
	}
}

void URealTimeImportBPLibrary::LoadMeshFile(ERTIMeshType fileType, ERTIDirectoryType directoryType, FString filePath, bool& success, FString& successMessage, TArray<FRTIModelStruct>& modelStructs, ERTICoordinateSystem coordinateSystem, bool autoDetectionNormalMap, bool useSRGB, bool createMipMaps, ERTIERGBFormat rgbFormat)
{
	UE_LOG(LogRealTimeImportStandin, Warning, TEXT("LoadMeshFile: mesh import is not implemented in this port yet (%s)"), *filePath);
	success = false;
	successMessage = TEXT("Mesh import is not available in this build");
	modelStructs.Reset();
}

void URealTimeImportBPLibrary::SaveFile(ERTIDirectoryType directoryType, FString filePath, bool createDirectories, bool overwriteFile, TArray<uint8> bytes, FString& fileName, FString& fullPath, int32& errorCode, FString& errorMessage)
{
	DoSaveFile(directoryType, filePath, createDirectories, overwriteFile, bytes, fileName, fullPath, errorCode, errorMessage);
}

TArray<uint8> URealTimeImportBPLibrary::textureRenderTarget2D_ToByteArray(bool& success, FString& errorMessage, UTextureRenderTarget2D* textureRenderTarget2D, ERTIExportImageType type, int32 quality)
{
	TArray<uint8> Out;
	success = false;
	errorMessage.Reset();
	FTextureRenderTargetResource* Res = textureRenderTarget2D ? textureRenderTarget2D->GameThread_GetRenderTargetResource() : nullptr;
	TArray<FColor> Pixels;
	if (!Res || !Res->ReadPixels(Pixels))
	{
		errorMessage = TEXT("Could not read the render target");
		return Out;
	}
	const int32 W = textureRenderTarget2D->SizeX, H = textureRenderTarget2D->SizeY;
	EImageFormat Format = EImageFormat::PNG;
	switch (type)
	{
	case ERTIExportImageType::E_bmp: Format = EImageFormat::BMP; break;
	case ERTIExportImageType::E_jpg: Format = EImageFormat::JPEG; break;
	case ERTIExportImageType::E_exr: Format = EImageFormat::EXR; break;
	default: break;
	}
	TSharedPtr<IImageWrapper> Wrapper = Wrappers().CreateImageWrapper(Format);
	if (!Wrapper.IsValid() || Pixels.Num() != W * H || !Wrapper->SetRaw(Pixels.GetData(), (int64)Pixels.Num() * sizeof(FColor), W, H, ERGBFormat::BGRA, 8))
	{
		errorMessage = TEXT("Could not encode the image");
		return Out;
	}
	const TArray64<uint8>& Compressed = Wrapper->GetCompressed(quality > 0 ? FMath::Clamp(quality, 1, 100) : 0);
	Out.Append(Compressed.GetData(), (int32)Compressed.Num());
	success = Out.Num() > 0;
	return Out;
}
