// /Script/VotV.bpCodeLib: function bodies.
// Clean-room code written from the function names, parameter lists and how the cooked Blueprints use
// them; nothing here is decompiled. Behaviour the names do not pin down is marked TODO(verify), and
// game-specific logic that cannot be inferred is a TODO stub (see docs/ios/NATIVES-VotV.md).
#include "bpCodeLib.h"
#include "VotVNativeShared.h"

#include "Algo/Sort.h"
#include "Components/AudioComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "UnrealClient.h"

namespace
{
	float CircleLensArea(float R0, float R1, float D)
	{
		R0 = FMath::Abs(R0); R1 = FMath::Abs(R1); D = FMath::Abs(D);
		if (R0 <= 0.f || R1 <= 0.f || D >= R0 + R1) { return 0.f; }
		if (D <= FMath::Abs(R0 - R1))
		{
			const float R = FMath::Min(R0, R1);
			return PI * R * R;
		}
		const float A = R0 * R0 * FMath::Acos(FMath::Clamp((D * D + R0 * R0 - R1 * R1) / (2.f * D * R0), -1.f, 1.f));
		const float B = R1 * R1 * FMath::Acos(FMath::Clamp((D * D + R1 * R1 - R0 * R0) / (2.f * D * R1), -1.f, 1.f));
		const float C = 0.5f * FMath::Sqrt(FMath::Max(0.f, (-D + R0 + R1) * (D + R0 - R1) * (D - R0 + R1) * (D + R0 + R1)));
		return A + B - C;
	}

	void CircleIntersection(float R0, float R1, float D, float& Area, float& Percent)
	{
		Area = CircleLensArea(R0, R1, D);
		// TODO(verify): percent of the smaller circle's area, 0..1. Could be 0..100 or of r0 in the PC build.
		const float Smaller = FMath::Min(FMath::Abs(R0), FMath::Abs(R1));
		const float SmallerArea = PI * Smaller * Smaller;
		Percent = SmallerArea > KINDA_SMALL_NUMBER ? Area / SmallerArea : 0.f;
	}

	bool ViewFrustum(APlayerController* PC, FConvexVolume& Out)
	{
		ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		if (!LP || !LP->ViewportClient || !LP->ViewportClient->Viewport) { return false; }
		FSceneViewProjectionData Projection;
		if (!LP->GetProjectionData(LP->ViewportClient->Viewport, eSSP_FULL, Projection)) { return false; }
		GetViewFrustumBounds(Out, Projection.ComputeViewProjectionMatrix(), false);
		return true;
	}

	void ScreenBounds(APlayerController* PC, const TArray<FVector>& Points, FVector2D& Min, FVector2D& Size,
		const FVector2D& MarginTopLeft, const FVector2D& MarginBottomRight)
	{
		Min = FVector2D::ZeroVector; Size = FVector2D::ZeroVector;
		if (!PC || Points.Num() == 0) { return; }
		FVector2D Lo(FLT_MAX, FLT_MAX), Hi(-FLT_MAX, -FLT_MAX);
		bool bAny = false;
		for (const FVector& P : Points)
		{
			FVector2D S;
			if (PC->ProjectWorldLocationToScreen(P, S, false))
			{
				Lo.X = FMath::Min(Lo.X, S.X); Lo.Y = FMath::Min(Lo.Y, S.Y);
				Hi.X = FMath::Max(Hi.X, S.X); Hi.Y = FMath::Max(Hi.Y, S.Y);
				bAny = true;
			}
		}
		if (!bAny) { return; }
		// TODO(verify): viewport pixels; the PC build may divide by the DPI scale for UMG.
		Min = Lo - MarginTopLeft;
		Size = (Hi + MarginBottomRight) - Min;
	}

