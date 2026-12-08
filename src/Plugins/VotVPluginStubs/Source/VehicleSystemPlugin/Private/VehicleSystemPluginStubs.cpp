// /Script/VehicleSystemPlugin stand-in: only VehicleSystemFunctions::SetAngularDamping, which
// objects/waterFloatMaster calls. Clean-room body.
#include "VehicleSystemPluginStubs.h"
#include "Components/PrimitiveComponent.h"
#include "Modules/ModuleManager.h"
#include "PhysicsEngine/BodyInstance.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, VehicleSystemPlugin)

void UVehicleSystemFunctions::SetAngularDamping(UPrimitiveComponent* target, float InDamping, FName BoneName)
{
	if (FBodyInstance* BI = target ? target->GetBodyInstance(BoneName) : nullptr)
	{
		BI->AngularDamping = InDamping;
		BI->UpdateDampingProperties();
	}
}
