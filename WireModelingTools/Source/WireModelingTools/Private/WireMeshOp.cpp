// Copyright (c) 2025 Defoulny Nelson
// SPDX-License-Identifier: MIT

#include "WireMeshOp.h"
#include "DynamicMeshEditor.h"
#include "PreviewMesh.h"
#include "WireModelingToolsLog.h"
#include "CompGeom/ConvexHull3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/MeshTangents.h"
#include "Generators/LineSegmentGenerators.h"
#include "Generators/MeshShapeGenerator.h"
#include "ParameterizationOps/ParameterizeMeshOp.h"

#define LOCTEXT_NAMESPACE "WireMeshOp"

#define WIRE_MESH_DEBUG_MODE 0

#define WIRE_MESH_NO_NODE_ROUNDUP 0
#define WIRE_MESH_NO_LINK 0
#define WIRE_MESH_KEEP_ANCHOR_FACES (WIRE_MESH_NO_LINK && 0)

#if WIRE_MESH_DEBUG_MODE
constexpr bool bForceSingleThread = true;
#else
constexpr bool bForceSingleThread = false;
#endif

constexpr double GeometryOffset = 1e-6;

using namespace UE::Geometry;

FWireMeshOp::FWireMeshOp(const FDynamicMesh3* Mesh, const FOptions& Options)
    : Options(Options)
{
    ResultMesh->Copy(*Mesh);
}

void FWireMeshOp::SetTransform(const FTransformSRT3d& XForm)
{
	ResultTransform = XForm;
}

