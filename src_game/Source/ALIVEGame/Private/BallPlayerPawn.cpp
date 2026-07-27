#include "BallPlayerPawn.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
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
	BallMesh->BodyInstance.bUseCCD = true; // fast-rolling ball shouldn't tunnel through the platform
	// Damping bleeds off runaway speed/spin instead of letting it build up
	// across collisions -- without this the ball tends to skid and bounce
	// off the platform/walls rather than settle into a roll.
	BallMesh->SetLinearDamping(0.5f);
	BallMesh->SetAngularDamping(0.3f);

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	// Bird's-eye view fixed on the platform, not the ball: absolute rotation
	// so it doesn't inherit the ball's own tumbling rotation as it rolls,
	// and absolute location (set once BeginPlay finds the platform) so it
	// doesn't chase the ball around either.
	SpringArm->SetUsingAbsoluteRotation(true);
	SpringArm->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	SpringArm->SetUsingAbsoluteLocation(true);
	SpringArm->TargetArmLength = CameraHeight;
	SpringArm->bDoCollisionTest = false;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
}

void ABallPlayerPawn::BeginPlay()
{
	Super::BeginPlay();

	// Works with whichever tilt-platform subclass is actually in the level --
	// AImuVisualizerActor (UDP) or AFinalDemoActor (MQTT) -- without needing
	// to know which one it is.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
		{
			SpringArm->SetWorldLocation(It->GetActorLocation());
			break;
		}
	}

	// Wherever GameMode/PlayerStart actually placed the ball -- the fall-off
	// safety net teleports back here rather than tracking the platform
	// itself, so it still works if the platform's own position changes.
	SpawnLocation = GetActorLocation();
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
		BallMesh->SetWorldLocation(SpawnLocation, false, nullptr, ETeleportType::TeleportPhysics);
		BallMesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		BallMesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		return;
	}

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
