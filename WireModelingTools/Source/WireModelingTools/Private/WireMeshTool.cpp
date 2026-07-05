// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#include "WireMeshTool.h"
#include "ModelingToolTargetUtil.h"
#include "WireMeshOp.h"
#include "ToolSetupUtil.h"
#include "WireModelingToolsLog.h"
#include "Components/DynamicMeshComponent.h"
#include "Util/ColorConstants.h"

using namespace UE::Geometry;

#define LOCTEXT_NAMESPACE "WireMeshTool"

UWireMeshTool::UWireMeshTool()
{
	SetToolDisplayName(LOCTEXT("ToolName", "Wire Mesh"));
}

void UWireMeshTool::InitializeProperties()
{
	Settings = NewObject<UWireMeshToolProperties>(this);
	AddToolPropertySource(Settings);
	Settings->RestoreProperties(this);

	// Parameters
	
	Settings->WatchProperty(Settings->bIncludePolygroupBoundaryEdges,[&](bool) { InvalidateResult(); });
	Settings->WatchProperty(Settings->bIncludeBoundaryEdges,[&](bool) { InvalidateResult(); });
	Settings->WatchProperty(Settings->bIncludeRegularEdges,[&](bool) { InvalidateResult(); });
	
	Settings->WatchProperty(Settings->WireThickness,[&](float) { InvalidateResult(); });
	Settings->WatchProperty(Settings->WireSides,[&](int) { InvalidateResult(); });
	Settings->WatchProperty(Settings->bUniformNodes,[&](bool) { InvalidateResult(); });
	
	Settings->WatchProperty(Settings->bUseSeparateMaterialForWires,[&](bool) { InvalidateResult(); });
	Settings->WatchProperty(Settings->NodeMaterial, [&](UMaterialInterface*) { FixInvalidMaterials(); SetPreviewMaterials(); });
	Settings->WatchProperty(Settings->WireMaterial, [&](UMaterialInterface*) { FixInvalidMaterials(); SetPreviewMaterials(); });
	
	Settings->WatchProperty(Settings->bPackUVs,[&](bool) { InvalidateResult(); });
	Settings->WatchProperty(Settings->UVPadding,[&](float) { InvalidateResult(); });
	Settings->WatchProperty(Settings->UVRelaxStepFactor,[&](float) { InvalidateResult(); });

	Settings->WatchProperty(Settings->NodeVertexColor, [&](FLinearColor) { InvalidateResult(); });
	Settings->WatchProperty(Settings->WireVertexColor, [&](FLinearColor) { InvalidateResult(); });
	
	Preview->OnOpCompleted.AddWeakLambda(this, [this](const UE::Geometry::FDynamicMeshOperator* Op)
	{
		DisplayOpResultMessage(Op->GetResultInfo());
		UpdatePreview();
	});

	FixInvalidMaterials();

	// Preview

	Settings->WatchProperty(Settings->bShowSourceMesh, [&](bool) { UpdatePreview(); });
	Settings->WatchProperty(Settings->bPreviewWireframe, [&](bool){ UpdatePreview(); });
	Settings->WatchProperty(Settings->PreviewMode, [&](EWireMeshToolPreviewMode){ UpdatePreview(); });
	Settings->WatchProperty(Settings->PreviewColor, [&](FLinearColor){ UpdatePreview(); });
	Settings->WatchProperty(Settings->bTwoSidedPreview, [&](bool){ UpdatePreview(); });
	Settings->WatchProperty(Settings->bFlatShadingPreview, [&](bool){ UpdatePreview(); });
	Settings->WatchProperty(Settings->PreviewCheckerboardDensity, [&](double){ UpdatePreview(); });
	
	UpdatePreview();
}