void FWireMeshOp::CalculateResult(FProgressCancel* Progress)
{
    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

    if (!Options.bIncludeBoundaryEdges && !Options.bIncludeRegularEdges && !Options.bIncludePolygroupBoundaryEdges)
    {
        UE_LOG(LogWireMeshTool, Display, TEXT("Abort wire mesh op, no wire source provided."));
        ResultInfo.SetFailed(LOCTEXT("WireMeshOp_NoWireSource", "Please select at least one valid wire source."));
        return;
    }

    UE_LOG(LogWireMeshTool, Verbose, TEXT("Begin wire mesh op."));

    Nodes.Empty();
    Links.Empty();
    
    // Initialize required data from mesh
    {
        TMap<int32, int32> VertexToNodeIDs;
        TMap<int32, TSet<int32>> NodeToMergedVertexIDs;
        for(int32 EdgeID : ResultMesh->EdgeIndicesItr())
        {
            if (ResultMesh->IsBoundaryEdge(EdgeID) && !Options.bIncludeBoundaryEdges)
                continue;
            
            if(ResultMesh->IsGroupBoundaryEdge(EdgeID) && !Options.bIncludePolygroupBoundaryEdges)
                continue;

            if (!ResultMesh->IsBoundaryEdge(EdgeID) && !ResultMesh->IsGroupBoundaryEdge(EdgeID) && !Options.bIncludeRegularEdges)
                continue;
            
            FDynamicMesh3::FEdge Edge = ResultMesh->GetEdge(EdgeID);

            auto ShouldMergeVertices = [&](FVector3d VertexA, FVector3d VertexB)
            {
                return FVector3d::Distance(VertexA, VertexB) < Options.LinkThickness;
            };
        
            auto FindOrAddNodeID = [&](int32 VertexID) -> int32
            {
                if (VertexToNodeIDs.Contains(VertexID))
                {
                    return VertexToNodeIDs[VertexID];
                }
                
                for (auto [ProcessedVertexID, ProcessedNodeID] : VertexToNodeIDs)
                {
                    if (ShouldMergeVertices(ResultMesh->GetVertex(VertexID), ResultMesh->GetVertex(ProcessedVertexID)))
                    {
                        NodeToMergedVertexIDs.FindOrAdd(ProcessedNodeID, { ProcessedVertexID }).Add(VertexID);
                        return VertexToNodeIDs.Add(VertexID, ProcessedNodeID);
                    }
                }
                
                return VertexToNodeIDs.Add(VertexID, Nodes.Emplace(ResultMesh->GetVertex(VertexID)));
            };

            int32 NodeAID = FindOrAddNodeID(Edge.Vert.A);
            int32 NodeBID = FindOrAddNodeID(Edge.Vert.B);
            
            if (NodeAID == NodeBID)
            {
                continue;
            }

            TPair<int32, int32> Link(NodeAID, NodeBID);
            if (NodeAID > NodeBID)
            {
                Swap(Link.Key, Link.Value);
            }
            Links.AddUnique(Link);

            Nodes[NodeAID].Anchors.Add(NodeBID);
            Nodes[NodeBID].Anchors.Add(NodeAID);
        }

        // Merge
        for (auto [NodeID, VertexIDs] : NodeToMergedVertexIDs)
        {
            UE_LOG(LogWireMeshTool, Verbose, TEXT("Merging %d vertices into node %d"), VertexIDs.Num(), NodeID);
            
            FVector3d MergedVertex = FVector3d::ZeroVector;
            for (int32 VertexID : VertexIDs)
            {
                MergedVertex += ResultMesh->GetVertex(VertexID);
            }
            
            Nodes[NodeID].SourceVertex = MergedVertex / VertexIDs.Num();
        }
    }

    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

    if (Nodes.Num() == 0)
    {
        ResultInfo.SetFailed(LOCTEXT("WireMeshOp_NoWireFound", "No valid wire in selected sources."));
        UE_LOG(LogWireMeshTool, Display, TEXT("Abort wire mesh op, no wire detected for given sources."));
        return;
    }
    
    UE_LOG(LogWireMeshTool, Verbose, TEXT("Start processing %d nodes and %d links."), Nodes.Num(), Links.Num());
    
    // Build nodes in parallel
    bool bBuildOk = BuildNodes();
    
    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }
    
    UE_LOG(LogWireMeshTool, Verbose, TEXT("Initializing output mesh."));
    
    // Reinit result mesh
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
    ResultMesh->Attributes()->SetNumPolygroupLayers(1);
    
    FDynamicMeshNormalOverlay* NormalOverlay = ResultMesh->Attributes()->PrimaryNormals();
    FDynamicMeshNormalOverlay* TangentsOverlayX = ResultMesh->Attributes()->PrimaryTangents();
    FDynamicMeshNormalOverlay* TangentsOverlayY = ResultMesh->Attributes()->PrimaryBiTangents();
    FDynamicMeshUVOverlay* UVOverlay = ResultMesh->Attributes()->GetUVLayer(0);
    FDynamicMeshMaterialAttribute* MaterialIDs = ResultMesh->Attributes()->GetMaterialID();
    FDynamicMeshColorOverlay* ColorOverlay = ResultMesh->Attributes()->PrimaryColors();

    FIndex3i NodeVertexColorIDs = FIndex3i(
    ColorOverlay->AppendElement(ToVector4<float>(Options.NodeVertexColor)),
    ColorOverlay->AppendElement(ToVector4<float>(Options.NodeVertexColor)),
    ColorOverlay->AppendElement(ToVector4<float>(Options.NodeVertexColor))
    );

    FIndex3i LinkVertexColorIDs = FIndex3i(
    ColorOverlay->AppendElement(ToVector4<float>(Options.LinkVertexColor)),
    ColorOverlay->AppendElement(ToVector4<float>(Options.LinkVertexColor)),
    ColorOverlay->AppendElement(ToVector4<float>(Options.LinkVertexColor))
    );
    
    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

    UE_LOG(LogWireMeshTool, Verbose, TEXT("Building mesh nodes vertices."));

    FUVLayout UVLayout = FUVLayout(Nodes.Num() + Links.Num(), Options.UVPadding);
    
    // Add vertices to result mesh
    for (int NodeID = 0; NodeID < Nodes.Num(); NodeID++)
    {
        FNode& Node = Nodes[NodeID];

        for (int32 VertexID = 0; VertexID < Node.Vertices.Num(); VertexID++)
        {
            int32 MeshVertexID = ResultMesh->AppendVertex(Node.Vertices[VertexID]);

            if (MeshVertexID < 0)
            {
                ResultInfo.SetFailed(LOCTEXT("WireMeshOp_InvalidNodeVertex", "Node vertices generation failed, see log for more details."));
                UE_LOG(LogWireMeshTool, Error, TEXT("Invalid Vertex ID (%d)."), MeshVertexID);
                return;
            }
            
            Node.MeshVertexIDs.Add(MeshVertexID);
        }

        if (bBuildOk)
        {
            for (const FVector2f& NodeUV : Node.VertexUVs)
            {
                int32 MeshVertexUVID = UVOverlay->AppendElement(Options.bPackUVs ? UVLayout.GetPackedUV(NodeID, NodeUV) : NodeUV);

                if (MeshVertexUVID < 0)
                {
                    ResultInfo.SetFailed(LOCTEXT("WireMeshOp_InvalidNodeUV", "Node UVs generation failed, see log for details."));
                    UE_LOG(LogWireMeshTool, Error, TEXT("Invalid Vertex UV ID (%d)."), MeshVertexUVID);
                    return;
                }
            
                Node.MeshVertexUVIDs.Add(MeshVertexUVID);
            }
        }
    }

    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

    UE_LOG(LogWireMeshTool, Verbose, TEXT("Building mesh nodes triangles."));
    
    // Add node triangles to result mesh
    for (int NodeID = 0; NodeID < Nodes.Num(); NodeID++)
    {
        FNode& Node = Nodes[NodeID];

        for (int32 NodeTriangleID = 0; NodeTriangleID < Node.Triangles.Num(); NodeTriangleID++)
        {
            const FIndex3i& NodeTriangle = Node.Triangles[NodeTriangleID];
            
            FIndex3i MeshTriangle = { Node.MeshVertexIDs[NodeTriangle.A], Node.MeshVertexIDs[NodeTriangle.B], Node.MeshVertexIDs[NodeTriangle.C] };  
            int32 MeshTriangleID = ResultMesh->AppendTriangle(MeshTriangle.A, MeshTriangle.B, MeshTriangle.C, NodeID);

            if (MeshTriangleID < 0)
            {
                ResultInfo.SetFailed(LOCTEXT("WireMeshOp_InvalidNodeTriangle", "Node triangles generation failed, see log for details."));
                UE_LOG(LogWireMeshTool, Error, TEXT("Invalid Triangle ID (%d)."), MeshTriangleID);
                return;
            }

            if (bBuildOk)
            {
                ColorOverlay->SetTriangle(MeshTriangleID, NodeVertexColorIDs);
                MaterialIDs->SetValue(MeshTriangleID, 0);
            
                FIndex3i MeshTriangleUV = {
                    Node.MeshVertexUVIDs[Node.TriangleUVs[NodeTriangleID].A],
                    Node.MeshVertexUVIDs[Node.TriangleUVs[NodeTriangleID].B],
                    Node.MeshVertexUVIDs[Node.TriangleUVs[NodeTriangleID].C]
                };
                UVOverlay->SetTriangle(MeshTriangleID, MeshTriangleUV);
            }
        }
    }
    
    if (!bBuildOk)
    {
        ResultInfo.SetFailed(LOCTEXT("WireMeshOp_BuildFailed", "Wire mesh generation failed. See logs for more details."));
        return;
    }
    
    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

