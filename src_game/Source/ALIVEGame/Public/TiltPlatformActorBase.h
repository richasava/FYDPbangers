#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TiltPlatformActorBase.generated.h"

// Shared walkable/collidable tilt platform: mesh, boundary wall ring, and
// PlayerStart snapping. Subclasses only need to decode their own data source
// (UDP, MQTT, ...) and call ApplyTiltDegrees() with the result -- the
// platform mechanics themselves live here once instead of being duplicated
// per data source. See AImuVisualizerActor (UDP) and AFinalDemoActor (MQTT).
UCLASS(Abstract)
class ALIVEGAME_API ATiltPlatformActorBase : public AActor
{
	GENERATED_BODY()

public:
	ATiltPlatformActorBase();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE")
	bool bApplyRotationToMesh = true;

	// World-space size of the platform mesh (X/Y = footprint, Z = thickness).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Platform")
	FVector PlatformScale = FVector(10.f, 10.f, 0.05f);

	// Height/thickness of the boundary wall ring around the platform's edge,
	// which keeps a rolling ball from falling off. Re-applied live in
	// OnConstruction, same as PlatformScale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Platform")
	float BoundaryWallHeight = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Platform")
	float BoundaryWallThickness = 50.f;

	// Added on top of the platform's tilt-neutral top surface when snapping a
	// PlayerStart to it, so the player's capsule doesn't spawn embedded in
	// the floor. ~92 matches the default capsule half-height + a small margin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ALIVE|Platform")
	float PlayerStartHeightOffset = 92.f;

	// Editor helper: moves the level's first PlayerStart to sit directly on
	// top of this platform. Click after positioning the platform, then save
	// the level. Only needs to be run once per placement.
	UFUNCTION(CallInEditor, Category = "ALIVE|Platform")
	void SnapPlayerStartToTop();

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	float LastRollDeg = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	float LastPitchDeg = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	float LastYawDeg = 0.f;

	// Time between the frame's own timestamp and when the game thread
	// applied it -- the number to put on a telemetry HUD to verify N1
	// (motion latency <= 100 ms).
	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	float LastFrameAgeMs = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "ALIVE|Telemetry")
	int32 FramesReceived = 0;

	UPROPERTY(VisibleAnywhere, Category = "ALIVE")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "ALIVE")
	TObjectPtr<UStaticMeshComponent> VisualMesh;

protected:
	// Rotates VisualMesh to the given orientation (if bApplyRotationToMesh)
	// and updates the Last*/FramesReceived/LastFrameAgeMs telemetry fields.
	// Call this from a subclass once it has decoded a frame from its data
	// source, regardless of what that source is.
	void ApplyTiltDegrees(float RollDeg, float PitchDeg, float YawDeg, uint32 FrameTimestampMs);

	double AppStartTimeSeconds = 0.0;

private:
	// Repositions/rescales the boundary wall ring from PlatformScale,
	// BoundaryWallHeight and BoundaryWallThickness. Called from the
	// constructor and OnConstruction so it tracks live edits.
	void UpdateBoundaryWalls();

	// Attached to VisualMesh with an absolute (fixed at 1,1,1) scale, so it
	// inherits the platform's position and tilt but not its stretched,
	// near-flat scale -- lets the wall segments attached under it be sized
	// in real centimeters instead of being crushed/stretched along with the
	// platform disc.
	UPROPERTY(VisibleAnywhere, Category = "ALIVE")
	TObjectPtr<USceneComponent> WallAnchor;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> BoundaryWalls;

	static constexpr int32 NumBoundaryWallSegments = 48;
};
