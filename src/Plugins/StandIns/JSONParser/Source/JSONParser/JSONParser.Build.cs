// Stand-in for the third-party module JSONParser (see ../../JSONParser.uplugin).
using UnrealBuildTool;

public class JSONParser : ModuleRules
{
	public JSONParser(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Json", "JsonUtilities" });
	}
}
