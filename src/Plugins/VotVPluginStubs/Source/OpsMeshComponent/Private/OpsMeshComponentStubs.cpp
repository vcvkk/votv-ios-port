// /Script/OpsMeshComponent stand-in: the two KismetOpsMeshLibrary functions VotV content calls
// (objects/misc/backroomsChunkGenerator). They match the engine's KismetProceduralMeshLibrary
// functions of the same names and parameters, so they forward to them.
#include "OpsMeshComponentStubs.h"
#include "KismetProceduralMeshLibrary.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, OpsMeshComponent)

void UKismetOpsMeshLibrary::GenerateBoxMesh(FVector BoxRadius, TArray<FVector>& Vertices, TArray<int32>& Triangles,
	TArray<FVector>& Normals, TArray<FVector2D>& UVs, TArray<FProcMeshTangent>& Tangents)
{
	UKismetProceduralMeshLibrary::GenerateBoxMesh(BoxRadius, Vertices, Triangles, Normals, UVs, Tangents);
}

void UKismetOpsMeshLibrary::GetSectionFromStaticMesh(UStaticMesh* InMesh, int32 LODIndex, int32 SectionIndex,
	TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector>& Normals, TArray<FVector2D>& UVs, TArray<FProcMeshTangent>& Tangents)
{
	UKismetProceduralMeshLibrary::GetSectionFromStaticMesh(InMesh, LODIndex, SectionIndex, Vertices, Triangles, Normals, UVs, Tangents);
}
