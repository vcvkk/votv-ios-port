// Bodies for the /Script/VictoryBPLibrary stand-in. Clean-room: written from the function names and parameters only,
// on top of engine APIs.
#include "VictoryBPLibraryStandin.h"
#include "Modules/ModuleManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/PanelWidget.h"
#include "Components/PanelSlot.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Kismet/GameplayStatics.h"
#include "SceneView.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, VictoryBPLibrary)
DEFINE_LOG_CATEGORY_STATIC(LogVictoryStandin, Log, All);

// ---------------------------------------------------------------- math

FVector UTKMathFunctionLibrary::ClosestPointOnLineSeqment(FVector Point, FVector LineStart, FVector LineEnd)
{
	return FMath::ClosestPointOnSegment(Point, LineStart, LineEnd);
}

void UTKMathFunctionLibrary::ClosestPointsOfLineSegments(FVector Line1Start, FVector Line1End, FVector Line2Start, FVector Line2End, FVector& LinePoint1, FVector& LinePoint2)
{
	FMath::SegmentDistToSegmentSafe(Line1Start, Line1End, Line2Start, Line2End, LinePoint1, LinePoint2);
}

FVector UTKMathFunctionLibrary::GridSnap(FVector A, float Grid)
{
	return A.GridSnap(Grid);
}

bool UTKMathFunctionLibrary::IsPointInsideBox(FVector Point, FVector BoxOrigin, FVector BoxExtent)
{
	return FBox(BoxOrigin - BoxExtent, BoxOrigin + BoxExtent).IsInsideOrOn(Point);
}

FVector UTKMathFunctionLibrary::ProjectPointOnLine(FVector LineOrigin, FVector LineDirection, FVector Point)
{
	const FVector Dir = LineDirection.GetSafeNormal();
	return LineOrigin + Dir * FVector::DotProduct(Point - LineOrigin, Dir);
}

void UTKMathFunctionLibrary::SetCenterOfMassOffset(UPrimitiveComponent* Target, FVector Offset, FName BoneName)
{
	if (Target)
	{
		Target->SetCenterOfMass(Offset, BoneName);
	}
}

FVector UTKMathFunctionLibrary::SetVectorLength(FVector A, float size)
{
	return A.GetSafeNormal() * size;
}

float UTKMathFunctionLibrary::SignedDistancePlanePoint(FVector planeNormal, FVector planePoint, FVector point)
{
	return FVector::DotProduct(planeNormal, point - planePoint);
}

// ---------------------------------------------------------------- actors, components

void UVictoryBPFunctionLibrary::Actor__GetAttachedActors(AActor* ParentActor, TArray<AActor*>& ActorsArray)
{
	ActorsArray.Reset();
	if (ParentActor)
	{
		ParentActor->GetAttachedActors(ActorsArray);
	}
}

FVector UVictoryBPFunctionLibrary::GetActorRelativeLocation(AActor* ParentActor, AActor* ChildActor)
{
	if (!ParentActor || !ChildActor)
	{
		return FVector::ZeroVector;
	}
	return ParentActor->GetActorTransform().InverseTransformPosition(ChildActor->GetActorLocation());
}

FRotator UVictoryBPFunctionLibrary::GetActorRelativeRotation(AActor* ParentActor, AActor* ChildActor)
{
	if (!ParentActor || !ChildActor)
	{
		return FRotator::ZeroRotator;
	}
	return ParentActor->GetActorTransform().InverseTransformRotation(ChildActor->GetActorQuat()).Rotator();
}

FVector UVictoryBPFunctionLibrary::GetComponentRelativeLocation(USceneComponent* ParentComponent, USceneComponent* ChildComponent)
{
	if (!ParentComponent || !ChildComponent)
	{
		return FVector::ZeroVector;
	}
	return ParentComponent->GetComponentTransform().InverseTransformPosition(ChildComponent->GetComponentLocation());
}

FRotator UVictoryBPFunctionLibrary::GetComponentRelativeRotation(USceneComponent* ParentComponent, USceneComponent* ChildComponent)
{
	if (!ParentComponent || !ChildComponent)
	{
		return FRotator::ZeroRotator;
	}
	return ParentComponent->GetComponentTransform().InverseTransformRotation(ChildComponent->GetComponentQuat()).Rotator();
}

float UVictoryBPFunctionLibrary::GetDistanceToCollision(UPrimitiveComponent* CollisionComponent, const FVector& Point, FVector& ClosestPointOnCollision)
{
	ClosestPointOnCollision = Point;
	return CollisionComponent ? CollisionComponent->GetDistanceToCollision(Point, ClosestPointOnCollision) : -1.f;
}

float UVictoryBPFunctionLibrary::GetTimeAlive(const AActor* Target)
{
	const UWorld* World = Target ? Target->GetWorld() : nullptr;
	return World ? World->GetTimeSeconds() - Target->CreationTime : 0.f;
}

