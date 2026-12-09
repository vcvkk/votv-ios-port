// /Script/MeshOpsPlugin stand-in: the 29 MeshOpsPluginBPLibrary functions VotV content calls.
// Clean-room bodies written from the function and parameter names; the marketplace plugin's code is
// not used. Simple geometry is implemented; heavy operations (booleans, reduction, hole filling,
// extrusion, UV unwrapping) are stubs that leave the mesh unchanged and log once.
// Users: main/mainGamemode, objects/misc/backroomsChunkGenerator, objects/prop_pumpkinCarve,
// objects/prop_booler, objects/ufos/ufo_box, halloween/objects/mazenet and smallElecPole, test maps.
#include "MeshOpsPluginStubs.h"

#include "Async/Async.h"
#include "Components/SplineComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "KismetProceduralMeshLibrary.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, MeshOpsPlugin)
DEFINE_LOG_CATEGORY_STATIC(LogMeshOpsStub, Log, All);

#define MESHOPS_TODO_STUB(What) \
	do { static bool bLogged = false; if (!bLogged) { bLogged = true; \
		UE_LOG(LogMeshOpsStub, Warning, TEXT("TODO(stub) MeshOps %s: mesh left unchanged"), TEXT(What)); } } while (0)

namespace
{
	// Sections are kept as SectSizes (triangle-index count per section) when more than one exists.
	void FillDefaults(FMeshData& D)
	{
		const int32 N = D.Verts.Num();
		if (D.Normals.Num() != N) { D.Normals.Init(FVector::UpVector, N); }
		if (D.UVs.Num() != N) { D.UVs.Init(FVector2D::ZeroVector, N); }
		if (D.Colors.Num() != N) { D.Colors.Init(FLinearColor::White, N); }
	}

	void Bounds(FMeshData& D)
	{
		const FBox B(D.Verts);
		D.Min = B.IsValid ? B.Min : FVector::ZeroVector;
		D.Max = B.IsValid ? B.Max : FVector::ZeroVector;
		D.Bounds = D.Max - D.Min;
		D.Center = (D.Min + D.Max) * 0.5f;
		D.Radius = 0.f;
		for (const FVector& V : D.Verts) { D.Radius = FMath::Max(D.Radius, FVector::Dist(V, D.Center)); }
		D.Updated = true;
	}

	void Append(FMeshData& A, const FMeshData& B, bool bNewSection)
	{
		FMeshData Src = B;
		FillDefaults(Src);
		FillDefaults(A);
		const int32 Base = A.Verts.Num();
		const int32 ATris = A.Tris.Num();
		A.Verts.Append(Src.Verts); A.Normals.Append(Src.Normals); A.UVs.Append(Src.UVs); A.Colors.Append(Src.Colors);
		for (int32 T : Src.Tris) { A.Tris.Add(T + Base); }
		if (bNewSection)
		{
			if (A.SectSizes.Num() == 0 && ATris > 0) { A.SectSizes.Add(ATris); }
			A.SectSizes.Add(Src.Tris.Num());
			A.NumSections = A.SectSizes.Num();
		}
		else if (A.SectSizes.Num() > 0)
		{
			A.SectSizes.Last() += Src.Tris.Num();
		}
		Bounds(A);
	}

	void FaceNormals(FMeshData& D)
	{
		D.Normals.Init(FVector::ZeroVector, D.Verts.Num());
		for (int32 t = 0; t + 2 < D.Tris.Num(); t += 3)
		{
			const FVector& A = D.Verts[D.Tris[t]]; const FVector& B = D.Verts[D.Tris[t + 1]]; const FVector& C = D.Verts[D.Tris[t + 2]];
			// UE front faces are clockwise when seen from the front.
			const FVector N = FVector::CrossProduct(C - A, B - A);
			D.Normals[D.Tris[t]] += N; D.Normals[D.Tris[t + 1]] += N; D.Normals[D.Tris[t + 2]] += N;
		}
		for (FVector& N : D.Normals) { N = N.IsNearlyZero(SMALL_NUMBER) ? FVector::UpVector : N.GetSafeNormal(); }
	}
}

