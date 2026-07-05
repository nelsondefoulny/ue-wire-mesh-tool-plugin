// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#include "WireMeshOp_Prototype.h"

#include "DynamicMeshEditor.h"
#include "MeshAttributes.h"
#include "ModelingToolTargetUtil.h"
#include "PreviewMesh.h"
#include "UDynamicMesh.h"
#include "CompGeom/ConvexHull3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/MeshTangents.h"
#include "Generators/LineSegmentGenerators.h"
#include "Generators/MeshShapeGenerator.h"
#include "ParameterizationOps/ParameterizeMeshOp.h"

using namespace UE::Geometry;

FWireMeshOp_Prototype::FWireMeshOp_Prototype(const FDynamicMesh3* Mesh, const FOptions& Options)
    : WireMeshOptions(Options)
{
    ResultMesh->Copy(*Mesh);
}

void FWireMeshOp_Prototype::SetTransform(const FTransformSRT3d& XForm)
{
	ResultTransform = XForm;
}

void FWireMeshOp_Prototype::CalculateResult(FProgressCancel* Progress)
{
    InitFromMesh();

    ResultMesh->Clear();

    ResultMesh->EnableTriangleGroups();
    ResultMesh->EnableVertexNormals(FVector3f(0, 0, 1));
    ResultMesh->EnableVertexColors(FVector3f(1, 1, 1));
    ResultMesh->EnableVertexUVs(FVector2f(0, 0));
    
    ResultMesh->EnableAttributes();
    ResultMesh->Attributes()->EnableMaterialID();
    ResultMesh->Attributes()->EnableTangents();
    ResultMesh->Attributes()->EnablePrimaryColors();

    ResultMesh->Attributes()->SetNumUVLayers(1);
    ResultMesh->Attributes()->SetNumPolygroupLayers(Nodes.Num() + Links.Num());
    
    FDynamicMeshNormalOverlay* NormalOverlay = ResultMesh->Attributes()->PrimaryNormals();
    FDynamicMeshNormalOverlay* TangentsOverlayX = ResultMesh->Attributes()->PrimaryTangents();
    FDynamicMeshNormalOverlay* TangentsOverlayY = ResultMesh->Attributes()->PrimaryBiTangents();
    FDynamicMeshUVOverlay* UVOverlay = ResultMesh->Attributes()->GetUVLayer(0);
    FDynamicMeshMaterialAttribute* MaterialIDs = ResultMesh->Attributes()->GetMaterialID();
    FDynamicMeshColorOverlay* ColorOverlay = ResultMesh->Attributes()->PrimaryColors();

    NodeVertexColorIndices = FIndex3i(
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Red)),
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Red)),
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Red))
    );

    LinkVertexColorIndices = FIndex3i(
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Green)),
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Green)),
    ColorOverlay->AppendElement(ToVector4<float>(FLinearColor::Green))
    );
    
    FUVGrid NodeUVGrid(Nodes.Num(), 1.0f / 1.5f, 0.05f, {0.0f,0.8f, 1.0f, 0.2f});
    
    for (int NodeID = 0; NodeID < Nodes.Num(); NodeID++)
    {
        GenerateNodeVertices(NodeID);
        BuildNodeTriangles(NodeID, NodeUVGrid);
    }
    
    // Remove unused opposite vertices
    ResultMesh->RemoveUnusedVertices();
    
    FUVGrid LinkUVGrid(Links.Num(), 6.0f, 0.05f, {0.0f, 0.0f, 1.0f, 0.8f});
    for (int LinkID = 0; LinkID < Links.Num(); LinkID++)
    {
        BuildLinkTriangles(LinkID, LinkUVGrid);
    }

    FMeshNormals::InitializeOverlayToPerVertexNormals(NormalOverlay, false);

    FMeshTangentsf Tangents(ResultMesh.Get());
    Tangents.ComputeTriVertexTangents(NormalOverlay, UVOverlay, { false, true });
    Tangents.CopyToOverlays(*ResultMesh);
}