// ---------------------------------------------------------------- arrays, strings, numbers

bool UVictoryBPFunctionLibrary::Array_IsValidIndex(const TArray<int32>& TargetArray, int32 Index)
{
	// Only Num() is read, which every TArray shares, so this is safe for arrays of any element type.
	return Index >= 0 && Index < TargetArray.Num();
}

bool UVictoryBPFunctionLibrary::HasSubstring(FString SearchIn, FString Substring, TEnumAsByte<ESearchCase::Type> SearchCase, TEnumAsByte<ESearchDir::Type> SearchDir)
{
	return SearchIn.Find(Substring, SearchCase, SearchDir) != INDEX_NONE;
}

void UVictoryBPFunctionLibrary::MaxOfFloatArray(const TArray<float>& FloatArray, int32& IndexOfMaxValue, float& MaxValue)
{
	IndexOfMaxValue = INDEX_NONE;
	MaxValue = 0.f;
	for (int32 i = 0; i < FloatArray.Num(); ++i)
	{
		if (IndexOfMaxValue == INDEX_NONE || FloatArray[i] > MaxValue)
		{
			MaxValue = FloatArray[i];
			IndexOfMaxValue = i;
		}
	}
}

namespace
{
	FString NormalizeNumber(const FText& Text, bool UseDotForThousands)
	{
		FString S = Text.ToString().TrimStartAndEnd();
		if (UseDotForThousands)
		{
			S = S.Replace(TEXT("."), TEXT("")).Replace(TEXT(","), TEXT("."));
		}
		else
		{
			S = S.Replace(TEXT(","), TEXT(""));
		}
		return S.Replace(TEXT(" "), TEXT(""));
	}
}

float UVictoryBPFunctionLibrary::Text_ToFloat(const FText& Text, bool UseDotForThousands)
{
	return FCString::Atof(*NormalizeNumber(Text, UseDotForThousands));
}

int32 UVictoryBPFunctionLibrary::Text_ToInt(const FText& Text, bool UseDotForThousands)
{
	return FCString::Atoi(*NormalizeNumber(Text, UseDotForThousands));
}

FVector2D UVictoryBPFunctionLibrary::Vector2DInterpTo(FVector2D Current, FVector2D Target, float DeltaTime, float InterpSpeed)
{
	return FMath::Vector2DInterpTo(Current, Target, DeltaTime, InterpSpeed);
}

void UVictoryBPFunctionLibrary::VictoryFloatMinusEquals(float& Float, float Sub, float& FloatOut)
{
	Float -= Sub;
	FloatOut = Float;
}

void UVictoryBPFunctionLibrary::VictoryFloatPlusEquals(float& Float, float Add, float& FloatOut)
{
	Float += Add;
	FloatOut = Float;
}

void UVictoryBPFunctionLibrary::VictoryIntMinusEquals(int32& Int, int32 Sub, int32& IntOut)
{
	Int -= Sub;
	IntOut = Int;
}

void UVictoryBPFunctionLibrary::VictoryIntPlusEquals(int32& Int, int32 Add, int32& IntOut)
{
	Int += Add;
	IntOut = Int;
}

// ---------------------------------------------------------------- files

bool UVictoryBPFunctionLibrary::FileIO__SaveStringTextToFile(FString SaveDirectory, FString JoyfulFileName, FString SaveText, bool AllowOverWriting, bool AllowAppend)
{
	IFileManager& FM = IFileManager::Get();
	if (!FM.DirectoryExists(*SaveDirectory))
	{
		FM.MakeDirectory(*SaveDirectory, true);
	}
	const FString Path = FPaths::Combine(SaveDirectory, JoyfulFileName);
	const bool bExists = FM.FileExists(*Path);
	if (bExists && !AllowOverWriting && !AllowAppend)
	{
		return false;
	}
	const uint32 Flags = (bExists && AllowAppend) ? FILEWRITE_Append : FILEWRITE_None;
	return FFileHelper::SaveStringToFile(SaveText, *Path, FFileHelper::EEncodingOptions::AutoDetect, &FM, Flags);
}

bool UVictoryBPFunctionLibrary::JoyFileIO_GetFiles(TArray<FString>& Files, FString RootFolderFullPath, FString Ext)
{
	Files.Reset();
	if (!IFileManager::Get().DirectoryExists(*RootFolderFullPath))
	{
		return false;
	}
	FString Clean = Ext;
	Clean.RemoveFromStart(TEXT("*"));
	Clean.RemoveFromStart(TEXT("."));
	const FString Wildcard = Clean.IsEmpty() ? FString(TEXT("*")) : FString(TEXT("*.")) + Clean;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(RootFolderFullPath, Wildcard), true, false);
	return true;
}

