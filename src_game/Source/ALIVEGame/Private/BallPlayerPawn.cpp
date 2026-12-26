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
	BallMesh->BodyInstance.bUseCCD = true;
	BallMesh->SetMassOverrideInKg(NAME_None, 2.f, true);
	BallMesh->SetLinearDamping(LinearDamping);
	BallMesh->SetAngularDamping(AngularDamping);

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

	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
		{
			Platform = *It;
			SpringArm->SetWorldLocation(It->GetActorLocation());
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
		SpawnLocation = Platform->GetSafeBallSpawnLocation(BallRadius);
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