void UWireMeshTool::OnShutdown(EToolShutdownType ShutdownType)
{
	Settings->SaveProperties(this);

	if (ShutdownType == EToolShutdownType::Accept)
	{
		TArray<UMaterialInterface*> Materials = { Settings->NodeMaterial };
		if (Settings->bUseSeparateMaterialForWires)
		{
			Materials.Add(Settings->WireMaterial);
		}

		UE::ToolTarget::CommitMaterialSetUpdate(Target, FComponentMaterialSet(Materials), true);
		UE::ToolTarget::CommitMaterialSetUpdate(Target, FComponentMaterialSet(Materials), false);

		UPrimitiveComponent* OutComponent = UE::ToolTarget::GetTargetComponent(Target);
		if (UDynamicMeshComponent* DynamicMeshComponent = Cast<UDynamicMeshComponent>(OutComponent))
		{
			DynamicMeshComponent->SetNumMaterials(Materials.Num());
		}
	}
}

FText UWireMeshTool::GetToolMessageString() const
{
	return LOCTEXT("StartWireMeshToolMessage", "start wire mesh creation.");
}

FText UWireMeshTool::GetAcceptTransactionName() const
{
	return LOCTEXT("WireMeshToolTransaction", "wire mesh creation.");
}

void UWireMeshTool::DisplayOpResultMessage(const FGeometryResult& OpResult)
{
	if (OpResult.HasFailed())
	{
		TArray<FText> ErrorTexts;
		for (const FGeometryError& Error : OpResult.Errors)
		{
			ErrorTexts.Add(Error.Message);
		}
		GetToolManager()->DisplayMessage(FText::Join(FText::FromString("\n"), ErrorTexts), EToolMessageLevel::UserError);
	}
	else if (OpResult.Warnings.Num() > 0)
	{
		TArray<FText> WarningTexts;
		for (const FGeometryWarning& Warning : OpResult.Warnings)
		{
			WarningTexts.Add(Warning.Message);
		}
		GetToolManager()->DisplayMessage(FText::GetEmpty(), EToolMessageLevel::UserError);
		GetToolManager()->DisplayMessage(FText::Join(FText::FromString("\n"), WarningTexts), EToolMessageLevel::UserWarning);
	}
	else
	{
		GetToolManager()->DisplayMessage(FText::GetEmpty(), EToolMessageLevel::UserError);
		GetToolManager()->DisplayMessage(FText::GetEmpty(), EToolMessageLevel::UserWarning);
	}
}

void UWireMeshTool::UpdatePreview()
{
	UE::ToolTarget::SetSourceObjectVisible(Target, Settings->bShowSourceMesh);
	
	GetUPreviewMesh()->EnableWireframe(Settings->bPreviewWireframe);
	
	SetPreviewMaterials();

	if (Settings->PreviewMode != EWireMeshToolPreviewMode::GroupColor)
	{
		GetUPreviewMesh()->ClearTriangleColorFunction(UPreviewMesh::ERenderUpdateMode::FastUpdate);
	}
	else
	{
		GetUPreviewMesh()->SetTriangleColorFunction([this](const FDynamicMesh3* Mesh, int TriangleID)
		{
			return LinearColors::SelectFColor(GetUPreviewMesh()->GetMesh()->GetTriangleGroup(TriangleID));
		}, UPreviewMesh::ERenderUpdateMode::FastUpdate);
	}
}

bool UWireMeshTool::HasMeshTopologyChanged() const 
{ 
	return true; 
}

TUniquePtr<FDynamicMeshOperator> UWireMeshTool::MakeNewOperator()
{
	FWireMeshOp::FOptions WireMeshOptions;

	WireMeshOptions.bIncludePolygroupBoundaryEdges = Settings->bIncludePolygroupBoundaryEdges;
	WireMeshOptions.bIncludeBoundaryEdges = Settings->bIncludeBoundaryEdges;
	WireMeshOptions.bIncludeRegularEdges = Settings->bIncludeRegularEdges;
	
	WireMeshOptions.LinkThickness = Settings->WireThickness;
	WireMeshOptions.LinkSteps = Settings->WireSides;
	WireMeshOptions.bUniformNodes = Settings->bUniformNodes;
	
	WireMeshOptions.bSplitMaterials = Settings->bUseSeparateMaterialForWires;
	
	WireMeshOptions.bPackUVs = Settings->bPackUVs;
	WireMeshOptions.UVPadding = Settings->UVPadding;
	WireMeshOptions.UVRelaxStepFactor = Settings->UVRelaxStepFactor;

	WireMeshOptions.NodeVertexColor = Settings->NodeVertexColor;
	WireMeshOptions.LinkVertexColor = Settings->WireVertexColor;
	
	TUniquePtr<FWireMeshOp> MeshOp = MakeUnique<FWireMeshOp>(&GetInitialMesh(), WireMeshOptions);
	MeshOp->SetTransform(GetPreviewTransform());

	return MeshOp;
}