bool UVictoryBPFunctionLibrary::LoadStringArrayFromFile(TArray<FString>& StringArray, int32& ArraySize, FString FullFilePath, bool ExcludeEmptyLines)
{
	StringArray.Reset();
	ArraySize = 0;
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FullFilePath))
	{
		return false;
	}
	Text.ParseIntoArrayLines(StringArray, ExcludeEmptyLines);
	ArraySize = StringArray.Num();
	return true;
}

bool UVictoryBPFunctionLibrary::LoadStringFromFile(FString& Result, FString FullFilePath)
{
	Result.Reset();
	return FFileHelper::LoadFileToString(Result, *FullFilePath);
}

UTexture2D* UVictoryBPFunctionLibrary::Victory_LoadTexture2D_FromFile(FString FullFilePath, EJoyImageFormats ImageFormat, bool& IsValid, int32& Width, int32& Height)
{
	IsValid = false;
	Width = Height = 0;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *FullFilePath, FILEREAD_Silent))
	{
		return nullptr;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	EImageFormat Format;
	switch (ImageFormat)
	{
	case EJoyImageFormats::JPG: Format = EImageFormat::JPEG; break;
	case EJoyImageFormats::PNG: Format = EImageFormat::PNG; break;
	case EJoyImageFormats::BMP: Format = EImageFormat::BMP; break;
	case EJoyImageFormats::ICO: Format = EImageFormat::ICO; break;
	case EJoyImageFormats::EXR: Format = EImageFormat::EXR; break;
	case EJoyImageFormats::ICNS: Format = EImageFormat::ICNS; break;
	default: Format = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num()); break;
	}
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(Format);
	TArray<uint8> Raw;
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
	{
		return nullptr;
	}
	Width = Wrapper->GetWidth();
	Height = Wrapper->GetHeight();
	UTexture2D* Tex = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Tex)
	{
		return nullptr;
	}
	void* Dest = Tex->PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Dest, Raw.GetData(), FMath::Min<int64>(Raw.Num(), (int64)Width * Height * 4));
	Tex->PlatformData->Mips[0].BulkData.Unlock();
	Tex->UpdateResource();
	IsValid = true;
	return Tex;
}

// ---------------------------------------------------------------- window, viewport, input

bool UVictoryBPFunctionLibrary::ClientWindow__GameWindowIsForeGroundInOS()
{
	return FPlatformApplicationMisc::IsThisApplicationForeground();
}

void UVictoryBPFunctionLibrary::Open_URL_In_Web_Browser(FString TheURL)
{
	FPlatformProcess::LaunchURL(*TheURL, nullptr, nullptr);
}

FVector2D UVictoryBPFunctionLibrary::ProjectWorldToScreenPosition(const FVector& WorldLocation)
{
	UWorld* World = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr;
	APlayerController* PC = World ? UGameplayStatics::GetPlayerController(World, 0) : nullptr;
	FVector2D Screen(0.f, 0.f);
	if (PC)
	{
		PC->ProjectWorldLocationToScreen(WorldLocation, Screen);
	}
	return Screen;
}

