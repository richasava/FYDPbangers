#include "AlivePlayerController.h"

#include "AliveGameHubWidget.h"
#include "BallPlayerPawn.h"
#include "ImuVisualizerActor.h"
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

void AAlivePlayerController::FlushPressedKeys()
{
	Super::FlushPressedKeys();
	if (GetWorld())
	{
		for (TActorIterator<AImuVisualizerActor> It(GetWorld()); It; ++It)
		{
			It->ResetControls();
		}
	}
}

void AAlivePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	FInputActionBinding& MenuBinding = InputComponent->BindAction(
		TEXT("ReturnToHub"), IE_Pressed, this, &AAlivePlayerController::ShowGameHub);
	MenuBinding.bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AAlivePlayerController::ToggleHelp);
}

void AAlivePlayerController::ToggleHelp()
{
	if (GameHub) GameHub->ToggleHelp();
}

void AAlivePlayerController::StartBalanceGame()
{
	SetDraftPreview(0);
	SetBalanceSceneActive(true);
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
	// Keep arrow keys out of Slate navigation during play.
	UWidgetBlueprintLibrary::SetInputMode_GameOnly(this);
}

void AAlivePlayerController::ShowGameHub()
{
	FlushPressedKeys();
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
		// Keep the pawn and camera active for non-basin 3D scenes; hide only
		// the physics ball itself.
		It->SetActorHiddenInGame(false);
		if (!bActive && It->BallMesh) It->BallMesh->SetSimulatePhysics(false);
		It->SetActorEnableCollision(bActive);
		It->SetActorTickEnabled(bActive);
		if (It->BallMesh)
		{
			It->BallMesh->SetVisibility(bActive, true);
			It->BallMesh->SetHiddenInGame(!bActive, true);
			if (bActive) It->BallMesh->SetSimulatePhysics(true);
		}
		if (bActive)
		{
			It->ResetBall();
		}
	}
}

void AAlivePlayerController::UpdateDraftPreview(
	int32 GameId, int32 Stage, float Roll, float Pitch, float Yaw, float ToolPhase)
{
	if (GameId == 1 && ActivePreviewActors.Num() > 2)
	{
		// Compass needle follows relative yaw input.
		ActivePreviewActors[2]->SetActorRotation(FRotator(0.f, Yaw, 0.f));
	}
	else if (GameId == 2 && ActivePreviewActors.Num() > 5)
	{
		const FVector Origin = ActivePreviewActors[0]->GetActorLocation();
		const FVector Across = ActivePreviewActors[0]->GetActorRightVector();
		const FVector Along = ActivePreviewActors[0]->GetActorForwardVector();
		const FVector Target = Origin + Across * (50.f * FMath::Sin(ToolPhase))
			+ Along * (40.f * FMath::Cos(ToolPhase * 0.77f)) + FVector::UpVector * 77.f;
		ActivePreviewActors[4]->SetActorLocation(Target);
		const FVector Tool = Origin + Across * (10.f * FMath::Clamp(Roll, -10.f, 10.f))
			+ Along * (10.f * FMath::Clamp(Pitch, -10.f, 10.f)) + FVector::UpVector * 145.f;
		ActivePreviewActors.Last()->SetActorLocationAndRotation(Tool, FRotator(Pitch, Yaw, Roll + 70.f));
	}
	else if (GameId == 3 && ActivePreviewActors.Num() >= 5)
	{
		const int32 Highlight = 1 + Stage;
		for (int32 Index = 1; Index < 5; ++Index)
		{
			ActivePreviewActors[Index]->GetStaticMeshComponent()->SetWorldScale3D(
				FVector(Index == Highlight ? 1.2f : 0.95f, Index == Highlight ? 1.2f : 0.95f, 0.18f));
		}
	}
	else if (GameId == 4 && ActivePreviewActors.Num() >= 6)
	{
		ActivePreviewActors[2]->SetActorRotation(FRotator(0.f, Yaw, 0.f));
		ActivePreviewActors[3]->SetActorHiddenInGame(Stage >= 3);
	}
}