void FWireMeshOp_Prototype::InitFromMesh()
{
    TMap<int32, int32> VertToNodeIndexMap;

    for(int32 EdgeID : ResultMesh->EdgeIndicesItr())
    {
        if(!ResultMesh->IsBoundaryEdge(EdgeID) && !ResultMesh->IsGroupBoundaryEdge(EdgeID))
            continue;
        
        FDynamicMesh3::FEdge Edge = ResultMesh->GetEdge(EdgeID);
        
        auto FindOrAddNodeID = [this, &VertToNodeIndexMap](int VertexID)
        {
            if (!VertToNodeIndexMap.Contains(VertexID))
            {
                VertToNodeIndexMap.Add(
                    VertexID,
                    Nodes.Emplace(ResultMesh->GetVertex(VertexID))
                );
            }
            return VertToNodeIndexMap[VertexID];
        };

        int NodeAID = FindOrAddNodeID(Edge.Vert.A);
        int NodeBID = FindOrAddNodeID(Edge.Vert.B);
        
        FNode& NodeA = Nodes[NodeAID];
        FNode& NodeB = Nodes[NodeBID];
        
        // Node size is the distance required to ensure no link anchor (cap) overlap
        auto UpdateNodeSize = [this](FNode& Node, const FNode& NewLinkedNode)
        {
            for (auto& Anchor : Node.Anchors)
            {
                FNode& LinkedNode = Nodes[Anchor.Key];
                FVector3d EdgeA = (LinkedNode.SourceVertex - Node.SourceVertex).GetSafeNormal();
                FVector3d EdgeB = (NewLinkedNode.SourceVertex - Node.SourceVertex).GetSafeNormal();

                float Angle = FMath::Acos(FVector3d::DotProduct(EdgeA, EdgeB));

                // A small offset is added to split link caps
                // This ensure cap faces can be removed without flipping triangles
                Node.Size = FMath::Max(Node.Size, WireMeshOptions.LinkThickness / FMath::Tan(Angle / 2.0f) + FLT_EPSILON);
            }
        };

        UpdateNodeSize(NodeA, NodeB);
        UpdateNodeSize(NodeB, NodeA);
       
        Links.Add({NodeAID, NodeBID});

        NodeA.Anchors.Add(NodeBID);
        NodeB.Anchors.Add(NodeAID);
    }
}

void FWireMeshOp_Prototype::GenerateNodeVertices(int32 NodeID)
{
    FNode& Node = Nodes[NodeID];
    
    Node.Indices.Reserve(Node.Anchors.Num() * (WireMeshOptions.LinkSteps + 1));
    
    for(auto& [LinkedNodeID, AnchorIndices] : Node.Anchors)
    {
        FNode& LinkedNode = Nodes[LinkedNodeID];

        FVector3d ForwardAxis = (LinkedNode.SourceVertex - Node.SourceVertex).GetSafeNormal();
        FVector3d RightAxis, UpAxis;

        ForwardAxis.FindBestAxisVectors(RightAxis, UpAxis);

        // Generate anchor points
        GenerateCircleSegments<double>(
            WireMeshOptions.LinkSteps,
            WireMeshOptions.LinkThickness,
            FVector3d(0, 0, 0),
            RightAxis,
            UpAxis,
            FTransformSRT3d(Node.SourceVertex + ForwardAxis * Node.Size),
            [&](const FVector3d& A, const FVector3d& B)
            {
                bool bFound = false;
                for(int32 Index : Node.Indices)
                {
                    if(ResultMesh->GetVertex(Index).Equals(A))
                    {
                        bFound = true;
                        Node.Anchors[LinkedNodeID].Add(Index);
                        break;
                    }
                }

                if(!bFound)
                {
                    int32 Index = ResultMesh->AppendVertex(A);
                    Node.Indices.Add(Index);
                    Node.Anchors[LinkedNodeID].Add(Index);
                }
            }
        );

        // Used to round up the convex hull on opposite side of each cylinder cap
        // Size offset ensure it is removed from the hull if it overlapped another cylinder cap
        int32 OppositeIndex = ResultMesh->AppendVertex(Node.SourceVertex - ForwardAxis * (Node.Size - FLT_EPSILON));
        Node.Indices.Add(OppositeIndex);
    }
}