bool UVictoryBPFunctionLibrary::CaptureComponent2D_Project(USceneCaptureComponent2D* Target, FVector Location, FVector2D& OutPixelLocation)
{
	OutPixelLocation = FVector2D::ZeroVector;
	if (!Target || !Target->TextureTarget)
	{
		return false;
	}
	const int32 W = Target->TextureTarget->SizeX;
	const int32 H = Target->TextureTarget->SizeY;
	if (W <= 0 || H <= 0)
	{
		return false;
	}
	// Engine view convention: X forward, Y right, Z up in the world; the view looks down +Z.
	const FMatrix ViewRotation = FInverseRotationMatrix(Target->GetComponentRotation()) * FMatrix(
		FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
	const FMatrix View = FTranslationMatrix(-Target->GetComponentLocation()) * ViewRotation;
	const float HalfFov = FMath::DegreesToRadians(FMath::Max(Target->FOVAngle, 0.001f)) * 0.5f;
	const FMatrix Projection = FReversedZPerspectiveMatrix(HalfFov, (float)W, (float)H, GNearClippingPlane);
	return FSceneView::ProjectWorldToScreen(Location, FIntRect(0, 0, W, H), View * Projection, OutPixelLocation);
}

bool UVictoryBPFunctionLibrary::Viewport__GetCenterOfViewport(const APlayerController* ThePC, float& PosX, float& PosY)
{
	PosX = PosY = 0.f;
	if (!ThePC)
	{
		return false;
	}
	int32 X = 0, Y = 0;
	ThePC->GetViewportSize(X, Y);
	PosX = X * 0.5f;
	PosY = Y * 0.5f;
	return X > 0 && Y > 0;
}

bool UVictoryBPFunctionLibrary::Viewport__GetMousePosition(const APlayerController* ThePC, float& PosX, float& PosY)
{
	PosX = PosY = 0.f;
	return ThePC && ThePC->GetMousePosition(PosX, PosY);
}

FVictoryInput UVictoryBPFunctionLibrary::VictoryGetVictoryInput(const FKeyEvent& KeyEvent)
{
	FVictoryInput Out;
	Out.Key = KeyEvent.GetKey();
	Out.KeyAsString = Out.Key.GetDisplayName().ToString();
	Out.bShift = KeyEvent.IsShiftDown();
	Out.bCtrl = KeyEvent.IsControlDown();
	Out.bAlt = KeyEvent.IsAltDown();
	Out.bCmd = KeyEvent.IsCommandDown();
	return Out;
}

void UVictoryBPFunctionLibrary::VictorySimulateKeyPress(APlayerController* ThePC, FKey Key, TEnumAsByte<EInputEvent> EventType)
{
	if (ThePC)
	{
		ThePC->InputKey(Key, EventType, 1.0f, Key.IsGamepadKey());
	}
}

// ---------------------------------------------------------------- widgets

namespace
{
	// UPanelWidget::InsertChildAt is editor-only in 4.27, so reach the protected slot list the legal way:
	// a member pointer formed inside a derived class. The struct is never instantiated.
	struct FPanelAccess : public UPanelWidget
	{
		static TArray<UPanelSlot*>& GetSlots(UPanelWidget* P) { return P->*(&FPanelAccess::Slots); }
		static void SlotAdded(UPanelWidget* P, UPanelSlot* S) { (P->*(&FPanelAccess::OnSlotAdded))(S); }
		static void SlotRemoved(UPanelWidget* P, UPanelSlot* S) { (P->*(&FPanelAccess::OnSlotRemoved))(S); }
	};
}

UPanelSlot* UVictoryBPFunctionLibrary::InsertChildAt(UWidget* Parent, int32 Index, UWidget* Content)
{
	UPanelWidget* Panel = Cast<UPanelWidget>(Parent);
	if (!Panel || !Content)
	{
		return nullptr;
	}
	const int32 Target = FMath::Clamp(Index, 0, Panel->GetChildrenCount());
	UPanelSlot* NewSlot = Panel->AddChild(Content);
	if (!NewSlot)
	{
		return nullptr;
	}
	TArray<UPanelSlot*>& Slots = FPanelAccess::GetSlots(Panel);
	const int32 From = Slots.IndexOfByKey(NewSlot);
	if (From == INDEX_NONE || From == Target)
	{
		return NewSlot;
	}
	// Re-sync the live Slate children of the moved range so the new order shows without a rebuild.
	for (int32 i = Target; i < Slots.Num(); ++i)
	{
		FPanelAccess::SlotRemoved(Panel, Slots[i]);
	}
	Slots.RemoveAt(From);
	Slots.Insert(NewSlot, Target);
	for (int32 i = Target; i < Slots.Num(); ++i)
	{
		FPanelAccess::SlotAdded(Panel, Slots[i]);
	}
	return NewSlot;
}

void UVictoryBPFunctionLibrary::WidgetGetChildrenOfClass(UWidget* ParentWidget, TArray<UUserWidget*>& ChildWidgets, TSubclassOf<UUserWidget> WidgetClass, bool bImmediateOnly)
{
	ChildWidgets.Reset();
	if (!ParentWidget)
	{
		return;
	}
	UWidget* Root = ParentWidget;
	if (UUserWidget* User = Cast<UUserWidget>(ParentWidget))
	{
		Root = User->WidgetTree ? User->WidgetTree->RootWidget : nullptr;
		if (!Root)
		{
			return;
		}
	}
	TArray<UWidget*> Found;
	if (bImmediateOnly)
	{
		if (Root != ParentWidget)
		{
			Found.Add(Root);
		}
		else if (UPanelWidget* Panel = Cast<UPanelWidget>(Root))
		{
			Found = Panel->GetAllChildren();
		}
	}
	else
	{
		if (Root != ParentWidget)
		{
			Found.Add(Root);
		}
		UWidgetTree::GetChildWidgets(Root, Found);
	}
	for (UWidget* W : Found)
	{
		UUserWidget* User = Cast<UUserWidget>(W);
		if (User && (!WidgetClass || User->IsA(WidgetClass)))
		{
			ChildWidgets.Add(User);
		}
	}
}

bool UVictoryBPFunctionLibrary::WorldType__InEditorWorld(UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World && World->WorldType == EWorldType::Editor;
}

bool UVictoryBPFunctionLibrary::WorldType__InPIEWorld(UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World && World->WorldType == EWorldType::PIE;
}
