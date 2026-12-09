// Bodies for the /Script/RHIManager stand-in. Clean-room. iOS always renders with Metal, so the
// Windows RHI switch has nothing to do here: report the default entry and ignore changes.
#include "RHIManagerStandin.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, RHIManager)
DEFINE_LOG_CATEGORY_STATIC(LogRHIManagerStandin, Log, All);

EGraphicsRHI URHIManagerBPLibrary::GetCurrentGraphicsRHI()
{
	return EGraphicsRHI::RHI_DX11;
}

void URHIManagerBPLibrary::SetGraphicsRHI(EGraphicsRHI GraphicsRHI)
{
	UE_LOG(LogRHIManagerStandin, Log, TEXT("SetGraphicsRHI(%d) ignored: this platform uses Metal only"), (int32)GraphicsRHI);
}
