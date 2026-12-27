#include "BallPlayerPawn.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TiltPlatformActorBase.h"

ABallPlayerPawn::ABallPlayerPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	BallMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BallMesh"));
	SetRootComponent(BallMesh);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshAsset(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMeshAsset.Succeeded())
	{
		BallMesh->SetStaticMesh(SphereMeshAsset.Object);
	}
	BallMesh->SetWorldScale3D(FVector(BallScale));
	BallMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BallMesh->SetCollisionProfileName(TEXT("PhysicsActor"));
	BallMesh->SetSimulatePhysics(true);
	BallMesh->BodyInstance.bUseCCD = true;
	BallMesh->SetLinearDamping(LinearDamping);
	BallMesh->SetAngularDamping(AngularDamping);

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	// Elevated third-person view of the full basin. Absolute rotation prevents
	// the camera from inheriting the physics ball's spin.
	SpringArm->SetUsingAbsoluteRotation(true);
	SpringArm->SetRelativeRotation(FRotator(-52.f, -25.f, 0.f));
	SpringArm->SetUsingAbsoluteLocation(true);
	SpringArm->TargetArmLength = CameraHeight;
	SpringArm->SocketOffset.Y = 268.f;
	SpringArm->bDoCollisionTest = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->SetFieldOfView(65.f);
}

void ABallPlayerPawn::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BallMesh->SetWorldScale3D(FVector(BallScale));
	BallMesh->SetLinearDamping(LinearDamping);
	BallMesh->SetAngularDamping(AngularDamping);
}

void ABallPlayerPawn::BeginPlay()
{
	Super::BeginPlay();
	BallMesh->SetMassOverrideInKg(NAME_None, 2.f, true);

	if (UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* BallMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		BallMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.42f, 0.04f, 1.f));
		BallMaterial->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(1.f, 0.42f, 0.04f, 1.f));
		BallMaterial->SetScalarParameterValue(TEXT("Metallic"), 0.65f);
		BallMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.2f);
		BallMesh->SetMaterial(0, BallMaterial);
	}

	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
		{
			Platform = *It;
			SpringArm->SetWorldLocation(It->GetActorLocation() + FVector(0.f, 0.f, 28.f));
			break;
		}
	}

	SpawnLocation = GetActorLocation();
	ResetBall();
}

void ABallPlayerPawn::ResetBall()
{
	if (Platform.IsValid())
	{
		const float BallRadius = BallMesh->Bounds.SphereRadius;
		// Begin outside the goal so a stationary device cannot win by itself.
		SpawnLocation = Platform->GetSafeBallSpawnLocation(BallRadius)
			+ FVector::RightVector * (ATiltPlatformActorBase::GoalRadiusCm + 55.f);
	}

	BallMesh->SetWorldLocation(SpawnLocation, false, nullptr, ETeleportType::TeleportPhysics);
	BallMesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
	BallMesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
}

void ABallPlayerPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &ABallPlayerPawn::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &ABallPlayerPawn::MoveRight);
}

void ABallPlayerPawn::MoveForward(float Value)
{
	PendingForwardInput = Value;
}

void ABallPlayerPawn::MoveRight(float Value)
{
	PendingRightInput = Value;
}

void ABallPlayerPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	TimeSinceBeginPlay += DeltaSeconds;

	// Safety net: if the ball got past the boundary wall and fell off the
	// platform, teleport it back to spawn instead of leaving it lost below
	// the level. Gated by FallResetGracePeriod so this can't fire during the
	// ball's own normal initial drop from PlayerStart onto the platform --
	// without that gate, a PlayerStart sitting well above a small/resized
	// platform could trip this before the ball ever reaches the surface,
	// yanking it back to spawn on a loop and making it look like it can
	// never land at all.
	if (TimeSinceBeginPlay > FallResetGracePeriod
		&& BallMesh->GetComponentLocation().Z < SpawnLocation.Z - FallResetThreshold)
	{
		ResetBall();
		return;
	}

	const FVector Velocity = BallMesh->GetPhysicsLinearVelocity();
	if (Velocity.SizeSquared() > FMath::Square(MaxLinearSpeed))
	{
		BallMesh->SetPhysicsLinearVelocity(Velocity.GetClampedToMaxSize(MaxLinearSpeed));
	}

	// In keyboard SIM, WASD represents the wearable, never a second force.
	if (Platform.IsValid() && Platform->IsKeyboardSim()) return;
	if (FMath::IsNearlyZero(PendingForwardInput) && FMath::IsNearlyZero(PendingRightInput))
	{
		return;
	}

	// Fixed top-down camera, so world axes double as screen-relative axes.
	const FVector Direction = (FVector::ForwardVector * PendingForwardInput + FVector::RightVector * PendingRightInput).GetSafeNormal();

	// bAccelChange=true treats RollForce as an acceleration (cm/s^2) rather
	// than a raw force, so it doesn't depend on guessing the ball's actual
	// physics mass -- a mismatch there was almost certainly why the ball
	// went flying instead of rolling.
	BallMesh->AddForce(Direction * RollForce, NAME_None, true);
}
