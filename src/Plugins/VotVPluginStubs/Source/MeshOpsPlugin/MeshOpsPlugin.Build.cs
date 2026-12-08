// Stand-in for the third-party module MeshOpsPlugin (see VotVPluginStubs.uplugin).
using UnrealBuildTool;

public class MeshOpsPlugin : ModuleRules
{
	public MeshOpsPlugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent" });
	}
}