	int32 PickWeighted(const TArray<float>& Weights)
	{
		if (Weights.Num() == 0) { return -1; }
		double Sum = 0.0;
		for (float W : Weights) { Sum += FMath::Max(W, 0.f); }
		if (Sum <= 0.0) { return FMath::RandRange(0, Weights.Num() - 1); } // TODO(verify): all-zero case
		double R = FMath::FRand() * Sum;
		for (int32 i = 0; i < Weights.Num(); ++i)
		{
			R -= FMath::Max(Weights[i], 0.f);
			if (R <= 0.0) { return i; }
		}
		return Weights.Num() - 1;
	}

	FBodyInstance* BodyOf(USkeletalMeshComponent* Comp, FName BodyName)
	{
		return Comp ? Comp->GetBodyInstance(BodyName) : nullptr;
	}
}

void UbpCodeLib::areaOfCirclesIntersection_distance(float r0, float r1, float distance, float& area, float& percent)
{
	CircleIntersection(r0, r1, distance, area, percent);
}

void UbpCodeLib::areaOfCirclesIntersection_points(float x0, float y0, float r0, float x1, float y1, float r1, float& area, float& percent)
{
	CircleIntersection(r0, r1, FVector2D::Distance(FVector2D(x0, y0), FVector2D(x1, y1)), area, percent);
}

void UbpCodeLib::BoundingBox2D(APlayerController* PlayerController, UPrimitiveComponent* comp, TArray<FVector>& verts,
	FVector2D& min, FVector2D& size, FVector2D marginTopLeft, FVector2D marginBottomRight)
{
	verts.Reset();
	if (comp)
	{
		// TODO(verify): the 8 corners of the component's world bounds; the PC build may use mesh vertices.
		const FBox Box = comp->Bounds.GetBox();
		for (int32 i = 0; i < 8; ++i)
		{
			verts.Add(FVector((i & 1) ? Box.Max.X : Box.Min.X, (i & 2) ? Box.Max.Y : Box.Min.Y, (i & 4) ? Box.Max.Z : Box.Min.Z));
		}
	}
	ScreenBounds(PlayerController, verts, min, size, marginTopLeft, marginBottomRight);
}

void UbpCodeLib::BoundingBox2DPoints(APlayerController* PlayerController, TArray<FVector>& verts, bool transformPoints,
	FTransform transform, FVector2D& min, FVector2D& size, FVector2D marginTopLeft, FVector2D marginBottomRight)
{
	if (!transformPoints)
	{
		ScreenBounds(PlayerController, verts, min, size, marginTopLeft, marginBottomRight);
		return;
	}
	TArray<FVector> World;
	World.Reserve(verts.Num());
	for (const FVector& V : verts) { World.Add(transform.TransformPosition(V)); }
	ScreenBounds(PlayerController, World, min, size, marginTopLeft, marginBottomRight);
}

void UbpCodeLib::boyoancy(TArray<AActor*> actorsInWater, TArray<float>& actorsSurface, TArray<float>& actorsBoyoancy,
	TArray<FTransform>& boxes, TArray<bool>& centerUnderwaterCompare, TArray<bool>& centerUnderwaterComparePost,
	float powerDepth, float maxPower, TArray<USplineComponent*> riverSplines, TArray<float>& riversRadiusIn,
	TArray<float>& riversRadiusOut, TArray<float>& riversForce, float damping, TArray<float>& actorsFloatTimers)
{
	// TODO(stub): the per-frame buoyancy pass for every floating actor (waterFloatMaster), with river
	// currents along riverSplines and the enter/exit bookkeeping in the *Compare arrays. Until it exists,
	// floating props sink. Per-actor force without currents: see boyoancyForce below.
	VOTV_TODO_STUB("bpCodeLib::boyoancy");
}

