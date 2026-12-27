#include "TiltPlatformActorBase.h"

#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

ATiltPlatformActorBase::ATiltPlatformActorBase()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
	VisualMesh->SetupAttachment(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshAsset(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMeshAsset.Succeeded())
	{
		VisualMesh->SetStaticMesh(CylinderMeshAsset.Object);
	}
	VisualMesh->SetWorldScale3D(PlatformScale);

	// Walkable and physics-collidable so the player and anything placed on
	// top (e.g. a physics-simulated ball) are blocked by, and tilt with,
	// this mesh.
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	VisualMesh->SetCollisionProfileName(TEXT("BlockAll"));
	VisualMesh->SetMobility(EComponentMobility::Movable);

	WallAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("WallAnchor"));
	WallAnchor->SetupAttachment(VisualMesh);
	WallAnchor->SetUsingAbsoluteScale(true);
	WallAnchor->SetRelativeScale3D(FVector(1.f, 1.f, 1.f));
	WallAnchor->SetRelativeLocation(FVector::ZeroVector);
	WallAnchor->SetRelativeRotation(FRotator::ZeroRotator);

	// The unscaled anchor follows the tilt without stretching the target.
	GoalDisc = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CenterGoal"));
	GoalDisc->SetupAttachment(WallAnchor);
	GoalDisc->SetMobility(EComponentMobility::Movable);
	GoalDisc->SetCollisionProfileName(TEXT("NoCollision"));
	GoalDisc->SetGenerateOverlapEvents(false);
	GoalDisc->SetCastShadow(false);
	if (CylinderMeshAsset.Succeeded()) GoalDisc->SetStaticMesh(CylinderMeshAsset.Object);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (int32 i = 0; i < NumBoundaryWallSegments; ++i)
	{
		const FString WallName = FString::Printf(TEXT("BoundaryWall_%d"), i);
		UStaticMeshComponent* Wall = CreateDefaultSubobject<UStaticMeshComponent>(*WallName);
		Wall->SetupAttachment(WallAnchor);
		if (CubeMeshAsset.Succeeded())
		{
			Wall->SetStaticMesh(CubeMeshAsset.Object);
		}
		Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Wall->SetCollisionProfileName(TEXT("BlockAll"));
		Wall->SetMobility(EComponentMobility::Movable);
		BoundaryWalls.Add(Wall);
	}

	UpdateBoundaryWalls();
}

void ATiltPlatformActorBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Keeps PlatformScale as the single source of truth so edits made to it
	// in the Details panel after placement are reflected immediately.
	VisualMesh->SetWorldScale3D(PlatformScale);
	UpdateBoundaryWalls();
}

void ATiltPlatformActorBase::BeginPlay()
{
	Super::BeginPlay();

	Adaptive.Reset(IsKeyboardSim());
	AppStartTimeSeconds = FPlatformTime::Seconds();
	LastInputTimeSeconds = -1.0;

	if (UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* BasinMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		BasinMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.006f, 0.012f, 0.048f, 1.f));
		BasinMaterial->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.006f, 0.012f, 0.048f, 1.f));
		BasinMaterial->SetScalarParameterValue(TEXT("Metallic"), 0.2f);
		BasinMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
		VisualMesh->SetMaterial(0, BasinMaterial);

		UMaterialInstanceDynamic* GoalMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		const FLinearColor Mint(0.02f, 0.6f, 0.29f);
		GoalMaterial->SetVectorParameterValue(TEXT("Color"), Mint);
		GoalMaterial->SetVectorParameterValue(TEXT("BaseColor"), Mint);
		GoalDisc->SetMaterial(0, GoalMaterial);

		UMaterialInstanceDynamic* RimMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		RimMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.13f, 0.05f, 0.48f, 1.f));
		RimMaterial->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(0.13f, 0.05f, 0.48f, 1.f));
		RimMaterial->SetScalarParameterValue(TEXT("Metallic"), 0.45f);
		RimMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.25f);
		for (UStaticMeshComponent* Wall : BoundaryWalls)
		{
			if (Wall)
			{
				Wall->SetMaterial(0, RimMaterial);
			}
		}
	}
}

void ATiltPlatformActorBase::ClearInput()
{
	LastInputTimeSeconds = -1.0;
	bInputFresh = false;
	LastRollDeg = LastPitchDeg = LastYawDeg = 0.f;
	TargetPlatformRotation = FRotator::ZeroRotator;
	Adaptive.Invalidate();
	RecenterYaw();
}

void ATiltPlatformActorBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const double NowSeconds = FPlatformTime::Seconds();
	if (LastInputTimeSeconds >= 0.0)
	{
		const double FrameAgeSeconds = NowSeconds - LastInputTimeSeconds;
		LastFrameAgeMs = static_cast<float>(FrameAgeSeconds * 1000.0);
		bInputFresh = FrameAgeSeconds <= InputTimeoutSeconds;
		if (!bInputFresh)
		{
			TargetPlatformRotation = FRotator::ZeroRotator;
			Adaptive.Invalidate();
		}
	}
	else
	{
		bInputFresh = false;
	}

	if (bApplyRotationToMesh)
	{
		const FRotator Smoothed = FMath::RInterpTo(
			VisualMesh->GetRelativeRotation(), TargetPlatformRotation, DeltaSeconds, TiltInterpSpeed);
		VisualMesh->SetRelativeRotation(Smoothed);
	}
}