void FWireMeshOp_Prototype::BuildNodeTriangles(int32 NodeID, const FUVGrid& UVGrid)
{
    FNode& Node = Nodes[NodeID];
    FDynamicMeshUVOverlay* UVOverlay = ResultMesh->Attributes()->GetUVLayer(0);

    struct FUVIndices
    {
        int32 Index = FDynamicMesh3::InvalidID;
        int32 SeamIndex = FDynamicMesh3::InvalidID;
    };
    TMap<int32, FUVIndices> UVMap;
    
    FConvexHull3d HullCompute;
    bool bOk = HullCompute.Solve(Node.Indices.Num(), [&](const int32 Index)
    {
        return ResultMesh->GetVertex(Node.Indices[Index]);
    });

    if(!bOk)
        return;
    
    for(FIndex3i Triangle : HullCompute.GetTriangles())
    {
        // Triangle
        int32 IndexA = Node.Indices[Triangle.A];
        int32 IndexB = Node.Indices[Triangle.B];
        int32 IndexC = Node.Indices[Triangle.C];

        bool bIsAnchorFace = false;
        for(auto& [LinkedNodeID, AnchorIndices] : Node.Anchors)
        {
            if(AnchorIndices.Contains(IndexA) && AnchorIndices.Contains(IndexB) && AnchorIndices.Contains(IndexC))
            {
                bIsAnchorFace = true;
                break;
            }
        }

        if(bIsAnchorFace)
            continue;

        int32 TriIndex = ResultMesh->AppendTriangle(IndexA, IndexB, IndexC, NodeID);

        // Color
        ResultMesh->Attributes()->PrimaryColors()->SetTriangle(TriIndex, NodeVertexColorIndices);

        // Materials
        ResultMesh->Attributes()->GetMaterialID()->SetValue(TriIndex, 0);

        // UV
        auto CalcSphereProjUV = [Center = Node.SourceVertex](const FVector3d& P) -> FVector2f
        {
            FVector3d Dir = (Center - P).GetSafeNormal();

            float U = 0.5 + (FMath::Atan2(Dir.Y, Dir.X) / (2.0 * PI));
            float V = 0.5 + (FMath::Asin(Dir.Z) / PI);

            return FVector2f(U, V);
        };
        
        FVector2f UVA = CalcSphereProjUV(ResultMesh->GetVertex(IndexA));
        FVector2f UVB = CalcSphereProjUV(ResultMesh->GetVertex(IndexB));
        FVector2f UVC = CalcSphereProjUV(ResultMesh->GetVertex(IndexC));
        
        float UMin = FMath::Min(UVA.X, UVB.X, UVC.X);
        float UMax = FMath::Max(UVA.X, UVB.X, UVC.X);
            
        float LinearSpan = UMax - UMin;
        float WrappedSpan = (UMin + 1.0f) - UMax;

        float UAverage = (UVA.X + UVB.X + UVC.X) / 3.0f;

        FUVRect CellUV = UVGrid.GetCellUV(NodeID, true);
        FVector2f UVSeamScaleCorrection(1.0f / 1.5f, 1.0f);
        
        auto FindOrAddUV = [&](int32 Index, FVector2f UV) -> int32
        {
            FUVIndices& UVIndices = UVMap.FindOrAdd(Index, {FDynamicMesh3::InvalidID, FDynamicMesh3::InvalidID});
            
            // Crossing edge UV Index
            if(LinearSpan > WrappedSpan && UV.X < UAverage)
            {
                if(UVIndices.SeamIndex == FDynamicMesh3::InvalidID)
                {
                    FVector2f SeamUV = FVector2f(UV.X + 1.0f, UV.Y) * CellUV.GetSize() * UVSeamScaleCorrection + CellUV.GetPos();
                    UVIndices.SeamIndex = UVOverlay->AppendElement(SeamUV);
                }
                return UVIndices.SeamIndex;
            }

            // Default UV Index
            if(UVIndices.Index == FDynamicMesh3::InvalidID)
            {
                FVector2f DefaultUV = FVector2f(UV.X, UV.Y) * CellUV.GetSize() * UVSeamScaleCorrection + CellUV.GetPos();
                UVIndices.Index = UVOverlay->AppendElement(DefaultUV);
            }
            
            return UVIndices.Index;
        };

        int32 UVAIndex = FindOrAddUV(IndexA, UVA);
        int32 UVBIndex = FindOrAddUV(IndexB, UVB);
        int32 UVCIndex = FindOrAddUV(IndexC, UVC);
    
        UVOverlay->SetTriangle(TriIndex, FIndex3i(UVAIndex, UVBIndex, UVCIndex));
    }
}

