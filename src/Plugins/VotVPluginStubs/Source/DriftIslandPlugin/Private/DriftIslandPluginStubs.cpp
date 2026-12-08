// /Script/DriftIslandPlugin stand-in. Clean-room body.
#include "DriftIslandPluginStubs.h"
#include "Components/SplineComponent.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, DriftIslandPlugin)

float UDriftIslandBlueprintFunctionLibrary::GetDistanceAlongSplineAtWorldLocation(const USplineComponent* InSpline, const FVector InWorldLocation)
{
	if (!InSpline) { return 0.f; }
	const float Key = InSpline->FindInputKeyClosestToWorldLocation(InWorldLocation);
	return InSpline->GetDistanceAlongSplineAtSplineInputKey(Key);
}
