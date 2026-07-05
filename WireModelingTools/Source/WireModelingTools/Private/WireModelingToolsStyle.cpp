// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#include "WireModelingToolsStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/AppStyle.h"
#include "Interfaces/IPluginManager.h"
#include "SlateOptMacros.h"
#include "Styling/SlateStyleMacros.h"

// IMAGE_BRUSH_SVG macro used below needs RootToContentDir
#define RootToContentDir StyleSet->RootToContentDir

FString FWireModelingToolsStyle::InContent(const FString& RelativePath, const ANSICHAR* Extension)
{
	static FString ContentDir = IPluginManager::Get().FindPlugin(TEXT("WireModelingTools"))->GetContentDir();
	return (ContentDir / RelativePath) + Extension;
}

TSharedPtr<FSlateStyleSet> FWireModelingToolsStyle::StyleSet = nullptr;

TSharedPtr<ISlateStyle> FWireModelingToolsStyle::Get()
{
	return StyleSet;
}

FName FWireModelingToolsStyle::GetStyleSetName()
{
	static FName StyleName(TEXT("WireModelingToolsStyle"));
	return StyleName;
}

BEGIN_SLATE_FUNCTION_BUILD_OPTIMIZATION

void FWireModelingToolsStyle::Initialize()
{
	// Const icon sizes
	const FVector2D Icon20x20(20.0f, 20.0f);

	// Only register once
	if (StyleSet.IsValid())
	{
		return;
	}

	StyleSet = MakeShareable(new FSlateStyleSet(GetStyleSetName()));
	StyleSet->SetContentRoot(IPluginManager::Get().FindPlugin(TEXT("WireModelingTools"))->GetContentDir());
	StyleSet->SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

	{
		StyleSet->Set("WireModelingToolsCommands.BeginWireMeshTool", new IMAGE_BRUSH_SVG("Icons/CreateWireMeshIcon", Icon20x20));
	}

	FSlateStyleRegistry::RegisterSlateStyle(*StyleSet.Get());
};

END_SLATE_FUNCTION_BUILD_OPTIMIZATION

#undef RootToContentDir

void FWireModelingToolsStyle::Shutdown()
{
	if (StyleSet.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleSet.Get());
		ensure(StyleSet.IsUnique());
		StyleSet.Reset();
	}
}
