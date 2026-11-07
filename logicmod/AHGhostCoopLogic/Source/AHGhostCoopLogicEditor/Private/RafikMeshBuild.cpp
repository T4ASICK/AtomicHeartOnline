#include "RafikMeshBuild.h"
#include "Animation/Skeleton.h"
#include "AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/Material.h"
#include "MeshUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshLODImporterData.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

namespace {
FVector Vector(const TArray<TSharedPtr<FJsonValue>>& A)
{ return FVector(A[0]->AsNumber(),A[1]->AsNumber(),A[2]->AsNumber()); }
FQuat Rotation(const TArray<TSharedPtr<FJsonValue>>& A)
{ return FQuat(A[0]->AsNumber(),A[1]->AsNumber(),A[2]->AsNumber(),A[3]->AsNumber()).GetNormalized(); }
bool Save(UObject* Asset)
{
    auto* Package=Asset->GetOutermost();
    FAssetRegistryModule::AssetCreated(Asset); Package->MarkPackageDirty();
    const FString Path=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
    return UPackage::SavePackage(Package,Asset,RF_Public|RF_Standalone,*Path,GError,nullptr,false,true,SAVE_NoError);
}
}

bool BuildRafikMesh(const FString& Source)
{
    FString Text; TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Text,*Source) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Root) || !Root) return false;
    const auto& Bones=Root->GetArrayField(TEXT("skeleton"));
    const auto& Positions=Root->GetArrayField(TEXT("positions"));
    const auto& UV=Root->GetArrayField(TEXT("uv"));
    const auto& Triangles=Root->GetArrayField(TEXT("triangles"));
    const auto& Materials=Root->GetArrayField(TEXT("triangle_materials"));
    const auto& Joints=Root->GetArrayField(TEXT("joints"));
    const auto& Weights=Root->GetArrayField(TEXT("weights"));
    const auto Attributes=Root->GetObjectField(TEXT("render_attributes"));
    const auto& Normals=Attributes->GetArrayField(TEXT("normals"));
    const auto& Tangents=Attributes->GetArrayField(TEXT("tangents"));
    const auto& Bitangents=Attributes->GetArrayField(TEXT("bitangents"));
    const auto& Channels=Attributes->GetArrayField(TEXT("uv_channels"));
    const auto& Colors=Attributes->GetArrayField(TEXT("colors"));
    if (Bones.Num()!=84 || Positions.Num()!=50480 || UV.Num()!=Positions.Num() ||
        Joints.Num()!=Positions.Num() || Weights.Num()!=Positions.Num() || Materials.Num()!=Triangles.Num() ||
        Normals.Num()!=Positions.Num() || Tangents.Num()!=Positions.Num() || Bitangents.Num()!=Positions.Num() ||
        Channels.Num()!=Positions.Num() || (Colors.Num()!=0 && Colors.Num()!=Positions.Num())) return false;
    auto* Package=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/SK_GhostRafik"));
    auto* Mesh=NewObject<USkeletalMesh>(Package,TEXT("SK_GhostRafik"),RF_Public|RF_Standalone);
    auto* SkeletonPackage=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/SKEL_GhostRafik"));
    auto* Skeleton=NewObject<USkeleton>(SkeletonPackage,TEXT("SKEL_GhostRafik"),RF_Public|RF_Standalone);
    FSkeletalMeshImportData Import;
    Import.NumTexCoords=Channels[0]->AsArray().Num(); Import.MaxMaterialIndex=1;
    if (Import.NumTexCoords<1 || Import.NumTexCoords>MAX_TEXCOORDS) return false;
    Import.bHasNormals=true; Import.bHasTangents=true; Import.bHasVertexColors=Colors.Num()!=0;
    TMap<FString,int32> Names;
    {
        FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(),Skeleton);
        for (int32 I=0;I<Bones.Num();++I)
        {
            const auto B=Bones[I]->AsObject(); const FString Name=B->GetStringField(TEXT("name"));
            const int32 Parent=B->GetIntegerField(TEXT("parent"));
            if (Parent>=I || (I==0 ? Parent!=-1 : Parent<0) || Names.Contains(Name)) return false;
            const FTransform Local(Rotation(B->GetArrayField(TEXT("local_q"))),Vector(B->GetArrayField(TEXT("local_p"))),Vector(B->GetArrayField(TEXT("local_s"))));
            Modifier.Add(FMeshBoneInfo(FName(*Name),Name,Parent),Local);
            Names.Add(Name,I);
            SkeletalMeshImportData::FBone Raw{}; Raw.Name=Name; Raw.ParentIndex=Parent; Raw.BonePos.Transform=Local;
            Import.RefBonesBinary.Add(Raw);
        }
    }
    for (int32 I=0;I<2;++I)
    {
        const FName Name=I==0 ? TEXT("Vitals") : TEXT("Body");
        Mesh->GetMaterials().Add(FSkeletalMaterial(UMaterial::GetDefaultMaterial(MD_Surface),true,false,Name,Name));
        SkeletalMeshImportData::FMaterial Raw; Raw.MaterialImportName=Name.ToString(); Import.Materials.Add(Raw);
    }
    FBox Bounds(ForceInit);
    for (int32 I=0;I<Positions.Num();++I)
    {
        const FVector P=Vector(Positions[I]->AsArray());
        if (P.ContainsNaN()) return false;
        Import.Points.Add(P); Import.PointToRawMap.Add(I); Bounds+=P;
        const auto& J=Joints[I]->AsArray(); const auto& W=Weights[I]->AsArray();
        if (J.Num()!=W.Num() || J.Num()<1 || J.Num()>8) return false;
        float Sum=0;
        for (int32 K=0;K<J.Num();++K)
        {
            const int32* Bone=Names.Find(J[K]->AsString()); const float Weight=W[K]->AsNumber();
            if (!Bone || !FMath::IsFinite(Weight) || Weight<=0) return false;
            SkeletalMeshImportData::FRawBoneInfluence Influence; Influence.VertexIndex=I; Influence.BoneIndex=*Bone; Influence.Weight=Weight;
            Import.Influences.Add(Influence); Sum+=Weight;
        }
        if (FMath::Abs(Sum-1)>.001f) return false;
    }
    for (int32 I=0;I<Triangles.Num();++I)
    {
        const auto& T=Triangles[I]->AsArray(); const int32 Material=Materials[I]->AsNumber();
        if (T.Num()!=3 || Material<0 || Material>1) return false;
        SkeletalMeshImportData::FTriangle Face{}; Face.MatIndex=Material; Face.SmoothingGroups=1;
        for (int32 K=0;K<3;++K)
        {
            const int32 Vertex=T[K]->AsNumber(); if (!Positions.IsValidIndex(Vertex)) return false;
            SkeletalMeshImportData::FVertex Wedge; Wedge.VertexIndex=Vertex; Wedge.MatIndex=Material; Wedge.Color=FColor::White;
            const auto& Sets=Channels[Vertex]->AsArray();
            for (uint32 U=0;U<Import.NumTexCoords;++U)
            {
                const auto& Tex=Sets[U]->AsArray(); Wedge.UVs[U]=FVector2D(Tex[0]->AsNumber(),Tex[1]->AsNumber());
            }
            if (Colors.Num())
            {
                const auto& C=Colors[Vertex]->AsArray();
                Wedge.Color=FColor(C[0]->AsNumber(),C[1]->AsNumber(),C[2]->AsNumber(),C[3]->AsNumber());
            }
            Face.TangentX[K]=Vector(Tangents[Vertex]->AsArray());
            Face.TangentY[K]=Vector(Bitangents[Vertex]->AsArray());
            Face.TangentZ[K]=Vector(Normals[Vertex]->AsArray());
            Face.WedgeIndex[K]=Import.Wedges.Add(Wedge);
        }
        Import.Faces.Add(Face);
    }
    Mesh->SetSkeleton(Skeleton);
    Mesh->GetImportedModel()->LODModels.Add(new FSkeletalMeshLODModel());
    auto& Info=Mesh->AddLODInfo(); Info.ReductionSettings.NumOfTrianglesPercentage=1; Info.ReductionSettings.NumOfVertPercentage=1;
    Info.BuildSettings.bRecomputeNormals=false; Info.BuildSettings.bRecomputeTangents=false;
    Mesh->SetHasVertexColors(Import.bHasVertexColors);
    Mesh->SaveLODImportedData(0,Import);
    Mesh->SetLODImportedDataVersions(0,ESkeletalMeshGeoImportVersions::LatestVersion,ESkeletalMeshSkinningImportVersions::LatestVersion);
    TArray<FVector> Points; TArray<SkeletalMeshImportData::FMeshWedge> Wedges;
    TArray<SkeletalMeshImportData::FMeshFace> Faces; TArray<SkeletalMeshImportData::FVertInfluence> Influences; TArray<int32> Map;
    Import.CopyLODImportData(Points,Wedges,Faces,Influences,Map);
    IMeshUtilities::MeshBuildOptions Options; Options.bComputeNormals=false; Options.bComputeTangents=false;
    auto& LOD=Mesh->GetImportedModel()->LODModels[0]; LOD.NumTexCoords=Import.NumTexCoords;
    auto& Utilities=FModuleManager::LoadModuleChecked<IMeshUtilities>(TEXT("MeshUtilities"));
    if (!Utilities.BuildSkeletalMesh(LOD,Mesh->GetPathName(),Mesh->GetRefSkeleton(),Influences,Wedges,Faces,Points,Map,Options)) return false;
    Mesh->SetImportedBounds(FBoxSphereBounds(Bounds)); Mesh->CalculateInvRefMatrices();
    if (!Skeleton->MergeAllBonesToBoneTree(Mesh)) return false;
    Mesh->PostEditChange();
    UE_LOG(LogTemp,Display,TEXT("Rafik self-test: %d bones, %d vertices, %d triangles, 2 runtime game material slots"),Bones.Num(),Positions.Num(),Triangles.Num());
    return Save(Skeleton) && Save(Mesh);
}
