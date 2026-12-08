// Reconstructed /Script/VotV module entry point.
#include "Modules/ModuleManager.h"
#include "VotVNativeShared.h"

DEFINE_LOG_CATEGORY(LogVotVNative);

class FVotVModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogVotVNative, Log,
			TEXT("[VotV] Reconstructed natives for 0.10.0_2 loaded. Functions marked TODO in docs/ios/NATIVES-VotV.md ")
			TEXT("are stubs and log a warning the first time they run."));
	}
};

IMPLEMENT_MODULE(FVotVModule, VotV)