void UbpCodeLib::boyoancyForce(UPrimitiveComponent* component, float boyoancyForce, float surface, float powerDepth,
	float maxPower, float damping)
{
	// TODO(verify): plausible clean-room buoyancy; the PC formula is unknown.
	if (!component || !component->IsSimulatingPhysics()) { return; }
	const float Depth = surface - component->GetComponentLocation().Z;
	if (Depth <= 0.f) { return; }
	const float Ratio = powerDepth > KINDA_SMALL_NUMBER ? FMath::Clamp(Depth / powerDepth, 0.f, 1.f) : 1.f;
	const float Up = FMath::Min(boyoancyForce * Ratio, maxPower > 0.f ? maxPower : FLT_MAX);
	component->AddForce(FVector(0.f, 0.f, Up), NAME_None, true);
	const FVector V = component->GetPhysicsLinearVelocity();
	component->AddForce(-V * damping, NAME_None, true);
}

void UbpCodeLib::bringWindowToFront()
{
	// Windows-only on PC (focus the game window). Nothing to do on iOS.
}

bool UbpCodeLib::canBoxFitInBox(FVector big, FVector small1)
{
	float B[3] = { FMath::Abs(big.X), FMath::Abs(big.Y), FMath::Abs(big.Z) };
	float S[3] = { FMath::Abs(small1.X), FMath::Abs(small1.Y), FMath::Abs(small1.Z) };
	Algo::Sort(B); Algo::Sort(S);
	return S[0] <= B[0] && S[1] <= B[1] && S[2] <= B[2];
}

void UbpCodeLib::CaptureComponent2D_DeProject(USceneCaptureComponent2D* Target, const FVector2D& ScreenPos,
	FVector& OutWorldOrigin, FVector& OutWorldDirection)
{
	OutWorldOrigin = FVector::ZeroVector; OutWorldDirection = FVector::ForwardVector;
	if (!Target || !Target->TextureTarget) { return; }
	const FTransform& T = Target->GetComponentTransform();
	const float W = FMath::Max(1, Target->TextureTarget->SizeX);
	const float H = FMath::Max(1, Target->TextureTarget->SizeY);
	const float Aspect = W / H;
	const float NX = (ScreenPos.X / W) * 2.f - 1.f;
	const float NY = 1.f - (ScreenPos.Y / H) * 2.f;
	const FVector Fwd = T.GetUnitAxis(EAxis::X), Right = T.GetUnitAxis(EAxis::Y), Up = T.GetUnitAxis(EAxis::Z);
	if (Target->ProjectionType == ECameraProjectionMode::Orthographic)
	{
		const float HalfW = Target->OrthoWidth * 0.5f;
		OutWorldOrigin = T.GetLocation() + Right * NX * HalfW + Up * NY * HalfW / Aspect;
		OutWorldDirection = Fwd;
		return;
	}
	const float HalfTan = FMath::Tan(FMath::DegreesToRadians(Target->FOVAngle) * 0.5f);
	OutWorldOrigin = T.GetLocation();
	OutWorldDirection = (Fwd + Right * NX * HalfTan + Up * NY * HalfTan / Aspect).GetSafeNormal();
}

AActor* UbpCodeLib::duplicateObjectWithTransform(AActor* sourceActor, FName name, FTransform transform)
{
	UWorld* World = sourceActor ? sourceActor->GetWorld() : nullptr;
	if (!World) { return nullptr; }
	FActorSpawnParameters Params;
	Params.Template = sourceActor;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (!name.IsNone())
	{
		Params.Name = MakeUniqueObjectName(World->GetCurrentLevel(), sourceActor->GetClass(), name);
	}
	return World->SpawnActor(sourceActor->GetClass(), &transform, Params);
}

TArray<AActor*> UbpCodeLib::GetAllAttachedActors(AActor* parentActor)
{
	TArray<AActor*> Out;
	if (!parentActor) { return Out; }
	TArray<AActor*> Stack;
	parentActor->GetAttachedActors(Stack);
	while (Stack.Num() > 0)
	{
		AActor* A = Stack.Pop(false);
		if (!A || Out.Contains(A)) { continue; }
		Out.Add(A);
		TArray<AActor*> Children;
		A->GetAttachedActors(Children);
		Stack.Append(Children);
	}
	return Out;
}

