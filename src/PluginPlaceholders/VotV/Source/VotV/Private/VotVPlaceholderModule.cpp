// PLACEHOLDER module for /Script/VotV (blocker #0). Contains no game code on purpose.
#include "Modules/ModuleManager.h"
#include "VotVBlocker0.h"

class FVotVPlaceholderModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogTemp, Error,
			TEXT("[VotV] PLACEHOLDER native module loaded. /Script/VotV game natives are missing (blocker #0); ")
			TEXT("cooked Blueprints from the PC pak will not load. See PluginPlaceholders/VotV/README.md."));
	}
};

IMPLEMENT_MODULE(FVotVPlaceholderModule, VotV)
