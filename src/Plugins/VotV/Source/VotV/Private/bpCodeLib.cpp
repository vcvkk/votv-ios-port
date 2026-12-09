// /Script/VotV.bpCodeLib: function bodies.
// Clean-room code written from the function names, parameter lists and how the cooked Blueprints use
// them; nothing here is decompiled. Behaviour the names do not pin down is marked TODO(verify), and
// game-specific logic that cannot be inferred is a TODO stub (see docs/ios/NATIVES-VotV.md).
#include "bpCodeLib.h"
#include "VotVNativeShared.h"

#include "Algo/Sort.h"
#include "CollisionQueryParams.h"
#include "Components/AudioComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/SecureHash.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"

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
	// TODO(verify): clean-room per-frame buoyancy pass for every floating actor (objects/waterFloatMaster).
	// Arrays are parallel to actorsInWater. boxes[i] is read as the float volume relative to the actor;
	// its 8 corners each push up by how deep they are. centerUnderwaterCompare keeps last frame's
	// "centre under water" flag and centerUnderwaterComparePost gets this frame's, so the Blueprint can
	// play enter/exit splashes. actorsFloatTimers counts seconds spent in water. River splines add a
	// current along their tangent: full force inside radiusIn, fading to zero at radiusOut.
	const int32 N = actorsInWater.Num();
	actorsSurface.SetNum(N); actorsBoyoancy.SetNum(N); boxes.SetNum(N);
	centerUnderwaterCompare.SetNum(N); centerUnderwaterComparePost.SetNum(N); actorsFloatTimers.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		AActor* Actor = actorsInWater[i];
		UPrimitiveComponent* Prim = Actor ? Cast<UPrimitiveComponent>(Actor->GetRootComponent()) : nullptr;
		centerUnderwaterCompare[i] = centerUnderwaterComparePost[i];
		if (!Prim || !Prim->IsSimulatingPhysics())
		{
			centerUnderwaterComparePost[i] = false;
			actorsFloatTimers[i] = 0.f;
			continue;
		}
		const float Dt = Actor->GetWorld() ? Actor->GetWorld()->GetDeltaSeconds() : 0.f;
		const float Surface = actorsSurface[i];
		const FTransform Box = boxes[i] * Prim->GetComponentTransform();
		const FVector Center = Box.GetLocation();
		const bool bCenterUnder = Center.Z < Surface;
		centerUnderwaterComparePost[i] = bCenterUnder;
		actorsFloatTimers[i] = bCenterUnder ? actorsFloatTimers[i] + Dt : 0.f;

		int32 Submerged = 0;
		const float PerCorner = actorsBoyoancy[i] / 8.f;
		for (int32 c = 0; c < 8; ++c)
		{
			const FVector Local(c & 1 ? 50.f : -50.f, c & 2 ? 50.f : -50.f, c & 4 ? 50.f : -50.f);
			const FVector Corner = Box.TransformPosition(Local);
			const float Depth = Surface - Corner.Z;
			if (Depth <= 0.f) { continue; }
			++Submerged;
			const float Ratio = powerDepth > KINDA_SMALL_NUMBER ? FMath::Min(Depth / powerDepth, 1.f) : 1.f;
			float Up = PerCorner * Ratio;
			if (maxPower > 0.f) { Up = FMath::Min(Up, maxPower / 8.f); }
			Prim->AddForceAtLocation(FVector(0.f, 0.f, Up) * Prim->GetMass(), Corner);
		}
		if (Submerged == 0) { continue; }
		const float Wet = Submerged / 8.f;
		Prim->AddForce(-Prim->GetPhysicsLinearVelocity() * damping * Wet, NAME_None, true);
		Prim->AddTorqueInRadians(-Prim->GetPhysicsAngularVelocityInRadians() * damping * Wet, NAME_None, true);

		for (int32 r = 0; r < riverSplines.Num(); ++r)
		{
			const USplineComponent* Spline = riverSplines[r];
			if (!Spline) { continue; }
			const float In = riversRadiusIn.IsValidIndex(r) ? riversRadiusIn[r] : 0.f;
			const float Out = riversRadiusOut.IsValidIndex(r) ? FMath::Max(riversRadiusOut[r], In) : In;
			const float Force = riversForce.IsValidIndex(r) ? riversForce[r] : 0.f;
			const float Key = Spline->FindInputKeyClosestToWorldLocation(Center);
			const FVector Closest = Spline->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::World);
			const float Dist = FVector::Dist2D(Closest, Center);
			if (Dist > Out) { continue; }
			const float Falloff = Dist <= In || Out <= In ? 1.f : 1.f - (Dist - In) / (Out - In);
			const FVector Dir = Spline->GetDirectionAtSplineInputKey(Key, ESplineCoordinateSpace::World).GetSafeNormal2D();
			Prim->AddForce(Dir * Force * Falloff * Wet, NAME_None, true);
		}
	}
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
	// TODO(verify): only caller is audio/misc/mic. Read as "every audio component playing in the game
	// world", which a microphone prop can then sample by distance.
	audio.Reset();
	const UWorld* World = nullptr;
	if (GEngine)
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.World() && Ctx.World()->IsGameWorld()) { World = Ctx.World(); break; }
		}
	}
	if (!World) { return; }
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* A = *It;
		if (IsValid(A) && A->GetWorld() == World && A->IsPlaying()) { audio.Add(A); }
	}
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
	// TODO(verify): clean-room impact handling for props (objects/components/comp_physicsImpact).
	// impact is read as the normal impulse from OnComponentHit; dividing by mass gives the change in
	// speed (cm/s). Above impactResistance it counts as a hit and makes a sound scaled by strength.
	// Above damageResistance it is a damaging hit: the damage sound plays, or the destroy sound when
	// the damage would take the health to zero. The Blueprint applies the damage itself after isHit.
	isHit = false; debugBool1 = false;
	const float M = mass > KINDA_SMALL_NUMBER ? mass : (component && component->IsSimulatingPhysics() ? component->GetMass() : 1.f);
	const float Strength = impact.Size() / FMath::Max(M, KINDA_SMALL_NUMBER);
	debugFloat1 = Strength;
	if (Strength <= impactResistance) { return; }
	isHit = true;
	const UObject* Ctx = object ? static_cast<const UObject*>(object) : component;
	if (!Ctx) { return; }
	const FVector Where = hit.bBlockingHit ? FVector(hit.ImpactPoint) : (component ? component->GetComponentLocation() : FVector::ZeroVector);
	const float Volume = FMath::Clamp(Strength / FMath::Max(impactResistance * 4.f, 1.f), 0.1f, 1.f);
	if (impactSound)
	{
		UGameplayStatics::PlaySoundAtLocation(Ctx, impactSound, Where, FRotator::ZeroRotator, Volume, 1.f, 0.f, attenuation, concurrency);
	}
	if (Strength > damageResistance)
	{
		const float Damage = (Strength - damageResistance) * impactDamage;
		debugBool1 = currentHealth - Damage <= 0.f;
		if (USoundBase* S = debugBool1 && destroySound ? destroySound : damageSound)
		{
			UGameplayStatics::PlaySoundAtLocation(Ctx, S, Where, FRotator::ZeroRotator, 1.f, 1.f, 0.f, attenuation, concurrency);
		}
	}
}

