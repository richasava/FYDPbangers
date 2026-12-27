#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "BallPlayerPawn.generated.h"

class UStaticMeshComponent;
class USpringArmComponent;
class UCameraComponent;
class ATiltPlatformActorBase;

// Player-controlled physics ball: BallMesh is the root, simulates physics,
// and is pushed around with AddForce from WASD/left-stick input, read along
// fixed world axes since the camera is a static top-down view (not player
// steerable). Rolling comes from ground friction reacting to that force, not
// from scripted rotation -- this is also what lets AImuVisualizerActor's
// tilting platform affect it the same way gravity does.
UCLASS()
class ALIVEGAME_API ABallPlayerPawn : public APawn
{
	GENERATED_BODY()

public:
	ABallPlayerPawn();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Ball")
	void ResetBall();

	UPROPERTY(VisibleAnywhere, Category = "ALIVE|Ball")
	TObjectPtr<UStaticMeshComponent> BallMesh;

	UPROPERTY(VisibleAnywhere, Category = "ALIVE|Ball")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, Category = "ALIVE|Ball")
	TObjectPtr<UCameraComponent> Camera;

	// Uniform scale on the sphere mesh (1.0 = engine default ~100cm diameter).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball")
	float BallScale = 0.35f;

	// Acceleration (cm/s^2, mass-independent) applied along the input
	// direction each tick. ~2-3x gravity (980 cm/s^2) is a reasonable
	// starting point; tune from the Details panel while playing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball")
	float RollForce = 700.f;

	// Caps runaway speed after a wall collision or sudden platform movement.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball", meta = (ClampMin = "100.0"))
	float MaxLinearSpeed = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball", meta = (ClampMin = "0.0"))
	float LinearDamping = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball", meta = (ClampMin = "0.0"))
	float AngularDamping = 0.5f;

	// Distance from the basin center for the elevated third-person camera.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball")
	float CameraHeight = 1100.f;

	// Safety net: if the ball ends up this far below its spawn height (e.g.
	// it got past the boundary wall), it's teleported back to spawn with
	// velocity zeroed, instead of being lost off the platform permanently.
	// Kept large and only active after FallResetGracePeriod so it can't fire
	// during the ball's own initial drop onto the platform.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball")
	float FallResetThreshold = 2000.f;

	// Seconds after spawn before the fall-reset check starts, so the ball's
	// normal initial fall from PlayerStart onto the platform surface can't
	// be mistaken for having fallen off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Ball")
	float FallResetGracePeriod = 2.f;

private:
	void MoveForward(float Value);
	void MoveRight(float Value);

	float PendingForwardInput = 0.f;
	float PendingRightInput = 0.f;
	FVector SpawnLocation = FVector::ZeroVector;
	float TimeSinceBeginPlay = 0.f;
	TWeakObjectPtr<ATiltPlatformActorBase> Platform;
};
