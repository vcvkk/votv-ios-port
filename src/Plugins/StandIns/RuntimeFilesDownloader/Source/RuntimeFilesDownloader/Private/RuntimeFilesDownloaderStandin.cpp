// Bodies for the /Script/RuntimeFilesDownloader stand-in. Clean-room, on top of the engine's HTTP module.
#include "RuntimeFilesDownloaderStandin.h"
#include "Modules/ModuleManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, RuntimeFilesDownloader)

bool URuntimeFilesDownloaderLibrary::SaveStringToFile(FString String, FString Filename)
{
	FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(Filename));
	return FFileHelper::SaveStringToFile(String, *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void UFileToMemoryDownloader::BP_DownloadFileToMemory(FString URL, float Timeout, FString ContentType, const FOnSingleCastDownloadProgress& OnProgress, const FOnSingleCastFileToMemoryDownloadComplete& OnComplete)
{
	if (URL.IsEmpty())
	{
		OnComplete.ExecuteIfBound(TArray<uint8>(), EDownloadToMemoryResult::InvalidURL);
		return;
	}
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetVerb(TEXT("GET"));
	Request->SetURL(URL);
	if (!ContentType.IsEmpty())
	{
		Request->SetHeader(TEXT("Content-Type"), ContentType);
	}
	if (Timeout > 0.f)
	{
		Request->SetTimeout(Timeout);
	}
	Request->OnRequestProgress().BindLambda([OnProgress](FHttpRequestPtr Req, int32 /*Sent*/, int32 Received)
	{
		const FHttpResponsePtr Resp = Req.IsValid() ? Req->GetResponse() : nullptr;
		OnProgress.ExecuteIfBound(Received, Resp.IsValid() ? Resp->GetContentLength() : 0);
	});
	Request->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk)
	{
		if (!bOk || !Resp.IsValid() || !EHttpResponseCodes::IsOk(Resp->GetResponseCode()))
		{
			OnComplete.ExecuteIfBound(TArray<uint8>(), EDownloadToMemoryResult::DownloadFailed);
			return;
		}
		OnComplete.ExecuteIfBound(Resp->GetContent(), EDownloadToMemoryResult::SuccessDownloading);
	});
	if (!Request->ProcessRequest())
	{
		OnComplete.ExecuteIfBound(TArray<uint8>(), EDownloadToMemoryResult::InvalidURL);
	}
}