void UbpCodeLib::returnMeshTemplateData(int32 indexer, FString& rstring)
{
	// Despite the name, the PC function holds no mesh data: it builds a hardware fingerprint (it
	// references the SMBIOS UUID query and \\.\PhysicalDrive0, behind misleading "UnionMesh" error
	// strings). Nothing to extract from the exe. On iOS we return a stable per-install id instead.
	// TODO(verify): the exact PC string format, in case main/lib parses it.
	rstring = FMD5::HashAnsiString(*(FPlatformMisc::GetLoginId() + TEXT("/votv"))).ToUpper();
}

void UbpCodeLib::rugGen(AActor* owner, int32 size_X, int32 size_Y, float size, float height, float lift, float traceSize,
	float maxRad, int32 maxSm, TArray<FVector>& verts, TArray<int32>& tris, TArray<FVector>& normals, TArray<FVector2D>& uvs)
{
	// TODO(verify): clean-room procedural rug (objects/rug). A (size_X+1) x (size_Y+1) grid with spacing
	// `size`, centred on the owner, each vertex dropped from `height` above by a sphere trace of radius
	// traceSize and lifted by `lift`. A vertex may rise or sink at most maxRad from the owner's height,
	// and maxSm smoothing passes average heights with the neighbours. Output is in the owner's space.
	verts.Reset(); tris.Reset(); normals.Reset(); uvs.Reset();
	if (!owner || !owner->GetWorld() || size_X < 1 || size_Y < 1) { return; }
	const FTransform T = owner->GetActorTransform();
	const int32 NX = size_X + 1, NY = size_Y + 1;
	const FVector2D Half(size_X * size * 0.5f, size_Y * size * 0.5f);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(VotVRugGen), false, owner);
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(FMath::Max(traceSize, 0.f));
	TArray<float> Z; Z.SetNumZeroed(NX * NY);
	for (int32 y = 0; y < NY; ++y)
	{
		for (int32 x = 0; x < NX; ++x)
		{
			const FVector Local(x * size - Half.X, y * size - Half.Y, 0.f);
			const FVector Start = T.TransformPosition(Local + FVector(0.f, 0.f, height));
			const FVector End = T.TransformPosition(Local - FVector(0.f, 0.f, height));
			FHitResult Hit;
			float H = 0.f;
			if (owner->GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Visibility, Sphere, Q))
			{
				H = T.InverseTransformPosition(Hit.ImpactPoint).Z;
			}
			if (maxRad > 0.f) { H = FMath::Clamp(H, -maxRad, maxRad); }
			Z[y * NX + x] = H + lift;
		}
	}
	for (int32 Pass = 0; Pass < maxSm; ++Pass)
	{
		TArray<float> S = Z;
		for (int32 y = 0; y < NY; ++y)
		{
			for (int32 x = 0; x < NX; ++x)
			{
				float Sum = 0.f; int32 C = 0;
				for (int32 dy = -1; dy <= 1; ++dy)
				{
					for (int32 dx = -1; dx <= 1; ++dx)
					{
						const int32 xx = x + dx, yy = y + dy;
						if (xx >= 0 && yy >= 0 && xx < NX && yy < NY) { Sum += Z[yy * NX + xx]; ++C; }
					}
				}
				S[y * NX + x] = Sum / C;
			}
		}
		Z = MoveTemp(S);
	}
	verts.Reserve(NX * NY); uvs.Reserve(NX * NY);
	for (int32 y = 0; y < NY; ++y)
	{
		for (int32 x = 0; x < NX; ++x)
		{
			verts.Add(FVector(x * size - Half.X, y * size - Half.Y, Z[y * NX + x]));
			uvs.Add(FVector2D((float)x / size_X, (float)y / size_Y));
		}
	}
	tris.Reserve(size_X * size_Y * 6);
	for (int32 y = 0; y < size_Y; ++y)
	{
		for (int32 x = 0; x < size_X; ++x)
		{
			const int32 A = y * NX + x, B = A + 1, C = A + NX, D = C + 1;
			tris.Append({ A, C, B, B, C, D });
		}
	}
	normals.Init(FVector::ZeroVector, verts.Num());
	for (int32 t = 0; t + 2 < tris.Num(); t += 3)
	{
		const FVector N = FVector::CrossProduct(verts[tris[t + 2]] - verts[tris[t]], verts[tris[t + 1]] - verts[tris[t]]);
		normals[tris[t]] += N; normals[tris[t + 1]] += N; normals[tris[t + 2]] += N;
	}
	for (FVector& N : normals) { N = N.IsNearlyZero(SMALL_NUMBER) ? FVector::UpVector : N.GetSafeNormal(); if (N.Z < 0.f) { N = -N; } }
}

