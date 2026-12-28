using UnrealBuildTool;

public class LastStandEditor : ModuleRules
{
	public LastStandEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd", "EditorSubsystem", "Json", "GameplayTags",
			"StateTreeModule", "StateTreeEditorModule", "PropertyBindingUtils"
		});
	}
}
