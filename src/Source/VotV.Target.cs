using UnrealBuildTool;

public class VotVTarget : TargetRules
{
    public VotVTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        bUsePDBFiles = false;
        DefaultBuildSettings = BuildSettingsVersion.V2;
        ExtraModuleNames.Add("VotV_Mobile");
        // VotV_Coop links Android-only prebuilt deps (ThirdParty/CoopDeps: protobuf, GameNetworkingSockets).
        // There are no iOS builds of them yet, so co-op is left out of the iOS target for now.
        if (Target.Platform != UnrealTargetPlatform.IOS)
        {
            ExtraModuleNames.Add("VotV_Coop");
        }
        ExtraModuleNames.Add("MSC_Record");
        ExtraModuleNames.Add("NativeFunctionLibrary");
        ExtraModuleNames.Add("RyRuntime");
        if (Target.Platform == UnrealTargetPlatform.Android)
        {
            bOverrideBuildEnvironment = true;
            AdditionalLinkerArguments = " -Wl,--no-threads";
        }
        else if (Target.Platform == UnrealTargetPlatform.IOS)
        {
            // iOS port (skeleton): Metal-only (SF_METAL_MRT), arm64, no bitcode.
            // Signing, bundle id and plist data come from [/Script/IOSRuntimeSettings.IOSRuntimeSettings]
            // in Config/DefaultEngine.ini. See docs/ios/BUILD.md.
            // TODO(ios): if UE 4.27 UBT is used with Xcode 14+, engine-side toolchain patches may be needed
            // (IOSToolChain.cs warnings/flags); keep them in the engine, not here.
        }
    }
}
