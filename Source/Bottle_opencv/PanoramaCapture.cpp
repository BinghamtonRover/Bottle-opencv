// Fill out your copyright notice in the Description page of Project Settings.
#include "PanoramaCapture.h"
#include "Components/StaticMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformFilemanager.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "RenderingThread.h"

APanoramaCapture::APanoramaCapture()
{
    PrimaryActorTick.bCanEverTick = false;

    // Create a Root Component
    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;

    // Setup the Capture Component
    SceneCaptureComponent = CreateDefaultSubobject<USceneCaptureComponentCube>(TEXT("SceneCaptureComponent"));
    SceneCaptureComponent->SetupAttachment(RootComponent);
}

void APanoramaCapture::BeginPlay()
{
    Super::BeginPlay();
    InitializeCaptureComponents();

    // 1. Setup Input for the 'T' key
    APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
    if (PC)
    {
        EnableInput(PC);
        if (InputComponent)
        {
            InputComponent->BindKey(EKeys::T, IE_Pressed, this, &APanoramaCapture::CapturePanorama);
            UE_LOG(LogTemp, Log, TEXT("Panorama Capture Ready: Press 'T' to capture."));
        }
    }

    // 2. Random Color Logic (If this actor has a mesh)
    TArray<UStaticMeshComponent*> MeshComps;
    GetComponents<UStaticMeshComponent>(MeshComps);
    if (MeshComps.Num() > 0 && MeshComps[0]->GetMaterial(0))
    {
        UMaterialInstanceDynamic* DynMat = UMaterialInstanceDynamic::Create(MeshComps[0]->GetMaterial(0), this);
        if (DynMat)
        {
            FLinearColor RandomColor = UKismetMathLibrary::RandomColor();
            DynMat->SetVectorParameterValue("BaseColor", RandomColor);
            MeshComps[0]->SetMaterial(0, DynMat);
        }
    }
}

void APanoramaCapture::InitializeCaptureComponents()
{
    RenderTargetCube = NewObject<UTextureRenderTargetCube>(this);
    RenderTargetCube->InitAutoFormat(CubeMapResolution);
    RenderTargetCube->UpdateResourceImmediate(true);

    if (SceneCaptureComponent)
    {
        SceneCaptureComponent->TextureTarget = RenderTargetCube;
        SceneCaptureComponent->bCaptureEveryFrame = false;
        SceneCaptureComponent->bCaptureOnMovement = false;
    }
}

void APanoramaCapture::CapturePanorama()
{
    if (!SceneCaptureComponent || !RenderTargetCube) return;
    
    if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Cyan, TEXT("Capturing 360 Panorama..."));
    
    SceneCaptureComponent->CaptureScene();
    FlushRenderingCommands();
    SaveEquirectangularImage();
}

void APanoramaCapture::SaveEquirectangularImage()
{
    if (!RenderTargetCube) return;

    FString FileName = FString::Printf(TEXT("%s_%s.png"), *FileNamePrefix, *FDateTime::Now().ToString());
    FString SaveDirectory = FPaths::ProjectSavedDir() + TEXT("Panoramas/");
    FString FullPath = SaveDirectory + FileName;

    IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!PlatformFile.DirectoryExists(*SaveDirectory))
    {
        PlatformFile.CreateDirectory(*SaveDirectory);
    }

    TArray<FColor> EquirectangularPixels;
    if (ConvertCubemapToEquirectangular(EquirectangularPixels))
    {
        IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
        TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);

        if (ImageWrapper.IsValid() && ImageWrapper->SetRaw(EquirectangularPixels.GetData(), EquirectangularPixels.Num() * sizeof(FColor), OutputWidth, OutputHeight, ERGBFormat::BGRA, 8))
        {
            const TArray64<uint8>& CompressedData = ImageWrapper->GetCompressed(100);
            if (FFileHelper::SaveArrayToFile(CompressedData, *FullPath))
            {
                if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Green, FString::Printf(TEXT("Saved to: %s"), *FullPath));
            }
        }
    }
}

bool APanoramaCapture::ConvertCubemapToEquirectangular(TArray<FColor>& OutPixels)
{
    if (!RenderTargetCube) return false;
    
    TArray<TArray<FColor>> CubeFaces;
    CubeFaces.SetNum(6);
    FRenderTarget* RenderTarget = RenderTargetCube->GameThread_GetRenderTargetResource();
    if (!RenderTarget) return false;

    for (int32 Face = 0; Face < 6; Face++)
    {
        FReadSurfaceDataFlags ReadFlags;
        ReadFlags.SetLinearToGamma(false);
        RenderTarget->ReadPixels(CubeFaces[Face], ReadFlags, FIntRect(0, 0, CubeMapResolution, CubeMapResolution), (ECubeFace)Face);
    }

    OutputHeight = OutputWidth / 2;
    OutPixels.SetNumUninitialized(OutputWidth * OutputHeight);

    ParallelFor(OutputHeight, [&](int32 y)
    {
        for (int32 x = 0; x < OutputWidth; x++)
        {
            float u = (float)x / OutputWidth;
            float v = (float)y / OutputHeight;
            float Theta = u * 2.0f * PI;
            float phi = v * PI;
            FVector Dir(FMath::Sin(phi) * FMath::Cos(Theta), FMath::Sin(phi) * FMath::Sin(Theta), FMath::Cos(phi));
            OutPixels[y * OutputWidth + x] = SampleCubemap(CubeFaces, Dir);
        }
    });
    return true;
}

FColor APanoramaCapture::SampleCubemap(const TArray<TArray<FColor>>& CubeFaces, const FVector& Direction)
{
    int32 FaceIndex = 0;
    FVector2D UV;
    float AbsX = FMath::Abs(Direction.X), AbsY = FMath::Abs(Direction.Y), AbsZ = FMath::Abs(Direction.Z);

    if (AbsX >= AbsY && AbsX >= AbsZ)
    {
        if (Direction.X > 0) { FaceIndex = 0; UV = FVector2D(-Direction.Y / AbsX, -Direction.Z / AbsX); }
        else { FaceIndex = 1; UV = FVector2D(Direction.Y / AbsX, -Direction.Z / AbsX); }
    }
    else if (AbsY >= AbsZ)
    {
        if (Direction.Y > 0) { FaceIndex = 2; UV = FVector2D(Direction.X / AbsY, -Direction.Z / AbsY); }
        else { FaceIndex = 3; UV = FVector2D(-Direction.X / AbsY, -Direction.Z / AbsY); }
    }
    else
    {
        if (Direction.Z > 0) { FaceIndex = 4; UV = FVector2D(Direction.X / AbsZ, Direction.Y / AbsZ); }
        else { FaceIndex = 5; UV = FVector2D(Direction.X / AbsZ, -Direction.Y / AbsZ); }
    }

    UV = (UV + 1.0f) * 0.5f;
    int32 PixelX = FMath::Clamp(FMath::FloorToInt(UV.X * CubeMapResolution), 0, CubeMapResolution - 1);
    int32 PixelY = FMath::Clamp(FMath::FloorToInt(UV.Y * CubeMapResolution), 0, CubeMapResolution - 1);
    return CubeFaces[FaceIndex][PixelY * CubeMapResolution + PixelX];
}
