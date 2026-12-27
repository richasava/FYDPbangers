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

void AAlivePlayerController::UpdateSurgeon(const FVector2D& Aim, const FVector2D& Target, float Radius, float Yaw)
{
	if (ActivePreviewActors.Num() != 6) return;
	const AStaticMeshActor* Tray = ActivePreviewActors[1];
	AStaticMeshActor* Ball = ActivePreviewActors[4];
	AStaticMeshActor* Tool = ActivePreviewActors[5];

	// Project the game rules onto the tray. The target shrinks with the scoring radius.
	constexpr double CmPerDegree = 6.;
	const double R = Radius * CmPerDegree;
	const FVector Up = Tray->GetActorUpVector();
	const FVector Plane = Tray->GetActorLocation() + Up * (Tray->GetStaticMeshComponent()->Bounds.BoxExtent.Z + R);
	const auto Project = [Tray, Plane](const FVector2D& Angles)
	{
		return Plane + (Tray->GetActorRightVector()*Angles.X + Tray->GetActorForwardVector()*Angles.Y) * CmPerDegree;
	};
	Ball->SetActorScale3D(FVector(R / 50.));
	Ball->SetActorLocation(Project(Target));

	// At a hit, put the blade on the upper hemisphere. Pivot around the actual
	// imported vertex so pitching the handle never changes the point of contact.
	const double Height = FMath::Sqrt(FMath::Max(0., Radius*double(Radius) - (Aim-Target).SizeSquared()));
	const FVector Tip = Project(Aim) + Up * (Height * CmPerDegree);
	const FRotator Pose(40. + Aim.Y, Tray->GetActorRotation().Yaw + 62. + FMath::Clamp(Yaw, -20.f, 20.f), Aim.X);
	const FVector TipOffset = Pose.RotateVector(BladeTipLocal * Tool->GetActorScale3D());
	Tool->SetActorLocationAndRotation(Tip - TipOffset, Pose);
	if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Ball->GetStaticMeshComponent()->GetMaterial(0)))
	{
		const FLinearColor Tint = (Aim-Target).SizeSquared() <= Radius*double(Radius)
			? FLinearColor(.03f,.86f,.38f) : FLinearColor(.95f,.25f,.055f);
		Material->SetVectorParameterValue(TEXT("Color"), Tint);
		Material->SetVectorParameterValue(TEXT("BaseColor"), Tint);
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
	if (GameId != 2 || !GetWorld())
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
	const FVector Up = FVector::UpVector;
	const FVector Anchor = ViewLocation + ViewRotation.Vector() * 785.f - Right * 106.f;

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	SpawnPreviewMesh(Cube, Anchor - Up * 36.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
		FVector(3.9f, 3.2f, 0.12f), FLinearColor(0.025f, 0.06f, 0.1f, 1.f));

	SpawnPreviewMesh(Cube, Anchor + Up * 10.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
		FVector(3.6f, 3.1f, 0.18f), FLinearColor(0.008f, 0.025f, 0.08f, 1.f));
	SpawnPreviewMesh(Cube, Anchor - Right * 130.f + Up * 22.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
		FVector(2.f, 0.08f, 0.08f), FLinearColor(0.035f, 0.48f, 0.54f, 1.f));
	SpawnPreviewMesh(Cube, Anchor + Right * 130.f + Up * 22.f, FRotator(0.f, ViewRotation.Yaw, 0.f),
		FVector(2.f, 0.08f, 0.08f), FLinearColor(0.035f, 0.48f, 0.54f, 1.f));
	SpawnPreviewMesh(Sphere, Anchor + Up * 55.f, FRotator::ZeroRotator,
		FVector(0.35f), FLinearColor(0.1f, 0.95f, 0.55f, 1.f));
	if (UStaticMesh* Scalpel = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/ALIVE/Props/Scalpel/SM_Scalpel.SM_Scalpel")))
	{
		const float MaxExtent = FMath::Max(Scalpel->GetBounds().BoxExtent.GetMax(), 1.f);
		// Minimum-X blade vertex of SM_Scalpel, measured in UE mesh space.
		BladeTipLocal = FVector(-195.628876, 14.703783, -3.983752);
		const float UniformScale = 72.f / MaxExtent;
		SpawnPreviewMesh(Scalpel, Anchor - Right * 70.f + Up * 145.f,
			FRotator(10.f, 20.f, 70.f), FVector(UniformScale), FLinearColor::White, true);
	}
	else
	{
		BladeTipLocal = FVector(-50., 0., 0.);
		SpawnPreviewMesh(Cube, Anchor + Up * 125.f, FRotator::ZeroRotator,
			FVector(1.44f, .075f, .05f), FLinearColor::White);
	}
	UpdateSurgeon(FVector2D::ZeroVector, FVector2D(0.,4.), 4.f, 0.f);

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