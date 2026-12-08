// Stand-in for /Script/MagicNodeRuntime (the third-party MagicNode plugin's runtime module).
// VotV's mn_*__CPP classes derive from UMagicNode, and its magicnodes/*.uasset assets are
// UMagicNodeScript objects. The real plugin compiles C++ typed in the editor into those classes; here
// they are ordinary classes in the VotV module, so only the base types are needed.
// Names and property types come from the reflection tables of the player's own exe.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MagicNode.generated.h"

UCLASS(Blueprintable, BlueprintType)
class MAGICNODERUNTIME_API UMagicNode : public UObject
{
	GENERATED_BODY()

public:
	// Signals the Blueprint node that the script finished. The compiled VotV nodes only use static
	// Execute functions, so nothing waits on it here.
	UFUNCTION(BlueprintCallable, Category="MagicNode")
	void Finish();
};

UCLASS(BlueprintType)
class MAGICNODERUNTIME_API UMagicNodeScript : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TSubclassOf<UMagicNode> RuntimeScriptClass;
};