#if WIRE_MESH_NO_LINK
    ResultInfo.SetSuccess(true, Progress);
    return;
#endif
    UE_LOG(LogWireMeshTool, Verbose, TEXT("Building mesh links."));

    // Add links
    TArray<int32> UVIDs;
    UVIDs.SetNum((Options.LinkSteps + 1) * 2);

    int32 NbMissingLink = 0;
    
    for (int LinkID = 0; LinkID < Links.Num(); LinkID++)
    {
        int32 NodeAID = Links[LinkID].Key;
        int32 NodeBID = Links[LinkID].Value;
        
        FNode& NodeA = Nodes[NodeAID];
        FNode& NodeB = Nodes[NodeBID];

        if (NodeA.Anchors[NodeBID].Num() != Options.LinkSteps || NodeB.Anchors[NodeAID].Num() != Options.LinkSteps)
        {
            ResultInfo.SetFailed(LOCTEXT("WireMeshOp_InvalidAnchor", "Anchors generation failed, see log for details."));
            UE_LOG(LogWireMeshTool, Error, TEXT("Anchors size don't match : (%d or %d) != %d"),
                NodeA.Anchors[NodeBID].Num(), NodeB.Anchors[NodeAID].Num(), Options.LinkSteps
            );
            return;
        }

        auto GetAnchorMeshVertexID = [](FNode& Node, int32 AnchorID, int32 VertexID)
        {
            return Node.MeshVertexIDs[Node.Anchors[AnchorID][VertexID]];
        };

        // Add UVs to Overlay
        float LinkTriangleWidth = 1.0f / Options.LinkSteps;
        for (int i = 0; i < Options.LinkSteps + 1; i++)
        {
            float U = i * LinkTriangleWidth;

            FVector2f UV0 = Options.bPackUVs ? UVLayout.GetPackedUV(Nodes.Num() + LinkID, FVector2f(U, 0.0f)) : FVector2f(U, 0.0f);
            FVector2f UV1 = Options.bPackUVs ? UVLayout.GetPackedUV(Nodes.Num() + LinkID, FVector2f(U, 1.0f)) : FVector2f(U, 1.0f);

            UVIDs[2 * i] = UVOverlay->AppendElement(UV0);
            UVIDs[2 * i + 1] = UVOverlay->AppendElement(UV1);
        }

        for(int i = 0; i < Options.LinkSteps; i++)
        {
            int Id00 = GetAnchorMeshVertexID(NodeA, NodeBID, i);
            int Id01 = GetAnchorMeshVertexID(NodeA, NodeBID, (i + 1) % Options.LinkSteps);
            int Id10 = GetAnchorMeshVertexID(NodeB, NodeAID, (Options.LinkSteps - i) % Options.LinkSteps);
            int Id11 = GetAnchorMeshVertexID(NodeB, NodeAID, Options.LinkSteps - 1 - i);
            
            int TriangleA = ResultMesh->AppendTriangle(FIndex3i(Id00, Id01, Id11), Nodes.Num() + LinkID);
            int TriangleB = ResultMesh->AppendTriangle(FIndex3i(Id00, Id11, Id10), Nodes.Num() + LinkID);

            if (TriangleA < 0 || TriangleB < 0)
            {
                NbMissingLink++;
                UE_LOG(LogWireMeshTool, Warning, TEXT("[%03d LinkID] Invalid Triangle ID (%d)."), LinkID, TriangleA < 0 ? TriangleA : TriangleB);
                continue;
            }
            
            UVOverlay->SetTriangle(TriangleA, FIndex3i(UVIDs[2 * i], UVIDs[2 * i + 2], UVIDs[2 * i + 3]));
            UVOverlay->SetTriangle(TriangleB, FIndex3i(UVIDs[2 * i], UVIDs[2 * i + 3], UVIDs[2 * i + 1]));
 
            ColorOverlay->SetTriangle(TriangleA, LinkVertexColorIDs);
            ColorOverlay->SetTriangle(TriangleB, LinkVertexColorIDs);

            MaterialIDs->SetValue(TriangleA, Options.bSplitMaterials ? 1 : 0);
            MaterialIDs->SetValue(TriangleB, Options.bSplitMaterials ? 1 : 0);
        }
    }
    
    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }

    if (NbMissingLink > 0)
    {
        ResultInfo.AddWarning(FGeometryWarning(0, FText::Format(
            LOCTEXT("WireMeshOp_InvalidLinkTriangle", "Link triangles generation skipped {0} triangles."), NbMissingLink
        )));
    }
    
    UE_LOG(LogWireMeshTool, Verbose, TEXT("Recomputing normals and tangents."));

    FMeshNormals::InitializeOverlayToPerVertexNormals(NormalOverlay, false);

    FMeshTangentsf Tangents(ResultMesh.Get());
    Tangents.ComputeTriVertexTangents(NormalOverlay, UVOverlay, { false, true });
    Tangents.CopyToOverlays(*ResultMesh);

    if (ResultInfo.CheckAndSetCancelled(Progress))
    {
        return;
    }
    
    UE_LOG(LogWireMeshTool, Verbose, TEXT("End wire mesh op successfully."));
    ResultInfo.SetSuccess(true, Progress);
}

