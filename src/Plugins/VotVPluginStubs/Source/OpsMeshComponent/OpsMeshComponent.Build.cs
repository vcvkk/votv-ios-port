// Stand-in for the third-party module OpsMeshComponent (see VotVPluginStubs.uplugin).
using UnrealBuildTool;

public class OpsMeshComponent : ModuleRules
{
	public OpsMeshComponent(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent" });
	}
}