void FWireMeshOp_Prototype::BuildLinkTriangles(int32 LinkID, const FUVGrid& UVGrid)
{
    FDynamicMeshUVOverlay* UVOverlay = ResultMesh->Attributes()->GetUVLayer(0);
    
    TArray<int32>& AnchorA = Nodes[Links[LinkID].Key].Anchors[Links[LinkID].Value];
    TArray<int32>& AnchorB = Nodes[Links[LinkID].Value].Anchors[Links[LinkID].Key];

    int Count = AnchorA.Num();
        
    if(AnchorA.Num() != AnchorB.Num() || Count < 3)
        return; // error
    
    FUVRect TriangleUV = UVGrid.GetCellUV(LinkID);
    TriangleUV.W /= static_cast<float>(WireMeshOptions.LinkSteps);
    
    int32 UV00, UV01;
    int32 UV10 = UVOverlay->AppendElement(FVector2f(TriangleUV.U, TriangleUV.V));
    int32 UV11 = UVOverlay->AppendElement(FVector2f(TriangleUV.U, TriangleUV.V + TriangleUV.H));

    for(int i = 0; i < Count; i++)
    {
        int TriA = ResultMesh->AppendTriangle(
            FIndex3i(
                AnchorA[i],
                AnchorA[(i + 1) % WireMeshOptions.LinkSteps],
                AnchorB[Count - 1 - i]
            ),
            Nodes.Num() + LinkID
        );
            
        int TriB = ResultMesh->AppendTriangle(
            FIndex3i(
                AnchorA[i],
                AnchorB[Count - 1 - i],
                AnchorB[(Count - i) % WireMeshOptions.LinkSteps]
            ),
            Nodes.Num() + LinkID
        );

        // Color
        ResultMesh->Attributes()->PrimaryColors()->SetTriangle(TriA, LinkVertexColorIndices);
        ResultMesh->Attributes()->PrimaryColors()->SetTriangle(TriB, LinkVertexColorIndices);

        // Materials
        ResultMesh->Attributes()->GetMaterialID()->SetValue(TriA, WireMeshOptions.bSplitMaterials ? 1 : 0);
        ResultMesh->Attributes()->GetMaterialID()->SetValue(TriB, WireMeshOptions.bSplitMaterials ? 1 : 0);

        TriangleUV.U += TriangleUV.W;
            
        UV00 = UV10;
        UV01 = UV11;
        UV10 = UVOverlay->AppendElement(FVector2f(TriangleUV.U, TriangleUV.V));
        UV11 = UVOverlay->AppendElement(FVector2f(TriangleUV.U, TriangleUV.V + TriangleUV.H));
            
        UVOverlay->SetTriangle(TriA, FIndex3i(UV00, UV10, UV11));
        UVOverlay->SetTriangle(TriB, FIndex3i(UV00, UV01, UV11));
    }
}
