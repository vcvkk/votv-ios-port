// /Script/VotV.thingsAndStuffLib: function bodies (new in 0.10, not in the 0.9.0-n Android port).
// Clean-room code written from the function names, parameter lists and Blueprint usage; nothing here is
// decompiled. TODO(verify) marks guesses, TODO(stub) marks logic that cannot be inferred.
//
// The *Bytes functions are the 0.10 save system: an object's properties travel as a byte blob that
// Blueprints store, compare and edit by property name. Blobs made here are self-consistent, but the
// PC build's blob format is unknown, so PC saves do not load (see VotVNativeShared.h).
#include "thingsAndStuffLib.h"
#include "VotVNativeShared.h"
#include "cppInterface.h"

#include "CableComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/LightComponent.h"
#include "Components/LocalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Math/BasicMathExpressionEvaluator.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

using namespace VotVNative;

namespace
{
	bool CameraLocation(UObject* WorldContextObject, int32 PlayerIndex, FVector& Out)
	{
		APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(WorldContextObject, PlayerIndex);
		if (!Cam) { return false; }
		Out = Cam->GetCameraLocation();
		return true;
	}

	template <typename Fn>
	void ForEachProperty(UObject* Obj, Fn&& Visit)
	{
		if (!Obj) { return; }
		for (TFieldIterator<FProperty> It(Obj->GetClass()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_SaveGame)) { Visit(*It); }
		}
	}

	bool ReadNumber(UObject* Obj, FProperty* Prop, double& Out)
	{
		if (FNumericProperty* Num = CastField<FNumericProperty>(Prop))
		{
			const void* Ptr = Num->ContainerPtrToValuePtr<void>(Obj);
			Out = Num->IsFloatingPoint() ? Num->GetFloatingPointPropertyValue(Ptr) : (double)Num->GetSignedIntPropertyValue(Ptr);
			return true;
		}
		return false;
	}

	void WriteNumber(UObject* Obj, FProperty* Prop, double Value)
	{
		if (FNumericProperty* Num = CastField<FNumericProperty>(Prop))
		{
			void* Ptr = Num->ContainerPtrToValuePtr<void>(Obj);
			if (Num->IsFloatingPoint()) { Num->SetFloatingPointPropertyValue(Ptr, Value); }
			else { Num->SetIntPropertyValue(Ptr, (int64)FMath::RoundToDouble(Value)); }
		}
	}
}

float UthingsAndStuffLib::actorDistanceToCamera(UObject* WorldContextObject, int32 cameraPlayerIndex, AActor* target)
{
	FVector Cam;
	// TODO(verify): value when there is no camera or target.
	return (target && CameraLocation(WorldContextObject, cameraPlayerIndex, Cam)) ? FVector::Dist(Cam, target->GetActorLocation()) : 0.f;
}

float UthingsAndStuffLib::locationDistanceToCamera(UObject* WorldContextObject, int32 cameraPlayerIndex, FVector location)
{
	FVector Cam;
	return CameraLocation(WorldContextObject, cameraPlayerIndex, Cam) ? FVector::Dist(Cam, location) : 0.f;
}

void UthingsAndStuffLib::ActorToBytes(AActor* actor, bool compress, TArray<uint8>& bytes)
{
	// TODO(verify): whether the PC build also walks the actor's components.
	WriteObjectToBytes(actor, compress, bytes);
}

void UthingsAndStuffLib::BytesIntoActor(AActor* actor, TArray<uint8>& bytes, bool compress)
{
	TArray<uint8> Raw;
	Unpack(bytes, compress, Raw);
	DeserializeObject(actor, true, Raw);
}

void UthingsAndStuffLib::ObjectToBytes(UObject* object, bool compress, TArray<uint8>& bytes)
{
	WriteObjectToBytes(object, compress, bytes);
}

void UthingsAndStuffLib::BytesIntoObject(UObject* object, TArray<uint8>& bytes, bool compress)
{
	TArray<uint8> Raw;
	Unpack(bytes, compress, Raw);
	DeserializeObject(object, true, Raw);
}