void UMeshOpsPluginBPLibrary::AppendAll(FMeshData& A, TArray<FMeshData>& B, bool AsNewSections)
{
	for (const FMeshData& M : B) { Append(A, M, AsNewSections); }
}

void UMeshOpsPluginBPLibrary::AppendMeshData(FMeshData& A, FMeshData& B, bool AsNewSection)
{
	Append(A, B, AsNewSection);
}

void UMeshOpsPluginBPLibrary::ApplyHeightmapUsingUVs(FMeshData& Data, TArray<FLinearColor>& Pix, ColorChannelEnum RGB,
	bool UseNormals, float MinHeight, float MaxHeight, bool KeepEdgesTogether)
{
	// TODO(verify): the pixels are read as a square image (GetPixelsFromTexture gives no size); each
	// vertex samples its UV and moves along its normal (or +Z) between MinHeight and MaxHeight.
	const int32 Side = FMath::FloorToInt(FMath::Sqrt((float)Pix.Num()));
	if (Side < 1 || RGB == ColorChannelEnum::E_None) { return; }
	FillDefaults(Data);
	for (int32 i = 0; i < Data.Verts.Num(); ++i)
	{
		const FVector2D UV = Data.UVs[i];
		const int32 X = FMath::Clamp(FMath::FloorToInt(FMath::Frac(UV.X) * Side), 0, Side - 1);
		const int32 Y = FMath::Clamp(FMath::FloorToInt(FMath::Frac(UV.Y) * Side), 0, Side - 1);
		const FLinearColor& C = Pix[Y * Side + X];
		const float V = RGB == ColorChannelEnum::E_R ? C.R : RGB == ColorChannelEnum::E_G ? C.G : RGB == ColorChannelEnum::E_B ? C.B : C.A;
		const FVector Dir = UseNormals ? Data.Normals[i] : FVector::UpVector;
		Data.Verts[i] += Dir * FMath::Lerp(MinHeight, MaxHeight, V);
	}
	Bounds(Data);
}

void UMeshOpsPluginBPLibrary::AsyncMeshBoolean(FName ID, FMeshData& MeshA, FTransform TransformA, FMeshData& MeshB,
	FTransform TransformB, BooleanType Type, float Tol, bool Sectioned, bool SetMeshAToResult, FAsyncBooleanDelegate Completed)
{
	// TODO(stub): mesh booleans. Completes on the next game-thread tick with MeshA unchanged, so callers
	// waiting on the delegate still move on.
	MESHOPS_TODO_STUB("AsyncMeshBoolean");
	const FMeshData Result = MeshA;
	AsyncTask(ENamedThreads::GameThread, [Completed, Result, ID]() { Completed.ExecuteIfBound(Result, ID); });
}

void UMeshOpsPluginBPLibrary::AutoUVs(FMeshData& Data, float Tol)
{
	// TODO(verify): box projection, picking the plane of each vertex's dominant normal axis; Tol unused.
	FillDefaults(Data);
	for (int32 i = 0; i < Data.Verts.Num(); ++i)
	{
		const FVector N = Data.Normals[i].GetAbs();
		const FVector& V = Data.Verts[i];
		Data.UVs[i] = N.Z >= N.X && N.Z >= N.Y ? FVector2D(V.X, V.Y) : N.X >= N.Y ? FVector2D(V.Y, V.Z) : FVector2D(V.X, V.Z);
		Data.UVs[i] /= 100.f;
	}
}

void UMeshOpsPluginBPLibrary::CalcMeshDataBounds(FMeshData& Data, bool Force)
{
	if (Force || !Data.Updated) { Bounds(Data); }
}

FMeshData UMeshOpsPluginBPLibrary::ExtrudeMeshData(FMeshData& Data, TArray<FVector>& Border, FMeshData& BorderData, FVector Dir,
	float Dist, bool SeparateBorder, float BorderUVSize, bool FlipBacksideUVs, bool NotZAxisAligned)
{
	MESHOPS_TODO_STUB("ExtrudeMeshData");
	BorderData = FMeshData();
	return Data;
}

