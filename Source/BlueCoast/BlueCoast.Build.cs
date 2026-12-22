using UnrealBuildTool;

public class BlueCoast : ModuleRules
{
	public BlueCoast(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Water", "NetCore",
			"Slate", "SlateCore", "RenderCore", "MoviePlayer", "Json", "JsonUtilities", "AudioExtensions",
			"ImageWrapper", "MeshDescription", "StaticMeshDescription", "Landscape", "ProceduralMeshComponent"
		});

		// Steering-wheel force feedback through DirectInput (part of the Windows SDK, no extra install)
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "dinput8.lib", "dxguid.lib" });
		}
	}
}