void UthingsAndStuffLib::ObjectToBytesComplete(UObject* object, bool compress, TArray<uint8>& bytes)
{
	// TODO(verify): "Complete" taken as every property, not only SaveGame ones.
	TArray<uint8> Raw;
	SerializeObject(object, false, Raw);
	Pack(Raw, compress, bytes);
}

void UthingsAndStuffLib::BytesIntoObjectComplete(UObject* object, TArray<uint8>& bytes, bool compress)
{
	TArray<uint8> Raw;
	Unpack(bytes, compress, Raw);
	DeserializeObject(object, false, Raw);
}

float UthingsAndStuffLib::AddNumberToPropertyInObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	FName propertyName, float addFloat, bool useMin, float min, bool useMax, float max)
{
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	FProperty* Prop = FindPropertyByName(Obj, propertyName);
	double Value = 0.0;
	if (!ReadNumber(Obj, Prop, Value)) { return 0.f; }
	Value += addFloat;
	if (useMin) { Value = FMath::Max(Value, (double)min); }
	if (useMax) { Value = FMath::Min(Value, (double)max); }
	WriteNumber(Obj, Prop, Value);
	WriteObjectToBytes(Obj, compress, bytes);
	return (float)Value;
}

FDataUnitBrokenDownComposite UthingsAndStuffLib::breakDownBytesToComposite(int64 totalBytes)
{
	// TODO(verify): 1024-based units.
	FDataUnitBrokenDownComposite R;
	R.totalBytes = totalBytes;
	R.asKilobytes = (float)(totalBytes / 1024.0);
	R.asMegabytes = (float)(totalBytes / (1024.0 * 1024.0));
	R.asGigabytes = (float)(totalBytes / (1024.0 * 1024.0 * 1024.0));
	R.asTerabytes = (float)(totalBytes / (1024.0 * 1024.0 * 1024.0 * 1024.0));
	return R;
}

float UthingsAndStuffLib::pickDataTypeBytes(FDataUnitBrokenDownComposite data, FString& type)
{
	// TODO(verify): unit labels shown in the save-slot UI.
	if (data.asTerabytes >= 1.f) { type = TEXT("TB"); return data.asTerabytes; }
	if (data.asGigabytes >= 1.f) { type = TEXT("GB"); return data.asGigabytes; }
	if (data.asMegabytes >= 1.f) { type = TEXT("MB"); return data.asMegabytes; }
	if (data.asKilobytes >= 1.f) { type = TEXT("KB"); return data.asKilobytes; }
	type = TEXT("B");
	return (float)data.totalBytes;
}

float UthingsAndStuffLib::distanceToPathAsVectorArray(FVector point, TArray<FVector> path, int32 clip)
{
	// TODO(verify): `clip` taken as "use only the first `clip` points" when > 1.
	const int32 N = clip > 1 ? FMath::Min(clip, path.Num()) : path.Num();
	if (N == 0) { return 0.f; }
	if (N == 1) { return FVector::Dist(point, path[0]); }
	float Best = FLT_MAX;
	for (int32 i = 0; i + 1 < N; ++i)
	{
		Best = FMath::Min(Best, FVector::Dist(point, FMath::ClosestPointOnSegment(point, path[i], path[i + 1])));
	}
	return Best;
}

bool UthingsAndStuffLib::doByteParametersMatchOfTheSameClass(UClass* objectClass, TArray<uint8>& bytes_A, TArray<uint8>& bytes_B,
	bool compress, TArray<FName>& skipParameters, FString skipPrefix, int32& outCode, FString& outA, FString& outB)
{
	// TODO(verify): outCode 0 = equal, 1 = a property differs (outA/outB = its two values), 2 = bad input.
	outCode = 2; outA.Reset(); outB.Reset();
	UObject* A = MakeObjectFromBytes(objectClass, bytes_A, compress);
	UObject* B = MakeObjectFromBytes(objectClass, bytes_B, compress);
	if (!A || !B) { return false; }
	outCode = 0;
	bool bMatch = true;
	ForEachProperty(A, [&](FProperty* P)
	{
		if (!bMatch || skipParameters.Contains(P->GetFName())) { return; }
		if (!skipPrefix.IsEmpty() && P->GetName().StartsWith(skipPrefix)) { return; }
		const FString VA = ExportPropertyValue(A, P), VB = ExportPropertyValue(B, P);
		if (VA != VB) { bMatch = false; outCode = 1; outA = VA; outB = VB; }
	});
	return bMatch;
}