void UbpCodeLib::getAudioComponents(TArray<UAudioComponent*>& audio)
{
	// TODO(stub): only caller is audio/misc/mic; what the PC build fills in is unknown. Keep valid entries.
	VOTV_TODO_STUB("bpCodeLib::getAudioComponents");
	audio.RemoveAll([](UAudioComponent* A) { return !IsValid(A); });
}

UObject* UbpCodeLib::getComponentObjectByName(UObject* findIn, FName name)
{
	if (!findIn || name.IsNone()) { return nullptr; }
	if (AActor* Actor = Cast<AActor>(findIn))
	{
		for (UActorComponent* C : Actor->GetComponents())
		{
			if (C && C->GetFName() == name) { return C; }
		}
	}
	return StaticFindObjectFast(UObject::StaticClass(), findIn, name, false, true);
}

FString UbpCodeLib::getMachineID()
{
	// TODO(verify): the PC build may hash a Windows machine id; this is UE's per-device login id.
	return FPlatformMisc::GetLoginId();
}

void UbpCodeLib::getMotion(TArray<FColor> pixels_a, TArray<FColor> pixels_b, float& result)
{
	// TODO(verify): mean absolute RGB difference, 0..1.
	result = 0.f;
	const int32 N = FMath::Min(pixels_a.Num(), pixels_b.Num());
	if (N == 0) { return; }
	double Sum = 0.0;
	for (int32 i = 0; i < N; ++i)
	{
		Sum += FMath::Abs(pixels_a[i].R - pixels_b[i].R) + FMath::Abs(pixels_a[i].G - pixels_b[i].G) + FMath::Abs(pixels_a[i].B - pixels_b[i].B);
	}
	result = (float)(Sum / (N * 3.0 * 255.0));
}

bool UbpCodeLib::isBoxInFrustum(APlayerController* playerController, FVector origin, FVector extent)
{
	FConvexVolume Frustum;
	return ViewFrustum(playerController, Frustum) && Frustum.IntersectBox(origin, extent);
}

bool UbpCodeLib::isPointInFrustum(APlayerController* playerController, FVector point)
{
	FConvexVolume Frustum;
	return ViewFrustum(playerController, Frustum) && Frustum.IntersectBox(point, FVector::ZeroVector);
}

bool UbpCodeLib::isSphereInFrustum(APlayerController* playerController, FVector origin, float radius)
{
	FConvexVolume Frustum;
	return ViewFrustum(playerController, Frustum) && Frustum.IntersectSphere(origin, radius);
}

void UbpCodeLib::isPointInWater(TArray<FTransform>& waterVolumes, FVector point, bool& pointIsUnderwater,
	float& waterSurfaceZ, float& pointDepth, int32& index)
{
	// TODO(verify): each transform is taken as a box of the engine's 100-unit cube (half extent 50) scaled
	// by the transform, with the water surface on its top face.
	pointIsUnderwater = false; waterSurfaceZ = 0.f; pointDepth = 0.f; index = -1;
	for (int32 i = 0; i < waterVolumes.Num(); ++i)
	{
		const FTransform& T = waterVolumes[i];
		const FVector L = T.InverseTransformPosition(point);
		if (FMath::Abs(L.X) <= 50.f && FMath::Abs(L.Y) <= 50.f && FMath::Abs(L.Z) <= 50.f)
		{
			pointIsUnderwater = true;
			waterSurfaceZ = T.TransformPosition(FVector(L.X, L.Y, 50.f)).Z;
			pointDepth = waterSurfaceZ - point.Z;
			index = i;
			return;
		}
	}
}