bool FWireMeshOp::BuildNodes()
{
    TAtomic<bool> bSuccess(true);
    
    ParallelFor(Nodes.Num(), [&](int32 NodeID)
    {
        UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Start processing."), NodeID);
        
        FNode& Node = Nodes[NodeID];
        
        // Anchor Offsets
        {
            double MaxOffset = 0.0;
            
            TArray<int32> AnchorIDs;
            Node.Anchors.GetKeys(AnchorIDs);
            Node.AnchorOffsets.Reserve(AnchorIDs.Num());
            
            for (int32 AnchorAID : AnchorIDs)
            {
                double OffsetA = Options.LinkThickness;
                for (int32 AnchorBID : AnchorIDs)
                {
                    if (AnchorAID == AnchorBID)
                    {
                        continue;
                    }
                    
                    FVector3d EdgeA = (Nodes[AnchorAID].SourceVertex - Node.SourceVertex).GetUnsafeNormal();
                    FVector3d EdgeB = (Nodes[AnchorBID].SourceVertex - Node.SourceVertex).GetUnsafeNormal();

                    double HalfAngle = 0.5 * FMath::Acos(FVector3d::DotProduct(EdgeA, EdgeB));
                    OffsetA = FMath::Max(OffsetA, Options.LinkThickness / FMath::Tan(HalfAngle));
                }
                Node.AnchorOffsets.Add(AnchorAID, OffsetA + GeometryOffset);
                MaxOffset = FMath::Max(MaxOffset, OffsetA + GeometryOffset);
            }

            if (Options.bUniformNodes)
            {
                for (int32 AnchorID : AnchorIDs)
                {
                    Node.AnchorOffsets[AnchorID] = MaxOffset;
                }
            }
            else
            {
                // Ensure all anchor points belongs to the convex hull
                AnchorIDs.Sort([&](const int32& AnchorAID, const int32& AnchorBID)
                {
                    return Node.AnchorOffsets[AnchorAID] > Node.AnchorOffsets[AnchorBID];
                });
            
                int a = 1;
                while (a < AnchorIDs.Num())
                {
                    int32 AnchorAID = AnchorIDs[a];
                    double OffsetA = Node.AnchorOffsets[AnchorAID];
                    const FVector3d DirA = (Nodes[AnchorAID].SourceVertex - Node.SourceVertex).GetUnsafeNormal();
                
                    UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[%03d Node][%03d Anchor] Offset %lf"), NodeID, AnchorAID, OffsetA);

                    for (int32 b = 0; b < a; b++)
                    {
                        int32 AnchorBID = AnchorIDs[b];
                        double OffsetB = Node.AnchorOffsets[AnchorBID];
                        const FVector3d DirB = (Nodes[AnchorBID].SourceVertex - Node.SourceVertex).GetUnsafeNormal();

                        double DotAB = DirA.Dot(DirB);
                        
                        // obtuse angle does not change the offset
                        if (DotAB < 0)
                        {
                            continue;
                        }

                        // Perp to DirB within DirA/BirB plane
                        FVector3d Perp = (DirA - DotAB * DirB / DirB.SizeSquared()).GetUnsafeNormal();
                        
                        // Closest cap point proj on DirA
                        FVector3d Proj = (DirB * OffsetB + Options.LinkThickness * Perp).ProjectOnToNormal(DirA);
                    
                        OffsetA = FMath::Max(OffsetA, Proj.Size());
                    }
                
                    if (OffsetA > Node.AnchorOffsets[AnchorAID])
                    {
                        UE_LOG(LogWireMeshTool, VeryVerbose,
                            TEXT("[%03d Node][%03d Anchor] Increase offset from %lf to %lf."),
                            NodeID, AnchorAID, Node.AnchorOffsets[AnchorAID], OffsetA
                        );
                    
                        Node.AnchorOffsets[AnchorAID] = OffsetA;
                        while (OffsetA > Node.AnchorOffsets[AnchorIDs[a - 1]])
                        {
                            Swap(AnchorIDs[a], AnchorIDs[a - 1]);
                            a--;
                        }
                    }
                
                    a++;
                }
            }
        }

        // Create Node Geometry
        TMap<int32, int32> VertexToAnchorIDs;
        {
            Node.Vertices.Reserve(Node.Anchors.Num() * (Options.LinkSteps + 1));
        
            TArray<FVector3d> AdditionalVertices;
            AdditionalVertices.Reserve(Node.Anchors.Num());

            for(auto& [LinkedNodeID, AnchorIDs] : Node.Anchors)
            {
                FNode& LinkedNode = Nodes[LinkedNodeID];
                
                FVector3d ForwardAxis = (LinkedNode.SourceVertex - Node.SourceVertex).GetUnsafeNormal();
                FVector3d RightAxis, UpAxis;
                
                ForwardAxis.FindBestAxisVectors(RightAxis, UpAxis);

                // Generate anchor points in order. Allow conserving indices.
                GenerateCircleSegments<double>(
                    Options.LinkSteps,
                    Options.LinkThickness,
                    FVector3d(0, 0, 0),
                    RightAxis,
                    UpAxis,
                    FTransformSRT3d(Node.SourceVertex + ForwardAxis * (Node.AnchorOffsets[LinkedNodeID] + GeometryOffset)),
                    [&](const FVector3d& A, const FVector3d& B)
                    {
                        int32 Index = Node.Vertices.Add(A);
                        AnchorIDs.Add(Index);
                        VertexToAnchorIDs.Add(Index, LinkedNodeID);
                    }
                );

#if WIRE_MESH_NO_NODE_ROUNDUP
                continue;
#endif
                
                // Used to round up the convex hull on opposite side of each cylinder cap
                // Size offset ensure it is removed from the hull if it overlapped another cylinder cap
                AdditionalVertices.Add(Node.SourceVertex - ForwardAxis * (Options.LinkThickness - GeometryOffset));
            }

            UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Nb Generated Vertices = %d."), NodeID, Node.Vertices.Num() + AdditionalVertices.Num());

            // Compute convex hull
            FConvexHull3d HullCompute;
            HullCompute.SimplificationSettings.DegenerateEdgeTolerance = 0;
            HullCompute.SimplificationSettings.MaxHullVertices = -1;
            HullCompute.SimplificationSettings.SkipAtHullDistanceAbsolute = -1;
            HullCompute.SimplificationSettings.SkipAtHullDistanceAsFraction = -1;
            if (!HullCompute.Solve(Node.Vertices.Num() + AdditionalVertices.Num(), [&](const int32 Index)
            {
                return Index < Node.Vertices.Num() ? Node.Vertices[Index] : AdditionalVertices[Index - Node.Vertices.Num()];
            }))
            {
                UE_LOG(LogWireMeshTool, Error, TEXT("[Node %03d] Failed to compute convex hull."), NodeID);
                bSuccess.Store(false);
                return;
            }
        
            // Create Node Triangles
            TMap<int32, int32> AdditionalIndices;
            
            int NbIndexedVertex = Node.Vertices.Num();
            
            const TArray<FIndex3i>& HullTriangles = HullCompute.GetTriangles();
            Node.Triangles.Reserve(HullTriangles.Num());

            TSet<int32> UsedVertexIDs;
            
            for (int32 HullTriID = 0; HullTriID < HullTriangles.Num(); HullTriID++)
            {
                FIndex3i Triangle = HullTriangles[HullTriID];
                
                // Add/Return additional vertices as some are not used 
                auto CheckIndex = [&](int32 Index)
                {
                    if (Index < NbIndexedVertex)
                    {
                        return Index;
                    }
                
                    if (!AdditionalIndices.Contains(Index))
                    {
                        int32 AdditionalIndex = Node.Vertices.Add(AdditionalVertices[Index - NbIndexedVertex]);
                        AdditionalIndices.Add(Index, AdditionalIndex);
                    }
                
                    return AdditionalIndices[Index];
                };

                Triangle = FIndex3i(CheckIndex(Triangle.A), CheckIndex(Triangle.B), CheckIndex(Triangle.C));

#if !WIRE_MESH_KEEP_ANCHOR_FACES
                // Filter triangles that belong to an anchor cap face
                if (VertexToAnchorIDs.Contains(Triangle.A) && VertexToAnchorIDs.Contains(Triangle.B) && VertexToAnchorIDs.Contains(Triangle.C)
                    && VertexToAnchorIDs[Triangle.A] == VertexToAnchorIDs[Triangle.B]
                    && VertexToAnchorIDs[Triangle.A] == VertexToAnchorIDs[Triangle.C])
                {
                    continue;
                }
#endif
                Node.Triangles.Add(Triangle);
                UsedVertexIDs.Append({ Triangle.A, Triangle.B, Triangle.C });
            }

            if (UsedVertexIDs.Num() != Node.Vertices.Num())
            {
                UE_LOG(LogWireMeshTool, Error, TEXT("[Node %03d] Convex Hull does not contains all anchor points %d/%d."), NodeID, UsedVertexIDs.Num(), Node.Vertices.Num());
                bSuccess.Store(false);
                return;
            }

            UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Nb Vertices = %d, Nb Triangles = %d."), NodeID, Node.Vertices.Num(), Node.Triangles.Num());
        }
        
        // UVs
        {
            Node.VertexUVs.Init(FVector2f::ZeroVector, Node.Vertices.Num());
            Node.TriangleUVs = Node.Triangles;
            
            TSet<int32> VisitedVertices;

            UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Start processing boundary."), NodeID);
            
            // Init from any anchor
            int32 BoundaryNodeID = Node.Anchors.CreateConstIterator()->Key;
            {
                const TArray<int32>& BoundaryVertexIDs = Node.Anchors[BoundaryNodeID];
            
                // Map initial border as a disk in uv range.
                for (int i = 0; i < BoundaryVertexIDs.Num(); i++)
                {
                    float Angle = TWO_PI * i / BoundaryVertexIDs.Num();
                    Node.VertexUVs[BoundaryVertexIDs[i]] = FVector2f(0.5f * FMath::Cos(Angle) + 0.5f, 0.5f * FMath::Sin(Angle) + 0.5f);
                    VisitedVertices.Add(BoundaryVertexIDs[i]);
                }
            }

            UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Start processing vertices neighbors."), NodeID);
            
            // vertices neighbors for each vertex 
            TMap<int32, TSet<int32>> VertexNeighbors;
            for (FIndex3i Tri : Node.Triangles)
            {
                int32 TriVertexIDs[3] = { Tri.A , Tri.B , Tri.C };
                for (int i = 0; i < 3; i++)
                {
                    // Compute vertex to vertex neighbors
                    if (!VertexNeighbors.Contains(TriVertexIDs[i]))
                        VertexNeighbors.Add(TriVertexIDs[i]);
                    VertexNeighbors[TriVertexIDs[i]].Add(TriVertexIDs[(i + 1) % 3]);
                }
            }

            UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] Start processing UVs."), NodeID);
            
            // Tutte embedding (uniform weights)
            TMap<int32, FVector2f> AnchorCentroidUVs;
            const float RegularEdgeWeight = 1.0f;
            const float AnchorEdgeWeight = 1.0f;

            auto SumAdjacentVertices = [&](int32 VertexID, FVector2f& UVSum, float& WeightSum)
            {
                for (int32 AdjacentVertexID : VertexNeighbors[VertexID])
                {
                    if (VisitedVertices.Contains(AdjacentVertexID))
                    {
                        UVSum += RegularEdgeWeight * Node.VertexUVs[AdjacentVertexID];
                        WeightSum += RegularEdgeWeight;
                    }
                }
            };
            
            // Place initial uvs
            while (VisitedVertices.Num() < Node.Vertices.Num())
            {
                bool bChanged = false;
                
                for (int32 VertexID = 0; VertexID < Node.Vertices.Num(); VertexID++)
                {
                    int32 AnchorID = VertexToAnchorIDs.Contains(VertexID) ? VertexToAnchorIDs[VertexID] : INDEX_NONE;
                    
                    if (AnchorID == BoundaryNodeID)
                        continue;

                    FVector2f UVSum = FVector2f::Zero();
                    float WeightSum = 0.0f;

                    SumAdjacentVertices(VertexID, UVSum, WeightSum);

                    if (WeightSum > 0.0f)
                    {
                        Node.VertexUVs[VertexID] = UVSum / WeightSum;
                        VisitedVertices.Add(VertexID);
                        bChanged = true;
                    }
                }

                if (!bChanged && VisitedVertices.Num() < Node.Vertices.Num())
                {
                    UE_LOG(LogWireMeshTool, Error, TEXT("[Node %03d] Infinite loop detected while processing UVs."), NodeID);
                    bSuccess.Store(false);
                    return;
                }
            }

            // Relax uvs
            for (int RelaxStep = 0; RelaxStep < Node.Vertices.Num() * Options.UVRelaxStepFactor; RelaxStep++)
            {
                for (auto& [LinkedNodeID, AnchorVertexIDs] : Node.Anchors)
                {
                    if (LinkedNodeID == BoundaryNodeID)
                        continue;
                        
                    FVector2f CentroidUV = FVector2f::ZeroVector;
                    for (int32 AnchorVertexID : AnchorVertexIDs)
                    {
                        CentroidUV += Node.VertexUVs[AnchorVertexID];
                    }
                    CentroidUV /= static_cast<float>(AnchorVertexIDs.Num());

                    AnchorCentroidUVs.Add(LinkedNodeID, CentroidUV);
                }

                for (int32 VertexID = 0; VertexID < Node.Vertices.Num(); VertexID++)
                {
                    int32 AnchorID = VertexToAnchorIDs.Contains(VertexID) ? VertexToAnchorIDs[VertexID] : INDEX_NONE;
                    
                    if (AnchorID == BoundaryNodeID)
                        continue;

                    FVector2f UVSum = FVector2f::Zero();
                    float WeightSum = 0.0f;

                    SumAdjacentVertices(VertexID, UVSum, WeightSum);

                    // Add virtual centroid to drag anchor vertices toward their center
                    // Reduce anchor size (uv empty space)
                    if (AnchorID != INDEX_NONE)
                    {
                        UVSum += AnchorEdgeWeight * AnchorCentroidUVs[VertexToAnchorIDs[VertexID]];
                        WeightSum += AnchorEdgeWeight;
                    }

                    Node.VertexUVs[VertexID] = UVSum / WeightSum;
                }
            }
        }
        UE_LOG(LogWireMeshTool, VeryVerbose, TEXT("[Node %03d] End processing."), NodeID);
    }, bForceSingleThread);

    return bSuccess;
}