bool UthingsAndStuffLib::doByteParametersWithPrefixMatchOfTheSameClass(UClass* objectClass, TArray<uint8>& bytes_A,
	TArray<uint8>& bytes_B, bool compress, FString prefix)
{
	UObject* A = MakeObjectFromBytes(objectClass, bytes_A, compress);
	UObject* B = MakeObjectFromBytes(objectClass, bytes_B, compress);
	if (!A || !B) { return false; }
	bool bMatch = true;
	ForEachProperty(A, [&](FProperty* P)
	{
		if (bMatch && P->GetName().StartsWith(prefix) && ExportPropertyValue(A, P) != ExportPropertyValue(B, P)) { bMatch = false; }
	});
	return bMatch;
}

bool UthingsAndStuffLib::DoesPropertyExistObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress, FName propertyName)
{
	// TODO(verify): "exists" taken as "the class has this property"; the PC build may check the blob itself.
	return objectClass && objectClass->FindPropertyByName(propertyName) != nullptr;
}

void UthingsAndStuffLib::getAllPropertiesFromObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	TArray<FName>& properties_names, TArray<FString>& properties_values)
{
	properties_names.Reset(); properties_values.Reset();
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	ForEachProperty(Obj, [&](FProperty* P)
	{
		properties_names.Add(P->GetFName());
		properties_values.Add(ExportPropertyValue(Obj, P));
	});
}

void UthingsAndStuffLib::getPropertiesFromObjectBytesWithPrefix(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	FString prefix, TArray<FName>& properties_names, TArray<FString>& properties_values, bool removePrefix)
{
	properties_names.Reset(); properties_values.Reset();
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	ForEachProperty(Obj, [&](FProperty* P)
	{
		const FString Name = P->GetName();
		if (!Name.StartsWith(prefix)) { return; }
		properties_names.Add(FName(*(removePrefix ? Name.RightChop(prefix.Len()) : Name)));
		properties_values.Add(ExportPropertyValue(Obj, P));
	});
}

void UthingsAndStuffLib::GetManyPropertiesInObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	TArray<FName>& propertyNames, TArray<FString>& propertyValues)
{
	propertyValues.Reset();
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	for (const FName& N : propertyNames) { propertyValues.Add(ExportPropertyValue(Obj, FindPropertyByName(Obj, N))); }
}

void UthingsAndStuffLib::GetPropertyFromObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	FName propertyName, FString& propertyValue)
{
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	propertyValue = ExportPropertyValue(Obj, FindPropertyByName(Obj, propertyName));
}

void UthingsAndStuffLib::SetManyPropertiesInObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	TMap<FName, FString>& properties)
{
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	if (!Obj) { return; }
	for (const TPair<FName, FString>& KV : properties) { ImportPropertyValue(Obj, FindPropertyByName(Obj, KV.Key), KV.Value); }
	WriteObjectToBytes(Obj, compress, bytes);
}

void UthingsAndStuffLib::SetPropertyInObjectBytes(UClass* objectClass, TArray<uint8>& bytes, bool compress,
	FName propertyName, FString propertyValue)
{
	UObject* Obj = MakeObjectFromBytes(objectClass, bytes, compress);
	if (!Obj) { return; }
	ImportPropertyValue(Obj, FindPropertyByName(Obj, propertyName), propertyValue);
	WriteObjectToBytes(Obj, compress, bytes);
}

bool UthingsAndStuffLib::inventoryUpdateItemByteDataInterfaceCall(UClass* objectClass, TArray<uint8>& bytes, bool compress, int32& errorCode)
{
	// TODO(verify): asks the item class (through cppInterface) to migrate its stored bytes.
	// errorCode 1 = no class, 2 = class does not implement cppInterface.
	errorCode = 1;
	if (!objectClass) { return false; }
	UObject* Cdo = objectClass->GetDefaultObject();
	if (!Cdo || !Cdo->GetClass()->ImplementsInterface(UcppInterface::StaticClass())) { errorCode = 2; return false; }
	TArray<uint8> In, Out;
	Unpack(bytes, compress, In);
	IcppInterface::Execute_inventoryUpdateItemByteDataCPP(Cdo, In, Out);
	Pack(Out, compress, bytes);
	errorCode = 0;
	return true;
}