void UbpCodeLib::meshConvexVolume(UStaticMeshComponent* staticMesh, int32 depth, float& volume, int32& iters,
	float& minVol, TArray<FVector>& points)
{
	// TODO(verify): the PC version takes a recursion depth and reports iterations and sample points;
	// this one returns the volume of the simple collision only.
	volume = 0.f; iters = 0; minVol = 0.f; points.Reset();
	UStaticMesh* Mesh = staticMesh ? staticMesh->GetStaticMesh() : nullptr;
	UBodySetup* Body = Mesh ? Mesh->GetBodySetup() : nullptr;
	if (!Body) { return; }
	volume = Body->AggGeom.GetVolume(staticMesh->GetComponentScale());
	minVol = volume;
	for (const FKConvexElem& Elem : Body->AggGeom.ConvexElems)
	{
		for (const FVector& V : Elem.VertexData) { points.Add(staticMesh->GetComponentTransform().TransformPosition(V)); }
	}
}

void UbpCodeLib::meshConvexVolume2(UStaticMesh* staticMesh, float& volume)
{
	UBodySetup* Body = staticMesh ? staticMesh->GetBodySetup() : nullptr;
	volume = Body ? Body->AggGeom.GetVolume(FVector::OneVector) : 0.f;
}

void UbpCodeLib::processPhysImpact(AActor* object, UPrimitiveComponent* component, FHitResult hit, FVector impact,
	USoundBase* impactSound, USoundBase* damageSound, USoundBase* destroySound, USoundAttenuation* attenuation,
	USoundConcurrency* concurrency, float currentHealth, float impactResistance, float impactDamage,
	float damageResistance, float mass, bool& isHit, float& debugFloat1, bool& debugBool1)
{
	// TODO(stub): physics impact sounds and impact damage for props (comp_physicsImpact). Game balance
	// lives here and is not inferable from the signature. Until it exists, props make no impact sounds
	// and take no impact damage.
	VOTV_TODO_STUB("bpCodeLib::processPhysImpact");
	isHit = false; debugFloat1 = 0.f; debugBool1 = false;
}

void UbpCodeLib::returnMeshTemplateData(int32 indexer, FString& rstring)
{
	// TODO(stub, high priority): returns a game data string per index, used by main/lib at load.
	// The data is embedded in the PC exe. BYOA plan: a build-time tool reads it from the player's own exe
	// into a git-ignored generated file; the data itself must not be committed.
	VOTV_TODO_STUB("bpCodeLib::returnMeshTemplateData");
	rstring.Reset();
}

void UbpCodeLib::rugGen(AActor* owner, int32 size_X, int32 size_Y, float size, float height, float lift, float traceSize,
	float maxRad, int32 maxSm, TArray<FVector>& verts, TArray<int32>& tris, TArray<FVector>& normals, TArray<FVector2D>& uvs)
{
	// TODO(stub): procedural rug mesh draped over what is under it (objects/rug). Returns an empty mesh.
	VOTV_TODO_STUB("bpCodeLib::rugGen");
	verts.Reset(); tris.Reset(); normals.Reset(); uvs.Reset();
}

void UbpCodeLib::scrapingMath(UPrimitiveComponent* component, FHitResult hit, UAudioComponent* audio, bool& canScrape,
	float& vol, float volLerpSpeed)
{
	// TODO(stub): scraping sound volume from sliding contact (comp_physicsImpact). Fades the volume out.
	VOTV_TODO_STUB("bpCodeLib::scrapingMath");
	canScrape = false;
	vol = FMath::FInterpTo(vol, 0.f, component && component->GetWorld() ? component->GetWorld()->GetDeltaSeconds() : 0.f, volLerpSpeed);
}

void UbpCodeLib::setApplicationScale(float scale)
{
	if (FSlateApplication::IsInitialized() && scale > 0.f)
	{
		FSlateApplication::Get().SetApplicationScale(scale);
	}
}

