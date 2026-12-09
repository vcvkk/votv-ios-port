// Bodies for the /Script/FileSDK stand-in. Clean-room: written from the function names and parameters only.
#include "FileSDKStandin.h"
#include "Modules/ModuleManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, FileSDK)

namespace
{
	IPlatformFile& PF() { return FPlatformFileManager::Get().GetPlatformFile(); }

	FFileSDKFileInfo MakeInfo(const FString& Path, const FFileStatData& Stat)
	{
		FFileSDKFileInfo Info;
		Info.AbsolutePath = FPaths::ConvertRelativePathToFull(Path);
		Info.Filename = FPaths::GetCleanFilename(Path);
		Info.CreationTime = Stat.CreationTime;
		Info.AccessTime = Stat.AccessTime;
		Info.ModificationTime = Stat.ModificationTime;
		Info.FileSize = Stat.FileSize;
		Info.bIsDirectory = Stat.bIsDirectory;
		Info.bIsReadOnly = Stat.bIsReadOnly;
		Info.bIsValid = Stat.bIsValid;
		return Info;
	}
}

bool UFileSDKBPLibrary::CreateDirectory(FString DirectoryName, bool CreateDirectoryTree)
{
	if (PF().DirectoryExists(*DirectoryName))
	{
		return true;
	}
	return CreateDirectoryTree ? PF().CreateDirectoryTree(*DirectoryName) : PF().CreateDirectory(*DirectoryName);
}

void UFileSDKBPLibrary::CreateFile(FString FileName, bool ClearContentsIfExists, bool CreateDirectoryTree)
{
	if (CreateDirectoryTree)
	{
		PF().CreateDirectoryTree(*FPaths::GetPath(FileName));
	}
	if (ClearContentsIfExists || !PF().FileExists(*FileName))
	{
		FFileHelper::SaveStringToFile(FString(), *FileName);
	}
}

bool UFileSDKBPLibrary::DeleteFile(FString FileName)
{
	return PF().FileExists(*FileName) && PF().DeleteFile(*FileName);
}

FString UFileSDKBPLibrary::GetCurrentUsername()
{
	return FString(FPlatformProcess::UserName());
}

TArray<FFileSDKFileInfo> UFileSDKBPLibrary::GetDirectoryContentsWithFileInfo(FString Directory, bool SearchSubfolders)
{
	TArray<FFileSDKFileInfo> Out;
	auto Visit = [&Out](const TCHAR* Path, const FFileStatData& Stat)
	{
		Out.Add(MakeInfo(Path, Stat));
		return true;
	};
	if (SearchSubfolders)
	{
		PF().IterateDirectoryStatRecursively(*Directory, Visit);
	}
	else
	{
		PF().IterateDirectoryStat(*Directory, Visit);
	}
	return Out;
}

void UFileSDKBPLibrary::GetFileOrDirectoryInfo(FString Path, FFileSDKFileInfo& Info)
{
	Info = MakeInfo(Path, PF().GetStatData(*Path));
}

TArray<FString> UFileSDKBPLibrary::GetFilesFromDirectory(FString DirectoryToSearch, FString FilterFilesWithExtension, bool SearchSubfolders, EFileSDKFileType FileType)
{
	TArray<FString> Out;
	FString Ext = FilterFilesWithExtension;
	Ext.RemoveFromStart(TEXT("."));
	auto Visit = [&](const TCHAR* Path, bool bIsDirectory)
	{
		const bool bWantDir = FileType == EFileSDKFileType::Directory;
		if (bIsDirectory == bWantDir && (bIsDirectory || Ext.IsEmpty() || FPaths::GetExtension(Path).Equals(Ext, ESearchCase::IgnoreCase)))
		{
			Out.Add(Path);
		}
		return true;
	};
	if (SearchSubfolders)
	{
		PF().IterateDirectoryRecursively(*DirectoryToSearch, Visit);
	}
	else
	{
		PF().IterateDirectory(*DirectoryToSearch, Visit);
	}
	return Out;
}

bool UFileSDKBPLibrary::ReadBytesFromFile(FString FileName, TArray<uint8>& Content)
{
	Content.Reset();
	return FFileHelper::LoadFileToArray(Content, *FileName, FILEREAD_Silent);
}

bool UFileSDKBPLibrary::ReadStringFromFile(FString FileName, FString& Content)
{
	Content.Reset();
	return FFileHelper::LoadFileToString(Content, *FileName);
}

bool UFileSDKBPLibrary::RenameFileOrDirectory(FString Source, FString Destination)
{
	return IFileManager::Get().Move(*Destination, *Source, /*Replace*/ true, /*EvenIfReadOnly*/ true);
}

bool UFileSDKBPLibrary::WriteBytesToFile(FString FileName, TArray<uint8> Content)
{
	PF().CreateDirectoryTree(*FPaths::GetPath(FileName));
	return FFileHelper::SaveArrayToFile(Content, *FileName);
}
