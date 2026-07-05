// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#pragma once

#include "CoreMinimal.h"
#include "BaseTools/BaseMeshProcessingTool.h"
#include "InteractiveToolManager.h"
#include "WireModelingToolsLog.h"
#include "WireMeshTool.generated.h"


/** Material Modes for Mesh Inspector Tool */
UENUM()
enum class EWireMeshToolPreviewMode : uint8
{
	/** Output material */
	Output,
	/** Flat Shaded Material, ie with per-triangle normals */
	FlatShaded,
	/** Grey material */
	Grey,
	/** Transparent material, with opacity/color controls */
	Transparent,
	/** Tangent/Normal material */
	TangentNormal,
	/** Vertex Color material */
	VertexColor,
	/** Polygroup Color material */
	GroupColor,
	/** Checkerboard material */
	Checkerboard
};

UCLASS()
class WIREMODELINGTOOLS_API UWireMeshToolProperties : public UInteractiveToolPropertySet
{
	GENERATED_BODY()
public:
	/** Include/Exclude from wires list */
	UPROPERTY(EditAnywhere, Category = Mesh)
	bool bIncludeRegularEdges = false;
	
	/** Include/Exclude from wires list */
	UPROPERTY(EditAnywhere, Category = Mesh)
	bool bIncludePolygroupBoundaryEdges = true;
	
	/** Include/Exclude from wires list */
	UPROPERTY(EditAnywhere, Category = Mesh)
	bool bIncludeBoundaryEdges = true;
	
	/** Thickness of the generate wireframe */
	UPROPERTY(EditAnywhere, Category = Mesh, meta = (UIMin = "0.0001", ClampMin = "0.0001"))
	double WireThickness = 0.05f;

	/** Number of sides for the wires */
	UPROPERTY(EditAnywhere, Category = Mesh, meta = (UIMin = "3", ClampMin = "3"))
	int WireSides = 4;

	/* Whether to use uniform nodes over smallest nodes */
	UPROPERTY(EditAnywhere, Category = Mesh)
	bool bUniformNodes = false;

	/** Select grid aligned or normalized UVs */
	UPROPERTY(EditAnywhere, Category = UVs)
	bool bPackUVs = true;

	/** Padding used to space out packed UVs */
	UPROPERTY(EditAnywhere, Category = UVs, meta=(ClampMin=0, ClampMax=1, UIMin=0, UIMax=1))
	float UVPadding = 0.05f;
		
	/** Multiplier to the number of relaxation steps in UV tutte embedding algorithm */
	UPROPERTY(EditAnywhere, Category = UVs, meta=(ClampMin=0, ClampMax=10, UIMin=0, UIMax=10))
	float UVRelaxStepFactor = 1.0f;

	/** Vertex color apply to nodes */
	UPROPERTY(EditAnywhere, Category = VertexColors)
	FLinearColor NodeVertexColor = FLinearColor::Red;

	/** Vertex color apply to wires */
	UPROPERTY(EditAnywhere, Category = VertexColors)
	FLinearColor WireVertexColor = FLinearColor::Green;
	
	/** Switch between single material or separate material for nodes and wires */
	UPROPERTY(EditAnywhere, Category = Materials)
	bool bUseSeparateMaterialForWires = false;

	/** Material apply to nodes */
	UPROPERTY(EditAnywhere, Category = Materials)
	UMaterialInterface* NodeMaterial = nullptr;

	/** Material apply to wires */
	UPROPERTY(EditAnywhere, Category = Materials, meta=(EditCondition=bUseSeparateMaterialForWires, EditConditionHides))
	UMaterialInterface* WireMaterial = nullptr;

	/** Show hide source mesh */
	UPROPERTY(EditAnywhere, Category = Preview)
	bool bShowSourceMesh = false;
	
	/** Show/Hide wireframe */
	UPROPERTY(EditAnywhere, Category = Preview)
	bool bPreviewWireframe = true;

	/** Controls preview rendering mode */
	UPROPERTY(EditAnywhere, Category = Preview)
	EWireMeshToolPreviewMode PreviewMode = EWireMeshToolPreviewMode::Output;

	UPROPERTY(EditAnywhere, Category = Preview, meta = (EditConditionHides, EditCondition = "PreviewMode == EWireMeshToolPreviewMode::Transparent"))
	FLinearColor PreviewColor = FLinearColor(0.5f, 0.5f, 0.5f, 0.5f);

	UPROPERTY(EditAnywhere, Category = Preview, meta = (EditConditionHides, EditCondition = "PreviewMode == EWireMeshToolPreviewMode::Transparent"))
	bool bTwoSidedPreview = true;

	UPROPERTY(EditAnywhere, Category = Preview, meta = (EditConditionHides, EditCondition = "PreviewMode == EWireMeshToolPreviewMode::VertexColor || PreviewMode == EWireMeshToolPreviewMode::GroupColor"))
	bool bFlatShadingPreview = true;

	UPROPERTY(EditAnywhere, Category = Preview, meta = (EditConditionHides, EditCondition = "PreviewMode == EWireMeshToolPreviewMode::Checkerboard"))
	double PreviewCheckerboardDensity = 50.0; 
};

UCLASS()
class WIREMODELINGTOOLS_API UWireMeshTool : public UBaseMeshProcessingTool
{
	GENERATED_BODY()
	
public:
	UWireMeshTool();

	virtual void InitializeProperties() override;
	virtual void OnShutdown(EToolShutdownType ShutdownType) override;
	
	virtual TUniquePtr<UE::Geometry::FDynamicMeshOperator> MakeNewOperator() override;

	virtual bool HasMeshTopologyChanged() const override;

	virtual FText GetToolMessageString() const override;
	virtual FText GetAcceptTransactionName() const override;

protected:
	UPROPERTY()
	TObjectPtr<UWireMeshToolProperties> Settings = nullptr;

	void DisplayOpResultMessage(const UE::Geometry::FGeometryResult& OpResult);

	void UpdatePreview();
	void FixInvalidMaterials();
	void SetPreviewMaterials();
};

UCLASS()
class WIREMODELINGTOOLS_API UWireMeshToolBuilder : public UBaseMeshProcessingToolBuilder
{
	GENERATED_BODY()
public:
	virtual USingleTargetWithSelectionTool* CreateNewTool(const FToolBuilderState& SceneState) const override
	{
		UWireMeshTool* NewTool = NewObject<UWireMeshTool>(SceneState.ToolManager);
		return NewTool;
	}
};