void UthingsAndStuffLib::getBoundingBoxFromPixels(TArray<FColor>& pixels, FColor transparentColor, FVector2D& min, FVector2D& max)
{
	// TODO(verify): the image width is not passed, so a square image is assumed.
	min = max = FVector2D::ZeroVector;
	const int32 W = FMath::FloorToInt(FMath::Sqrt((float)pixels.Num()));
	if (W <= 0) { return; }
	FVector2D Lo(FLT_MAX, FLT_MAX), Hi(-FLT_MAX, -FLT_MAX);
	for (int32 i = 0; i < W * W; ++i)
	{
		if (pixels[i] == transparentColor) { continue; }
		const float X = i % W, Y = i / W;
		Lo.X = FMath::Min(Lo.X, X); Lo.Y = FMath::Min(Lo.Y, Y);
		Hi.X = FMath::Max(Hi.X, X); Hi.Y = FMath::Max(Hi.Y, Y);
	}
	if (Lo.X <= Hi.X) { min = Lo; max = Hi; }
}

TArray<UDirectionalLightComponent*> UthingsAndStuffLib::GetDirectionalLightComponents(UObject* WorldContextObject,
	bool includeHidden, bool includeInvisible)
{
	TArray<UDirectionalLightComponent*> Out;
	UWorld* World = WorldFrom(WorldContextObject);
	if (!World) { return Out; }
	for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
	{
		UDirectionalLightComponent* L = *It;
		if (!IsValid(L) || L->GetWorld() != World) { continue; }
		if (!includeHidden && L->GetOwner() && L->GetOwner()->IsHidden()) { continue; }
		if (!includeInvisible && !L->IsVisible()) { continue; }
		Out.Add(L);
	}
	return Out;
}

TArray<int32> UthingsAndStuffLib::GetInstancesWithinRadius(const UHierarchicalInstancedStaticMeshComponent* target,
	const FVector& Center, float Radius, bool bSphereInWorldSpace)
{
	return target ? target->GetInstancesOverlappingSphere(Center, Radius, bSphereInWorldSpace) : TArray<int32>();
}