void UbpCodeLib::scrapingMath(UPrimitiveComponent* component, FHitResult hit, UAudioComponent* audio, bool& canScrape,
	float& vol, float volLerpSpeed)
{
	// TODO(verify): clean-room scraping sound (objects/components/comp_physicsImpact). The speed of the
	// contact point along the touched surface drives the volume: silent below 10 cm/s, full at 400 cm/s.
	canScrape = false;
	float Target = 0.f;
	if (component && component->IsSimulatingPhysics() && hit.bBlockingHit)
	{
		const FVector V = component->GetPhysicsLinearVelocityAtPoint(hit.ImpactPoint);
		const FVector N = FVector(hit.ImpactNormal).GetSafeNormal();
		const float Slide = (V - N * FVector::DotProduct(V, N)).Size();
		canScrape = Slide > 10.f;
		Target = canScrape ? FMath::GetMappedRangeValueClamped(FVector2D(10.f, 400.f), FVector2D(0.f, 1.f), Slide) : 0.f;
	}
	const float Dt = component && component->GetWorld() ? component->GetWorld()->GetDeltaSeconds() : 0.f;
	vol = FMath::FInterpTo(vol, Target, Dt, volLerpSpeed);
	if (audio)
	{
		audio->SetVolumeMultiplier(vol);
		if (vol > 0.01f && !audio->IsPlaying()) { audio->Play(); }
		else if (vol <= 0.01f && audio->IsPlaying()) { audio->Stop(); }
	}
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
	// The PC function only copies its input (a plain FString assignment); the translation itself is
	// done in Blueprint (objects/arirTranslateV2). No data table behind it.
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
