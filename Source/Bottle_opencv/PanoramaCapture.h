// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SceneCaptureComponentCube.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetMathLibrary.h"
#include "PanoramaCapture.generated.h" // MUST BE LAST

UCLASS()
class MYPROJECT_API APanoramaCapture : public AActor
{
    GENERATED_BODY()

public:
    APanoramaCapture();

    UPROPERTY(VisibleAnywhere, Category = "Panorama")
    UStaticMeshComponent* MeshComponent;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Panorama")
    int32 CubeMapResolution = 2048;

    UFUNCTION(BlueprintCallable, Category = "Panorama")
    void CapturePanorama();

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY()
    USceneCaptureComponentCube* SceneCaptureComponent;

    UPROPERTY()
    UTextureRenderTargetCube* RenderTargetCube;

    void InitializeCaptureComponents();
    void SaveEquirectangularImage();
    bool ConvertCubemapToEquirectangular(TArray<FColor>& OutPixels);
    FColor SampleCubemap(const TArray<TArray<FColor>>& CubeFaces, const FVector& Direction);
};