FMeshData UMeshOpsPluginBPLibrary::ExtrudeMeshDataAlongSpline(USplineComponent* Spline, FMeshData& Data, TArray<FVector>& Border,
	int32 PointsAlong, FMeshData& BorderData, bool KeepUVsForBorder)
{
	MESHOPS_TODO_STUB("ExtrudeMeshDataAlongSpline");
	BorderData = FMeshData();
	return Data;
}

FMeshData UMeshOpsPluginBPLibrary::FillHoleLoop(FMeshData& Data, float UVWidth, int32 FanLimit, bool InPlace)
{
	MESHOPS_TODO_STUB("FillHoleLoop");
	return Data;
}

TArray<FVector> UMeshOpsPluginBPLibrary::GenerateCircleLoop(int32 NPoints, float Radius)
{
	TArray<FVector> Out;
	for (int32 i = 0; i < NPoints; ++i)
	{
		const float A = 2.f * PI * i / NPoints;
		Out.Add(FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f));
	}
	return Out;
}

FMeshData UMeshOpsPluginBPLibrary::GenerateCubeMesh(float Width, int32 Subdivisions)
{
	// Six subdivided faces, each a grid of (Subdivisions+1)^2 quads, centred on the origin.
	FMeshData Out;
	const int32 S = FMath::Max(Subdivisions, 0) + 1;
	const float H = Width * 0.5f;
	const FVector Axes[6][3] = {
		{ FVector(0, 0, 1), FVector(1, 0, 0), FVector(0, 1, 0) }, { FVector(0, 0, -1), FVector(0, 1, 0), FVector(1, 0, 0) },
		{ FVector(1, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1) }, { FVector(-1, 0, 0), FVector(0, 0, 1), FVector(0, 1, 0) },
		{ FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) }, { FVector(0, -1, 0), FVector(1, 0, 0), FVector(0, 0, 1) } };
	for (const auto& F : Axes)
	{
		const int32 Base = Out.Verts.Num();
		for (int32 y = 0; y <= S; ++y)
		{
			for (int32 x = 0; x <= S; ++x)
			{
				const float U = (float)x / S, V = (float)y / S;
				Out.Verts.Add(F[0] * H + F[1] * (U * Width - H) + F[2] * (V * Width - H));
				Out.Normals.Add(F[0]); Out.UVs.Add(FVector2D(U, V)); Out.Colors.Add(FLinearColor::White);
			}
		}
		for (int32 y = 0; y < S; ++y)
		{
			for (int32 x = 0; x < S; ++x)
			{
				const int32 A = Base + y * (S + 1) + x, B = A + 1, C = A + S + 1, D = C + 1;
				Out.Tris.Append({ A, B, C, B, D, C });
			}
		}
	}
	Bounds(Out);
	return Out;
}

FMeshData UMeshOpsPluginBPLibrary::GenerateGridMesh(int32 XNum, int32 YNum, float GridSize, bool Welded)
{
	// A flat grid of XNum x YNum cells in the XY plane from the origin, facing +Z. Unwelded grids get
	// four vertices per cell. TODO(verify): origin corner vs centre.
	FMeshData Out;
	if (XNum < 1 || YNum < 1) { return Out; }
	auto Add = [&Out, XNum, YNum, GridSize](int32 x, int32 y)
	{
		Out.Verts.Add(FVector(x * GridSize, y * GridSize, 0.f));
		Out.Normals.Add(FVector::UpVector); Out.UVs.Add(FVector2D((float)x / XNum, (float)y / YNum)); Out.Colors.Add(FLinearColor::White);
		return Out.Verts.Num() - 1;
	};
	if (Welded)
	{
		for (int32 y = 0; y <= YNum; ++y) { for (int32 x = 0; x <= XNum; ++x) { Add(x, y); } }
		for (int32 y = 0; y < YNum; ++y)
		{
			for (int32 x = 0; x < XNum; ++x)
			{
				const int32 A = y * (XNum + 1) + x, B = A + 1, C = A + XNum + 1, D = C + 1;
				Out.Tris.Append({ A, C, B, B, C, D });
			}
		}
	}
	else
	{
		for (int32 y = 0; y < YNum; ++y)
		{
			for (int32 x = 0; x < XNum; ++x)
			{
				const int32 A = Add(x, y), B = Add(x + 1, y), C = Add(x, y + 1), D = Add(x + 1, y + 1);
				Out.Tris.Append({ A, C, B, B, C, D });
			}
		}
	}
	Bounds(Out);
	return Out;
}