void AAlivePlayerController::SetDraftPreview(int32 GameId)
{
	for (AStaticMeshActor* Actor : ActivePreviewActors)
	{
		if (Actor)
		{
			Actor->Destroy();
		}
	}
	ActivePreviewActors.Reset();
	if (GameId <= 0 || GameId > 4 || !GetWorld())
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Forward = ViewRotation.Vector().GetSafeNormal2D();
	const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
	const FVector Up = FVector::UpVector;
	const FVector Anchor = ViewLocation + ViewRotation.Vector() * 920.f - Right * 125.f;

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	SpawnPreviewMesh(Cube, Anchor - Up * 36.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
		FVector(3.9f, 3.2f, 0.12f), FLinearColor(0.025f, 0.06f, 0.1f, 1.f));

	switch (GameId)
	{
	case 1: // Heading Gates: compass and a lit target gate.
		SpawnPreviewMesh(Cylinder, Anchor, FRotator::ZeroRotator,
			FVector(2.5f, 2.5f, 0.08f), FLinearColor(0.05f, 0.12f, 0.3f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Up * 35.f, FRotator(0.f, 25.f, 0.f),
			FVector(0.1f, 1.8f, 0.05f), FLinearColor(0.95f, 0.2f, 0.15f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Forward * 130.f - Right * 120.f + Up * 100.f,
			FRotator::ZeroRotator, FVector(0.12f, 0.12f, 1.5f), FLinearColor(0.1f, 0.6f, 1.f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Forward * 130.f + Right * 120.f + Up * 100.f,
			FRotator::ZeroRotator, FVector(0.12f, 0.12f, 1.5f), FLinearColor(0.1f, 0.6f, 1.f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Forward * 130.f + Up * 175.f,
			FRotator(0.f, ViewRotation.Yaw, 0.f), FVector(0.12f, 2.52f, 0.12f), FLinearColor(0.1f, 0.8f, 1.f, 1.f));
		break;
	case 2: // Precision Surgeon: operating tray, safe corridor, and Fab scalpel.
		SpawnPreviewMesh(Cube, Anchor + Up * 10.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
			FVector(3.6f, 3.1f, 0.18f), FLinearColor(0.05f, 0.22f, 0.24f, 1.f));
		SpawnPreviewMesh(Cube, Anchor - Right * 130.f + Up * 22.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
			FVector(2.f, 0.08f, 0.08f), FLinearColor(0.9f, 0.15f, 0.12f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Right * 130.f + Up * 22.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
			FVector(2.f, 0.08f, 0.08f), FLinearColor(0.9f, 0.15f, 0.12f, 1.f));
		SpawnPreviewMesh(Sphere, Anchor + Up * 55.f, FRotator::ZeroRotator,
			FVector(0.35f), FLinearColor(0.1f, 0.95f, 0.55f, 1.f));
		if (UStaticMesh* Scalpel = LoadObject<UStaticMesh>(nullptr,
			TEXT("/Game/ALIVE/Props/Scalpel/SM_Scalpel.SM_Scalpel")))
		{
			const float MaxExtent = FMath::Max(Scalpel->GetBounds().BoxExtent.GetMax(), 1.f);
			const float UniformScale = 90.f / MaxExtent;
			SpawnPreviewMesh(Scalpel, Anchor - Right * 70.f + Up * 145.f,
				FRotator(10.f, 20.f, 70.f), FVector(UniformScale), FLinearColor::White, true);
		}
		else
		{
			SpawnPreviewMesh(Cube, Anchor + Up * 125.f, FRotator::ZeroRotator,
				FVector(0.12f, 1.6f, 0.08f), FLinearColor::White);
		}
		break;
	case 3: // Tilt Rhythm: four directional pads.
		SpawnPreviewMesh(Cube, Anchor - Right * 170.f, FRotator::ZeroRotator,
			FVector(0.95f, 0.95f, 0.18f), FLinearColor(0.1f, 0.55f, 1.f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Right * 170.f, FRotator::ZeroRotator,
			FVector(0.95f, 0.95f, 0.18f), FLinearColor(0.95f, 0.25f, 0.55f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Forward * 170.f, FRotator::ZeroRotator,
			FVector(0.95f, 0.95f, 0.18f), FLinearColor(0.75f, 0.25f, 0.95f, 1.f));
		SpawnPreviewMesh(Cube, Anchor - Forward * 170.f, FRotator::ZeroRotator,
			FVector(0.95f, 0.95f, 0.18f), FLinearColor(0.1f, 0.9f, 0.65f, 1.f));
		break;
	default: // Bomb Defusal: body, dial, and three wires.
		SpawnPreviewMesh(Cylinder, Anchor + Up * 50.f, FRotator::ZeroRotator,
			FVector(2.8f, 2.8f, 1.45f), FLinearColor(0.12f, 0.13f, 0.16f, 1.f));
		SpawnPreviewMesh(Cylinder, Anchor + Up * 130.f, FRotator::ZeroRotator,
			FVector(0.65f, 0.34f, 0.12f), FLinearColor(0.95f, 0.25f, 0.12f, 1.f));
		SpawnPreviewMesh(Cube, Anchor - Right * 90.f + Up * 130.f, FRotator(0.f, 20.f, 0.f),
			FVector(0.05f, 1.2f, 0.04f), FLinearColor(0.05f, 0.4f, 1.f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Up * 140.f, FRotator(0.f, -10.f, 0.f),
			FVector(0.05f, 1.2f, 0.04f), FLinearColor(0.95f, 0.15f, 0.1f, 1.f));
		SpawnPreviewMesh(Cube, Anchor + Right * 90.f + Up * 130.f, FRotator(0.f, 35.f, 0.f),
			FVector(0.05f, 1.2f, 0.04f), FLinearColor(0.1f, 0.9f, 0.3f, 1.f));
		break;
	}
}

AStaticMeshActor* AAlivePlayerController::SpawnPreviewMesh(UStaticMesh* Mesh, const FVector& Location,
	const FRotator& Rotation, const FVector& Scale, const FLinearColor& Color, bool bPreserveMaterial)
{
	if (!Mesh || !GetWorld())
	{
		return nullptr;
	}

	AStaticMeshActor* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Location, Rotation);
	if (!Actor)
	{
		return nullptr;
	}

	UStaticMeshComponent* MeshComponent = Actor->GetStaticMeshComponent();
	Actor->SetActorEnableCollision(false);
	MeshComponent->SetCollisionProfileName(TEXT("NoCollision"));
	MeshComponent->SetMobility(EComponentMobility::Movable);
	MeshComponent->SetStaticMesh(Mesh);
	MeshComponent->SetWorldScale3D(Scale);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->SetCastShadow(true);

	if (!bPreserveMaterial)
	{
		if (UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(
			nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, Actor);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetVectorParameterValue(TEXT("BaseColor"), Color);
			Material->SetScalarParameterValue(TEXT("Metallic"), 0.35f);
			Material->SetScalarParameterValue(TEXT("Roughness"), 0.3f);
			MeshComponent->SetMaterial(0, Material);
		}
	}

	ActivePreviewActors.Add(Actor);
	return Actor;
}