FVector ATiltPlatformActorBase::GetSafeBallSpawnLocation(float BallRadius, float Clearance) const
{
	const FBoxSphereBounds Bounds = VisualMesh->Bounds;
	return FVector(Bounds.Origin.X, Bounds.Origin.Y, Bounds.Origin.Z + Bounds.BoxExtent.Z + BallRadius + Clearance);
}

void ATiltPlatformActorBase::RecenterYaw()
{
	bHasYawCenter = false;
}

void ATiltPlatformActorBase::UpdateBoundaryWalls()
{
	if (BoundaryWalls.Num() == 0 || !VisualMesh->GetStaticMesh())
	{
		return;
	}

	// Local (unscaled) mesh bounds, so this works off however big the base
	// cylinder asset actually is rather than an assumed constant. Uses
	// Origin, not just BoxExtent, so this is correct even if the mesh's
	// pivot isn't exactly centered vertically.
	const FBoxSphereBounds LocalBounds = VisualMesh->GetStaticMesh()->GetBounds();
	const float ActualRadius = LocalBounds.BoxExtent.X * PlatformScale.X;
	const float TopSurfaceZ = (LocalBounds.Origin.Z + LocalBounds.BoxExtent.Z) * PlatformScale.Z;

	const float GoalScale = GoalRadiusCm / LocalBounds.BoxExtent.X;
	GoalDisc->SetRelativeScale3D(FVector(GoalScale, GoalScale, 0.004f));
	GoalDisc->SetRelativeLocation(FVector(0, 0, TopSurfaceZ + 0.25f));

	// Extend the wall down into the disc rather than starting exactly at the
	// computed surface, so a small mismatch in that estimate still can't
	// leave a gap for the ball to roll under.
	const float EmbedMargin = 20.f;
	const float EffectiveHeight = BoundaryWallHeight + EmbedMargin;
	const float CenterZ = TopSurfaceZ + (BoundaryWallHeight * 0.5f) - (EmbedMargin * 0.5f);

	const float AngleStepDeg = 360.f / NumBoundaryWallSegments;
	const float ArcLength = 2.f * ActualRadius * FMath::Sin(FMath::DegreesToRadians(AngleStepDeg * 0.5f));
	// Modest overlap, not a large one: with this many segments the chord per
	// segment is already small, and a heavy overlap here means adjacent
	// boxes interpenetrate deeply at the seams, which was making a resting
	// ball jitter between the two segments' conflicting push-out directions.
	const float SegmentWidth = ArcLength * 1.15f;

	for (int32 i = 0; i < BoundaryWalls.Num(); ++i)
	{
		UStaticMeshComponent* Wall = BoundaryWalls[i];
		if (!Wall)
		{
			continue;
		}

		const FRotator SegmentRotation(0.f, AngleStepDeg * i, 0.f);
		const FVector RadialDir = SegmentRotation.RotateVector(FVector::ForwardVector);
		const FVector Location = RadialDir * ActualRadius + FVector(0.f, 0.f, CenterZ);

		Wall->SetRelativeLocation(Location);
		Wall->SetRelativeRotation(SegmentRotation);
		// Base cube mesh is 100 uu per side; scale each axis to the desired
		// real-world size (X = radial thickness, Y = tangential width, Z = height).
		Wall->SetRelativeScale3D(FVector(BoundaryWallThickness / 100.f, SegmentWidth / 100.f, EffectiveHeight / 100.f));
	}
}

void ATiltPlatformActorBase::SnapPlayerStartToTop()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	APlayerStart* FoundStart = nullptr;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		FoundStart = *It;
		break;
	}

	if (!FoundStart)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: no PlayerStart found in level to snap"), *GetName());
		return;
	}

	const float PlatformTopZ = VisualMesh->Bounds.Origin.Z + VisualMesh->Bounds.BoxExtent.Z;
	const FVector PlatformXY = GetActorLocation();

	FoundStart->Modify();
	FoundStart->SetActorLocation(FVector(PlatformXY.X, PlatformXY.Y, PlatformTopZ + PlayerStartHeightOffset));

	UE_LOG(LogTemp, Log, TEXT("%s: snapped PlayerStart '%s' to top of platform"), *GetName(), *FoundStart->GetName());
}

void ATiltPlatformActorBase::ApplyTiltDegrees(float RollDeg, float PitchDeg, float YawDeg, uint32 FrameTimestampMs)
{
	LastRollDeg = RollDeg;
	LastPitchDeg = PitchDeg;
	LastYawDeg = YawDeg;
	FramesReceived++;
	LastInputTimeSeconds = FPlatformTime::Seconds();
	LastFrameAgeMs = 0.f;
	bInputFresh = true;
	(void)FrameTimestampMs;

	if (!bHasYawCenter)
	{
		YawCenterDegrees = YawDeg;
		bHasYawCenter = true;
	}

	auto ApplyDeadZone = [this](float Value)
	{
		return FMath::Abs(Value) < InputDeadZoneDegrees ? 0.f : Value;
	};

	const float SafeRoll = FMath::Clamp(ApplyDeadZone(RollDeg), -MaxTiltDegrees, MaxTiltDegrees);
	const float SafePitch = FMath::Clamp(ApplyDeadZone(PitchDeg), -MaxTiltDegrees, MaxTiltDegrees);
	const float RelativeYaw = FMath::UnwindDegrees(YawDeg - YawCenterDegrees);
	const float SafeYaw = bApplyYawToPlatform ? FMath::Clamp(RelativeYaw, -45.f, 45.f) : 0.f;

	TargetPlatformRotation = FRotator(SafePitch, SafeYaw, SafeRoll);
}