float UthingsAndStuffLib::getLightIntensityAtPoint(UObject* WorldContextObject, bool check_pointLights, bool check_spotLights,
	bool check_rectLights, bool check_dirLights, bool check_skyLight, int32& countCheck, FVector point, bool doShadowCast,
	bool ignoreShadowCheck, float dirLightDistance, float skyLightMultiplier,
	TArray<TEnumAsByte<EObjectTypeQuery>> shadowTrace_objectType, UClass* shadowTrace_filter,
	TArray<AActor*> shadowTrace_ignoreActors, TEnumAsByte<EDrawDebugTrace::Type> shadowTrace_debugDraw)
{
	// TODO(verify): the scale of the result. The insanity ghosts compare it with thresholds, so a
	// different scale changes when they appear. Clean-room estimate: inverse-square falloff inside the
	// attenuation radius, spot cone, optional shadow trace, sky light scaled by skyLightMultiplier.
	countCheck = 0;
	UWorld* World = WorldFrom(WorldContextObject);
	if (!World) { return 0.f; }
	float Total = 0.f;
	auto Occluded = [&](const FVector& LightPos, AActor* LightOwner) -> bool
	{
		if (!doShadowCast || ignoreShadowCheck) { return false; }
		TArray<AActor*> Ignore = shadowTrace_ignoreActors;
		if (LightOwner) { Ignore.Add(LightOwner); }
		FHitResult Hit;
		const bool bHit = UKismetSystemLibrary::LineTraceSingleForObjects(WorldContextObject, point, LightPos,
			shadowTrace_objectType, false, Ignore, shadowTrace_debugDraw, Hit, true);
		return bHit && (!shadowTrace_filter || (Hit.GetActor() && Hit.GetActor()->IsA(shadowTrace_filter)));
	};
	for (TObjectIterator<ULightComponent> It; It; ++It)
	{
		ULightComponent* L = *It;
		if (!IsValid(L) || L->GetWorld() != World || !L->IsVisible() || L->Intensity <= 0.f) { continue; }
		if (UDirectionalLightComponent* D = Cast<UDirectionalLightComponent>(L))
		{
			if (!check_dirLights) { continue; }
			++countCheck;
			const FVector ToLight = -D->GetDirection() * dirLightDistance;
			if (!Occluded(point + ToLight, D->GetOwner())) { Total += D->Intensity; }
			continue;
		}
		ULocalLightComponent* Local = Cast<ULocalLightComponent>(L);
		if (!Local) { continue; }
		const bool bSpot = Cast<USpotLightComponent>(L) != nullptr;
		const bool bRect = Cast<URectLightComponent>(L) != nullptr;
		const bool bPoint = !bSpot && Cast<UPointLightComponent>(L) != nullptr;
		if ((bSpot && !check_spotLights) || (bRect && !check_rectLights) || (bPoint && !check_pointLights)) { continue; }
		const FVector Pos = L->GetComponentLocation();
		const float Radius = Local->AttenuationRadius;
		const float Dist = FVector::Dist(Pos, point);
		if (Dist >= Radius) { continue; }
		float Atten = FMath::Square(FMath::Clamp(1.f - FMath::Square(Dist / Radius), 0.f, 1.f));
		if (USpotLightComponent* S = Cast<USpotLightComponent>(L))
		{
			const float CosAngle = FVector::DotProduct(S->GetDirection(), (point - Pos).GetSafeNormal());
			const float CosOuter = FMath::Cos(FMath::DegreesToRadians(S->OuterConeAngle));
			if (CosAngle < CosOuter) { continue; }
		}
		++countCheck;
		if (!Occluded(Pos, L->GetOwner())) { Total += L->Intensity * Atten; }
	}
	if (check_skyLight)
	{
		for (TObjectIterator<USkyLightComponent> It; It; ++It)
		{
			if (IsValid(*It) && It->GetWorld() == World && It->IsVisible()) { ++countCheck; Total += It->Intensity * skyLightMultiplier; }
		}
	}
	return Total;
}

FVector UthingsAndStuffLib::GetRandomLocationInRadiusRange(FVector origin, FVector axis, FVector2D radiusRange)
{
	// TODO(verify): uniform direction in the plane normal to `axis`, radius uniform in [X, Y].
	const FVector N = axis.IsNearlyZero() ? FVector::UpVector : axis.GetSafeNormal();
	FVector Dir = FVector::CrossProduct(N, FMath::VRand());
	if (Dir.IsNearlyZero()) { Dir = FVector::CrossProduct(N, FVector::ForwardVector); }
	return origin + Dir.GetSafeNormal() * FMath::FRandRange(radiusRange.X, radiusRange.Y);
}

bool UthingsAndStuffLib::lineTraceComponentWithFaceIndex(UObject* WorldContextObject, UPrimitiveComponent* component,
	FVector start, FVector end, TEnumAsByte<ECollisionChannel> collisionChannel, FHitResult& hit)
{
	hit = FHitResult();
	if (!component) { return false; }
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VotVFaceIndexTrace), true);
	Params.bReturnFaceIndex = true;
	// TODO(verify): LineTraceComponent ignores the channel; the PC build may filter by it.
	return component->LineTraceComponent(hit, start, end, Params);
}