void UbpCodeLib::SetPhysicsAssetShapeDamping(USkeletalMeshComponent* SkeletalMeshComponent, const FName BodyName,
	float NewLinearDamping, float NewAngularDamping)
{
	if (FBodyInstance* BI = BodyOf(SkeletalMeshComponent, BodyName))
	{
		BI->LinearDamping = NewLinearDamping;
		BI->AngularDamping = NewAngularDamping;
		BI->UpdateDampingProperties();
	}
}

void UbpCodeLib::SetPhysicsAssetShapeSimulatePhysics(USkeletalMeshComponent* SkeletalMeshComponent, const FName BodyName, bool Simulate)
{
	if (FBodyInstance* BI = BodyOf(SkeletalMeshComponent, BodyName))
	{
		BI->SetInstanceSimulatePhysics(Simulate);
	}
}

void UbpCodeLib::SetPhysicsAssetShapeTransform(USkeletalMeshComponent* SkeletalMeshComponent, const FName BodyName, FTransform transform)
{
	if (FBodyInstance* BI = BodyOf(SkeletalMeshComponent, BodyName))
	{
		BI->SetBodyTransform(transform, ETeleportType::TeleportPhysics);
	}
}

float UbpCodeLib::tetrahedronVolume(FVector vecA, FVector vecB, FVector vecC, FVector vecD)
{
	return FMath::Abs(FVector::DotProduct(vecA - vecD, FVector::CrossProduct(vecB - vecD, vecC - vecD))) / 6.f;
}

void UbpCodeLib::translateAriral(FString in, FString& out)
{
	// TODO(stub): in-game Ariral language translation (objects/arirTranslateV2). Its word table is game
	// data in the PC exe; same BYOA plan as returnMeshTemplateData. Echoes the input for now.
	VOTV_TODO_STUB("bpCodeLib::translateAriral");
	out = in;
}

void UbpCodeLib::triangleNormal(FVector point1, FVector point2, FVector point3, FVector& normal)
{
	// TODO(verify): winding. UE is left-handed; this matches FPlane(p1, p2, p3).
	normal = FVector::CrossProduct(point2 - point1, point3 - point1).GetSafeNormal();
}

void UbpCodeLib::vecBoundBox(TArray<FVector> vecs, FVector& min, FVector& max, FVector& box, FVector& origin, FVector& boundingCenter)
{
	min = max = box = origin = boundingCenter = FVector::ZeroVector;
	if (vecs.Num() == 0) { return; }
	min = max = vecs[0];
	FVector Sum = FVector::ZeroVector;
	for (const FVector& V : vecs)
	{
		min = min.ComponentMin(V);
		max = max.ComponentMax(V);
		Sum += V;
	}
	box = max - min;
	origin = (min + max) * 0.5f;
	boundingCenter = Sum / vecs.Num(); // TODO(verify): centroid of the points vs centre of the box
}

void UbpCodeLib::weightedRandomV2(TArray<float> weights, int32& index)
{
	index = PickWeighted(weights);
}

void UbpCodeLib::weightedRandomV2_exponent(TArray<float> weights, float exponent, int32& index)
{
	// TODO(verify): weights raised to `exponent` before the draw.
	for (float& W : weights) { W = FMath::Pow(FMath::Max(W, 0.f), exponent); }
	index = PickWeighted(weights);
}

void UbpCodeLib::weightedRandomV2_lerp(TArray<float> weights, float ulerp, int32& index)
{
	// TODO(verify): each weight blended toward the mean by `ulerp` (0 = as given, 1 = uniform).
	double Sum = 0.0;
	for (float W : weights) { Sum += FMath::Max(W, 0.f); }
	const float Mean = weights.Num() ? (float)(Sum / weights.Num()) : 0.f;
	for (float& W : weights) { W = FMath::Lerp(FMath::Max(W, 0.f), Mean, FMath::Clamp(ulerp, 0.f, 1.f)); }
	index = PickWeighted(weights);
}