void UWireMeshTool::FixInvalidMaterials()
{
	UPrimitiveComponent* OutComponent = UE::ToolTarget::GetTargetComponent(Target);

	if (!Settings->NodeMaterial)
	{
		Settings->NodeMaterial = OutComponent->GetMaterial(0);
	}
	if (!Settings->NodeMaterial)
	{
		Settings->NodeMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	
	if (!Settings->WireMaterial)
	{
		if (OutComponent->GetNumMaterials() > 1)
		{
			Settings->WireMaterial = OutComponent->GetMaterial(1);
		}
		else
		{
			Settings->WireMaterial = Settings->NodeMaterial;
		}
	}
}

void UWireMeshTool::SetPreviewMaterials()
{
	if (Settings->PreviewMode == EWireMeshToolPreviewMode::Output)
	{
		if (Settings->bUseSeparateMaterialForWires)
		{
			GetUPreviewMesh()->SetMaterials({ Settings->NodeMaterial, Settings->WireMaterial });
		}
		else
		{
			GetUPreviewMesh()->SetMaterials({ Settings->NodeMaterial });
		}
		
		return;
	}

	UMaterialInstanceDynamic* PreviewMaterial = nullptr;

	if (Settings->PreviewMode == EWireMeshToolPreviewMode::FlatShaded)
	{
		PreviewMaterial = UMaterialInstanceDynamic::Create(ToolSetupUtil::GetDefaultSculptMaterial(GetToolManager()), this);
		PreviewMaterial->SetScalarParameterValue(TEXT("FlatShading"), 1.0f);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::Grey)
	{
		PreviewMaterial = UMaterialInstanceDynamic::Create(ToolSetupUtil::GetImageBasedSculptMaterial(GetToolManager(), ToolSetupUtil::ImageMaterialType::DefaultBasic), this);
		PreviewMaterial->SetScalarParameterValue(TEXT("FlatShading"), 0.0f);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::Transparent)
	{
		PreviewMaterial = ToolSetupUtil::GetTransparentSculptMaterial(GetToolManager(), Settings->PreviewColor, Settings->PreviewColor.A, Settings->bTwoSidedPreview);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::TangentNormal)
	{
		PreviewMaterial = UMaterialInstanceDynamic::Create(ToolSetupUtil::GetImageBasedSculptMaterial(GetToolManager(), ToolSetupUtil::ImageMaterialType::TangentNormalFromView), this);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::VertexColor)
	{
		PreviewMaterial = ToolSetupUtil::GetVertexColorMaterial(GetToolManager());
		PreviewMaterial->SetScalarParameterValue(TEXT("FlatShading"), Settings->bFlatShadingPreview ? 1.0f : 0.0f);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::GroupColor)
	{
		PreviewMaterial = ToolSetupUtil::GetVertexColorMaterial(GetToolManager());
		PreviewMaterial->SetScalarParameterValue(TEXT("FlatShading"), Settings->bFlatShadingPreview ? 1.0f : 0.0f);
	}
	else if (Settings->PreviewMode == EWireMeshToolPreviewMode::Checkerboard)
	{
		PreviewMaterial = ToolSetupUtil::GetUVCheckerboardMaterial(Settings->PreviewCheckerboardDensity);
	}

	if (Settings->bUseSeparateMaterialForWires)
	{
		GetUPreviewMesh()->SetMaterials({ PreviewMaterial, PreviewMaterial });
	}
	else
	{
		GetUPreviewMesh()->SetMaterials({ PreviewMaterial });
	}
}

#undef LOCTEXT_NAMESPACE
