// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT 

#include "WireModelingToolsModule.h"
#include "WireModelingToolsStyle.h"
#include "WireModelingToolsCommands.h"
#include "WireModelingToolsLog.h"
#include "WireMeshTool.h"

DEFINE_LOG_CATEGORY(LogWireMeshTool);

#define LOCTEXT_NAMESPACE "WireModelingToolsModule"

void FWireModelingToolsModule::StartupModule()
{
	FWireModelingToolsStyle::Initialize();
	FWireModelingToolsCommands::Register();

	IModularFeatures::Get().RegisterModularFeature(IModelingModeToolExtension::GetModularFeatureName(), this);
}

void FWireModelingToolsModule::ShutdownModule()
{
	IModularFeatures::Get().UnregisterModularFeature(IModelingModeToolExtension::GetModularFeatureName(), this);

	FWireModelingToolsCommands::Unregister();
	FWireModelingToolsStyle::Shutdown();
}

// IModelingModeToolExtension API implementation

FText FWireModelingToolsModule::GetExtensionName()
{
	return LOCTEXT("ExtensionName", "WireMeshExtension");
}

FText FWireModelingToolsModule::GetToolSectionName()
{
	return LOCTEXT("SectionName", "Wire");
}

void FWireModelingToolsModule::GetExtensionTools(const FExtensionToolQueryInfo& QueryInfo, TArray<FExtensionToolDescription>& ToolsOut)
{
	FExtensionToolDescription WireMeshToolInfo;
	WireMeshToolInfo.ToolName = LOCTEXT("WireMeshTool", "Create Wire Mesh");
	WireMeshToolInfo.ToolCommand = FWireModelingToolsCommands::Get().BeginWireMeshTool;
	WireMeshToolInfo.ToolBuilder = NewObject<UWireMeshToolBuilder>();
	ToolsOut.Add(WireMeshToolInfo);
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FWireModelingToolsModule, WireModelingTools)