using UnrealBuildTool;

public class BlueCoast : ModuleRules
{
	public BlueCoast(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Water", "NetCore",
			"Slate", "SlateCore", "RenderCore", "MoviePlayer", "Json", "JsonUtilities",
			"ImageWrapper", "MeshDescription", "StaticMeshDescription", "Landscape", "ProceduralMeshComponent"
		});
	}
}