bool UthingsAndStuffLib::lineTraceToCameraForObjects(UObject* WorldContextObject, int32 cameraPlayerIndex, FVector traceStartLocation,
	bool reverse, float maxRadius, TArray<TEnumAsByte<EObjectTypeQuery>> trace_objectType, UClass* trace_filter,
	TArray<AActor*> trace_ignoreActors, TEnumAsByte<EDrawDebugTrace::Type> trace_debugDraw, FHitResult& hitResult)
{
	// TODO(verify): returns true when something (of trace_filter, if set) blocks the line to the camera;
	// beyond maxRadius (> 0) nothing is traced.
	hitResult = FHitResult();
	FVector Cam;
	if (!CameraLocation(WorldContextObject, cameraPlayerIndex, Cam)) { return false; }
	if (maxRadius > 0.f && FVector::Dist(Cam, traceStartLocation) > maxRadius) { return false; }
	const FVector A = reverse ? Cam : traceStartLocation;
	const FVector B = reverse ? traceStartLocation : Cam;
	const bool bHit = UKismetSystemLibrary::LineTraceSingleForObjects(WorldContextObject, A, B, trace_objectType, false,
		trace_ignoreActors, trace_debugDraw, hitResult, true);
	return bHit && (!trace_filter || (hitResult.GetActor() && hitResult.GetActor()->IsA(trace_filter)));
}

void UthingsAndStuffLib::OccludedExplosionImpulse(UObject* WorldContextObject, FVector location, float radius,
	TArray<TEnumAsByte<EObjectTypeQuery>> objectTypes_overlap, UClass* actorFilter_overlap, TArray<AActor*> ignoreActors_overlap,
	TArray<TEnumAsByte<EObjectTypeQuery>> objectTypes_trace, UClass* actorFilter_trace, TArray<AActor*> ignoreActors_trace,
	float force, float exponent, bool velocityChange, bool clampVelocity, float clampForce)
{
	// TODO(verify): falloff (1 - d/r)^exponent, impulse skipped when the line from the blast is blocked.
	if (radius <= 0.f) { return; }
	TArray<UPrimitiveComponent*> Comps;
	UKismetSystemLibrary::SphereOverlapComponents(WorldContextObject, location, radius, objectTypes_overlap, nullptr,
		ignoreActors_overlap, Comps);
	for (UPrimitiveComponent* C : Comps)
	{
		if (!C || !C->IsSimulatingPhysics()) { continue; }
		AActor* Owner = C->GetOwner();
		if (actorFilter_overlap && (!Owner || !Owner->IsA(actorFilter_overlap))) { continue; }
		const FVector Target = C->GetComponentLocation();
		TArray<AActor*> Ignore = ignoreActors_trace;
		if (Owner) { Ignore.Add(Owner); }
		FHitResult Hit;
		if (UKismetSystemLibrary::LineTraceSingleForObjects(WorldContextObject, location, Target, objectTypes_trace, false,
			Ignore, EDrawDebugTrace::None, Hit, true))
		{
			if (!actorFilter_trace || (Hit.GetActor() && Hit.GetActor()->IsA(actorFilter_trace))) { continue; }
		}
		const float Dist = FVector::Dist(location, Target);
		const float Falloff = FMath::Pow(FMath::Clamp(1.f - Dist / radius, 0.f, 1.f), FMath::Max(exponent, 0.f));
		FVector Impulse = (Target - location).GetSafeNormal() * force * Falloff;
		if (clampVelocity && clampForce > 0.f) { Impulse = Impulse.GetClampedToMaxSize(clampForce); }
		C->AddImpulse(Impulse, NAME_None, velocityChange);
	}
}

FVector UthingsAndStuffLib::projectPointOnXYPlaneBP(FVector point, FTransform planeTransform, FVector planeNormal, FVector2D planeSize)
{
	// No cooked asset calls this, so nothing pins its meaning. TODO(verify): read as "project the point
	// onto the plane through planeTransform (normal planeNormal, or the transform's Z) and clamp it to a
	// planeSize rectangle around the plane origin", returned in world space.
	const FVector N = planeNormal.IsNearlyZero() ? planeTransform.GetUnitAxis(EAxis::Z) : planeNormal.GetSafeNormal();
	const FVector Origin = planeTransform.GetLocation();
	FVector P = FVector::PointPlaneProject(point, Origin, N);
	if (planeSize.X > 0.f && planeSize.Y > 0.f)
	{
		FVector AxisX = planeTransform.GetUnitAxis(EAxis::X);
		AxisX = (AxisX - N * FVector::DotProduct(AxisX, N)).GetSafeNormal();
		const FVector AxisY = FVector::CrossProduct(N, AxisX);
		const FVector D = P - Origin;
		const float X = FMath::Clamp(FVector::DotProduct(D, AxisX), -planeSize.X * 0.5f, planeSize.X * 0.5f);
		const float Y = FMath::Clamp(FVector::DotProduct(D, AxisY), -planeSize.Y * 0.5f, planeSize.Y * 0.5f);
		P = Origin + AxisX * X + AxisY * Y;
	}
	return P;
}