void UMeshOpsPluginBPLibrary::GetMeshDataFromStaticMesh(UStaticMesh* Mesh, FMeshData& Data, int32 LODIndex, int32 SectionIndex, bool GetAllSections)
{
	// Needs CPU access to the mesh in cooked builds (Allow CPU Access), as in the engine function.
	Data = FMeshData();
	if (!Mesh || !Mesh->GetRenderData() || !Mesh->GetRenderData()->LODResources.IsValidIndex(LODIndex)) { return; }
	const int32 NumSections = Mesh->GetNumSections(LODIndex);
	for (int32 s = GetAllSections ? 0 : SectionIndex; s < (GetAllSections ? NumSections : SectionIndex + 1); ++s)
	{
		FMeshData Part;
		TArray<FProcMeshTangent> Tangents;
		UKismetProceduralMeshLibrary::GetSectionFromStaticMesh(Mesh, LODIndex, s, Part.Verts, Part.Tris, Part.Normals, Part.UVs, Tangents);
		Append(Data, Part, GetAllSections);
	}
}

void UMeshOpsPluginBPLibrary::GetPixelsFromTexture(UObject* WorldContextObject, UTexture2D* Tex, TArray<FLinearColor>& Out, bool Force)
{
	// TODO(stub): reading cooked texture pixels needs an uncompressed, CPU-readable source. Only
	// uncompressed BGRA8 mips are read; anything else returns an empty array.
	if (!Tex || !Tex->PlatformData || Tex->PlatformData->Mips.Num() == 0) { return; }
	if (!Force && Out.Num() > 0) { return; }
	Out.Reset();
	if (Tex->GetPixelFormat() != PF_B8G8R8A8) { MESHOPS_TODO_STUB("GetPixelsFromTexture (compressed texture)"); return; }
	FTexture2DMipMap& Mip = Tex->PlatformData->Mips[0];
	const FColor* Src = reinterpret_cast<const FColor*>(Mip.BulkData.LockReadOnly());
	if (Src)
	{
		Out.Reserve(Mip.SizeX * Mip.SizeY);
		for (int32 i = 0; i < Mip.SizeX * Mip.SizeY; ++i) { Out.Add(FLinearColor(Src[i])); }
	}
	Mip.BulkData.Unlock();
}

void UMeshOpsPluginBPLibrary::GetProcMeshSectionData(UProceduralMeshComponent* Proc, FMeshData& Data, int32 Section)
{
	Data = FMeshData();
	const FProcMeshSection* S = Proc ? Proc->GetProcMeshSection(Section) : nullptr;
	if (!S) { return; }
	for (const FProcMeshVertex& V : S->ProcVertexBuffer)
	{
		Data.Verts.Add(V.Position); Data.Normals.Add(V.Normal); Data.UVs.Add(V.UV0); Data.Colors.Add(FLinearColor(V.Color));
	}
	for (uint32 I : S->ProcIndexBuffer) { Data.Tris.Add((int32)I); }
	Bounds(Data);
}

FMeshData UMeshOpsPluginBPLibrary::InvertMeshDataFaces(FMeshData& Data, bool InPlace)
{
	FMeshData Out = Data;
	for (int32 t = 0; t + 2 < Out.Tris.Num(); t += 3) { Swap(Out.Tris[t + 1], Out.Tris[t + 2]); }
	for (FVector& N : Out.Normals) { N = -N; }
	if (InPlace) { Data = Out; }
	return Out;
}

