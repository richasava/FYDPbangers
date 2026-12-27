#include "AlivePlayerController.h"

#include "AliveGameHubWidget.h"
#include "BallPlayerPawn.h"
#include "TiltPlatformActorBase.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

void AAlivePlayerController::BeginPlay()
{
	Super::BeginPlay();
	ShowGameHub();
}

void AAlivePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	FInputActionBinding& MenuBinding = InputComponent->BindAction(
		TEXT("ReturnToHub"), IE_Pressed, this, &AAlivePlayerController::ShowGameHub);
	MenuBinding.bExecuteWhenPaused = true;
}

void AAlivePlayerController::StartBalanceGame()
{
	SetDraftPreview(0);
	SetBalanceSceneActive(true);
	if (GameHub)
	{
		GameHub->SetVisibility(ESlateVisibility::Collapsed);
	}

	SetPause(false);
	bShowMouseCursor = false;
	UWidgetBlueprintLibrary::SetInputMode_GameOnly(this);
}

void AAlivePlayerController::StartNativeMiniGame(int32 GameId)
{
	SetBalanceSceneActive(false);
	SetDraftPreview(GameId);
	SetPause(false);
	bShowMouseCursor = false;
	UWidgetBlueprintLibrary::SetInputMode_GameAndUIEx(
		this, GameHub, EMouseLockMode::DoNotLock, false);
	if (GameHub)
	{
		GameHub->SetKeyboardFocus();
	}
}

void AAlivePlayerController::ShowGameHub()
{
	SetDraftPreview(0);
	SetBalanceSceneActive(false);
	if (!GameHub)
	{
		GameHub = CreateWidget<UAliveGameHubWidget>(this, UAliveGameHubWidget::StaticClass());
		if (GameHub)
		{
			GameHub->AddToViewport(100);
		}
	}

	if (GameHub)
	{
		GameHub->SetVisibility(ESlateVisibility::Visible);
		GameHub->ShowMenuAndReset();
		GameHub->SetKeyboardFocus();
	}

	bShowMouseCursor = true;
	UWidgetBlueprintLibrary::SetInputMode_UIOnlyEx(this, GameHub, EMouseLockMode::DoNotLock);
	SetPause(true);
}

void AAlivePlayerController::SetBalanceSceneActive(bool bActive)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
	{
		It->SetActorHiddenInGame(!bActive);
		It->SetActorEnableCollision(bActive);
	}

	for (TActorIterator<ABallPlayerPawn> It(World); It; ++It)
	{
		It->SetActorHiddenInGame(!bActive);
		It->SetActorEnableCollision(bActive);
		It->SetActorTickEnabled(bActive);
		if (It->BallMesh)
		{
			It->BallMesh->SetSimulatePhysics(bActive);
		}
		if (bActive)
		{
			It->ResetBall();
		}
	}
}

void AAlivePlayerController::SetDraftPreview(int32 GameId)
{
	if (ActivePreviewActor)
	{
		ActivePreviewActor->Destroy();
		ActivePreviewActor = nullptr;
	}
	if (GameId <= 0 || !GetWorld())
	{
		return;
	}

	UStaticMesh* Mesh = nullptr;
	FVector Scale(1.f);
	FRotator Rotation = FRotator::ZeroRotator;
	FLinearColor Color(0.1f, 0.6f, 0.9f, 1.f);

	switch (GameId)
	{
	case 1:
		Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		Scale = FVector(2.8f, 2.8f, 0.12f);
		Rotation = FRotator(90.f, 0.f, 0.f);
		Color = FLinearColor(0.2f, 0.4f, 0.95f, 1.f);
		break;
	case 2:
		Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/ALIVE/Props/Scalpel/SM_Scalpel.SM_Scalpel"));
		if (Mesh)
		{
			Scale = FVector(4.f);
		}
		else
		{
			Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			Scale = FVector(0.08f, 1.4f, 0.04f);
		}
		Rotation = FRotator(10.f, 20.f, 35.f);
		Color = FLinearColor(0.05f, 0.75f, 0.5f, 1.f);
		break;
	case 3:
		Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		Scale = FVector(2.4f, 2.4f, 0.12f);
		Rotation = FRotator(0.f, 0.f, 15.f);
		Color = FLinearColor(0.7f, 0.2f, 0.85f, 1.f);
		break;
	default:
		Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		Scale = FVector(1.8f, 1.8f, 0.7f);
		Color = FLinearColor(0.85f, 0.12f, 0.08f, 1.f);
		break;
	}

	ActivePreviewActor = GetWorld()->SpawnActor<AStaticMeshActor>(
		FVector(0.f, 0.f, 220.f), Rotation);
	if (!ActivePreviewActor || !Mesh)
	{
		return;
	}

	UStaticMeshComponent* MeshComponent = ActivePreviewActor->GetStaticMeshComponent();
	MeshComponent->SetStaticMesh(Mesh);
	MeshComponent->SetWorldScale3D(Scale);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, ActivePreviewActor);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
		Material->SetScalarParameterValue(TEXT("Metallic"), 0.45f);
		Material->SetScalarParameterValue(TEXT("Roughness"), 0.25f);
		MeshComponent->SetMaterial(0, Material);
	}
}