TSubclassOf<AActor> UthingsAndStuffLib::softToActorNow(TSoftClassPtr<UObject> soft)
{
	UClass* C = soft.LoadSynchronous();
	return (C && C->IsChildOf(AActor::StaticClass())) ? C : nullptr;
}

void UthingsAndStuffLib::stringEvaluateEquation(FString equation, float& answer, int32& error, bool& isNan, bool& isInf)
{
	// TODO(verify): error codes (0 = ok, 1 = parse/eval error).
	static const FBasicMathExpressionEvaluator Evaluator;
	const TValueOrError<double, FExpressionError> R = Evaluator.Evaluate(*equation);
	if (R.IsValid())
	{
		answer = (float)R.GetValue();
		error = 0;
	}
	else
	{
		answer = 0.f;
		error = 1;
	}
	isNan = FMath::IsNaN(answer);
	isInf = !isNan && !FMath::IsFinite(answer);
}

UObject* UthingsAndStuffLib::tempObject(UClass* objectClass)
{
	return objectClass ? NewObject<UObject>(GetTransientPackage(), objectClass, NAME_None, RF_Transient) : nullptr;
}

void UthingsAndStuffLib::UpdateChristmasLights(TArray<UCableComponent*> cables, TArray<UPointLightComponent*> lightComponents,
	UInstancedStaticMeshComponent* lightsMesh, FRandomStream stream, bool updateLights, float lightAttenuationMult)
{
	// TODO(verify): clean-room garland (objects/xmaslight). One bulb instance on every inner particle of
	// every cable, in world space. When updateLights is set, the point lights are spread evenly over the
	// bulbs and given a random saturated colour from `stream` (a copy, so the colours repeat each call
	// for the same seed); their attenuation radius is the bulb spacing times lightAttenuationMult.
	TArray<FVector> Bulbs;
	for (const UCableComponent* Cable : cables)
	{
		if (!Cable) { continue; }
		TArray<FVector> P;
		Cable->GetCableParticleLocations(P);
		for (int32 i = 1; i + 1 < P.Num(); ++i) { Bulbs.Add(P[i]); }
	}
	if (lightsMesh)
	{
		const int32 Have = lightsMesh->GetInstanceCount();
		for (int32 i = 0; i < Bulbs.Num(); ++i)
		{
			const FTransform T(FRotator::ZeroRotator, Bulbs[i]);
			if (i < Have) { lightsMesh->UpdateInstanceTransform(i, T, true, false, true); }
			else { lightsMesh->AddInstanceWorldSpace(T); }
		}
		for (int32 i = Have - 1; i >= Bulbs.Num(); --i) { lightsMesh->RemoveInstance(i); }
		lightsMesh->MarkRenderStateDirty();
	}
	if (!updateLights || lightComponents.Num() == 0 || Bulbs.Num() == 0) { return; }
	FRandomStream Colors = stream;
	const float Step = (float)Bulbs.Num() / lightComponents.Num();
	const float Spacing = Bulbs.Num() > 1 ? FVector::Dist(Bulbs[0], Bulbs[1]) : 50.f;
	for (int32 i = 0; i < lightComponents.Num(); ++i)
	{
		UPointLightComponent* L = lightComponents[i];
		if (!L) { continue; }
		L->SetWorldLocation(Bulbs[FMath::Min(FMath::FloorToInt(i * Step), Bulbs.Num() - 1)]);
		L->SetLightColor(FLinearColor::MakeFromHSV8((uint8)Colors.RandRange(0, 255), 255, 255));
		L->SetAttenuationRadius(FMath::Max(Spacing * Step * lightAttenuationMult, 1.f));
	}
}