FTriHitResult UMeshOpsPluginBPLibrary::LineTraceMeshData(FMeshData& Data, FVector Start, FVector Dir, bool& Out)
{
	// Moller-Trumbore against every triangle, nearest hit in front of Start.
	FTriHitResult Best;
	Best.Distance = TNumericLimits<float>::Max();
	const FVector D = Dir.GetSafeNormal();
	FillDefaults(Data);
	for (int32 t = 0; t + 2 < Data.Tris.Num(); t += 3)
	{
		const int32 I0 = Data.Tris[t], I1 = Data.Tris[t + 1], I2 = Data.Tris[t + 2];
		const FVector E1 = Data.Verts[I1] - Data.Verts[I0], E2 = Data.Verts[I2] - Data.Verts[I0];
		const FVector P = FVector::CrossProduct(D, E2);
		const float Det = FVector::DotProduct(E1, P);
		if (FMath::Abs(Det) < KINDA_SMALL_NUMBER) { continue; }
		const FVector S = Start - Data.Verts[I0];
		const float U = FVector::DotProduct(S, P) / Det;
		if (U < 0.f || U > 1.f) { continue; }
		const FVector Q = FVector::CrossProduct(S, E1);
		const float V = FVector::DotProduct(D, Q) / Det;
		if (V < 0.f || U + V > 1.f) { continue; }
		const float Dist = FVector::DotProduct(E2, Q) / Det;
		if (Dist < 0.f || Dist >= Best.Distance) { continue; }
		const float W = 1.f - U - V;
		Best.Hit = true;
		Best.Distance = Dist;
		Best.Location = Start + D * Dist;
		Best.FaceNormal = FVector::CrossProduct(E2, E1).GetSafeNormal();
		Best.Normal = (Data.Normals[I0] * W + Data.Normals[I1] * U + Data.Normals[I2] * V).GetSafeNormal();
		Best.UV = Data.UVs[I0] * W + Data.UVs[I1] * U + Data.UVs[I2] * V;
		Best.Color = Data.Colors[I0] * W + Data.Colors[I1] * U + Data.Colors[I2] * V;
		Best.BaryCoord = FVector(W, U, V);
	}
	Out = Best.Hit;
	if (!Out) { Best.Distance = 0.f; }
	return Best;
}

FMeshData UMeshOpsPluginBPLibrary::MeshBoolean(FMeshData& MeshA, FTransform TransformA, FMeshData& MeshB, FTransform TransformB,
	BooleanType Type, float Tol, float WindingTol, bool Sectioned)
{
	MESHOPS_TODO_STUB("MeshBoolean");
	return MeshA;
}

void UMeshOpsPluginBPLibrary::ProceduralMeshFromMeshData(UProceduralMeshComponent* Mesh, FMeshData& Data, int32 SectionIndex, bool Collision)
{
	if (!Mesh) { return; }
	FillDefaults(Data);
	Mesh->CreateMeshSection_LinearColor(SectionIndex, Data.Verts, Data.Tris, Data.Normals, Data.UVs, Data.Colors,
		TArray<FProcMeshTangent>(), Collision);
}

FMeshData UMeshOpsPluginBPLibrary::ReduceMeshData(FMeshData& Data, float Deviation, float StitchDist)
{
	MESHOPS_TODO_STUB("ReduceMeshData");
	return Data;
}

void UMeshOpsPluginBPLibrary::SetNormalsToFace(FMeshData& Data, bool SplitVertexesFirst)
{
	// Flat shading: with SplitVertexesFirst every triangle gets its own three vertices.
	FillDefaults(Data);
	if (SplitVertexesFirst)
	{
		FMeshData Split;
		Split.SectSizes = Data.SectSizes; Split.NumSections = Data.NumSections;
		for (int32 T : Data.Tris)
		{
			Split.Tris.Add(Split.Verts.Num());
			Split.Verts.Add(Data.Verts[T]); Split.UVs.Add(Data.UVs[T]); Split.Colors.Add(Data.Colors[T]);
		}
		Data = Split;
	}
	FaceNormals(Data);
}

void UMeshOpsPluginBPLibrary::SoftenNormals(FMeshData& Data, float Alpha, float AvgAlpha)
{
	// TODO(verify): blend each normal towards the average normal of all vertices at the same position.
	FillDefaults(Data);
	TMap<FIntVector, FVector> Sum;
	auto Key = [](const FVector& V) { return FIntVector(FMath::RoundToInt(V.X * 10.f), FMath::RoundToInt(V.Y * 10.f), FMath::RoundToInt(V.Z * 10.f)); };
	for (int32 i = 0; i < Data.Verts.Num(); ++i) { Sum.FindOrAdd(Key(Data.Verts[i])) += Data.Normals[i]; }
	const float A = FMath::Clamp(Alpha * (AvgAlpha > 0.f ? AvgAlpha : 1.f), 0.f, 1.f);
	for (int32 i = 0; i < Data.Verts.Num(); ++i)
	{
		Data.Normals[i] = FMath::Lerp(Data.Normals[i], Sum[Key(Data.Verts[i])].GetSafeNormal(), A).GetSafeNormal();
	}
}

FMeshData UMeshOpsPluginBPLibrary::TransformMeshData(FMeshData& Data, FTransform Transform, bool InPlace, FVector Pivot)
{
	FMeshData Out = Data;
	for (FVector& V : Out.Verts) { V = Transform.TransformPosition(V - Pivot) + Pivot; }
	for (FVector& N : Out.Normals) { N = Transform.TransformVectorNoScale(N); }
	Bounds(Out);
	if (InPlace) { Data = Out; }
	return Out;
}

void UMeshOpsPluginBPLibrary::TransformUVs(FMeshData& Data, FTransform Transform)
{
	for (FVector2D& UV : Data.UVs)
	{
		const FVector P = Transform.TransformPosition(FVector(UV.X, UV.Y, 0.f));
		UV = FVector2D(P.X, P.Y);
	}
}

FMeshData UMeshOpsPluginBPLibrary::UnwrapUVs(FMeshData& Data, float Size, bool InPlace, float Alpha)
{
	MESHOPS_TODO_STUB("UnwrapUVs");
	return Data;
}

FMeshData UMeshOpsPluginBPLibrary::WeldMeshData(FMeshData& Data, float Tol, bool InPlace, bool RemoveUnused)
{
	// Merge vertices closer than Tol (grid hashing), keep the first vertex's attributes.
	FMeshData Out = Data;
	FillDefaults(Out);
	const float Cell = FMath::Max(Tol, KINDA_SMALL_NUMBER);
	TMap<FIntVector, TArray<int32>> Grid;
	TArray<int32> Remap; Remap.SetNum(Out.Verts.Num());
	FMeshData W;
	for (int32 i = 0; i < Out.Verts.Num(); ++i)
	{
		const FVector& V = Out.Verts[i];
		const FIntVector C(FMath::FloorToInt(V.X / Cell), FMath::FloorToInt(V.Y / Cell), FMath::FloorToInt(V.Z / Cell));
		int32 Found = INDEX_NONE;
		for (int32 dz = -1; dz <= 1 && Found == INDEX_NONE; ++dz)
			for (int32 dy = -1; dy <= 1 && Found == INDEX_NONE; ++dy)
				for (int32 dx = -1; dx <= 1 && Found == INDEX_NONE; ++dx)
					if (const TArray<int32>* L = Grid.Find(C + FIntVector(dx, dy, dz)))
						for (int32 j : *L) { if (FVector::DistSquared(W.Verts[j], V) <= Tol * Tol) { Found = j; break; } }
		if (Found == INDEX_NONE)
		{
			Found = W.Verts.Add(V); W.Normals.Add(Out.Normals[i]); W.UVs.Add(Out.UVs[i]); W.Colors.Add(Out.Colors[i]);
			Grid.FindOrAdd(C).Add(Found);
		}
		Remap[i] = Found;
	}
	for (int32 T : Out.Tris) { W.Tris.Add(Remap[T]); }
	W.SectSizes = Out.SectSizes; W.NumSections = Out.NumSections;
	if (RemoveUnused)
	{
		TArray<int32> NewIndex; NewIndex.Init(INDEX_NONE, W.Verts.Num());
		FMeshData C;
		for (int32& T : W.Tris)
		{
			if (NewIndex[T] == INDEX_NONE)
			{
				NewIndex[T] = C.Verts.Add(W.Verts[T]); C.Normals.Add(W.Normals[T]); C.UVs.Add(W.UVs[T]); C.Colors.Add(W.Colors[T]);
			}
			T = NewIndex[T];
		}
		C.Tris = W.Tris; C.SectSizes = W.SectSizes; C.NumSections = W.NumSections;
		W = C;
	}
	Bounds(W);
	if (InPlace) { Data = W; }
	return W;
}
