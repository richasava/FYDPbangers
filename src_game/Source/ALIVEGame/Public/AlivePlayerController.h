#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "AlivePlayerController.generated.h"

class AStaticMeshActor;
class UAliveGameHubWidget;
class UStaticMesh;

UCLASS()
class ALIVEGAME_API AAlivePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void FlushPressedKeys() override;
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Game Hub")
	void StartBalanceGame();

	void StartNativeMiniGame(int32 GameId);
	void UpdateSurgeon(const FVector2D& Aim, const FVector2D& Target, float Radius, float Yaw);

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Game Hub")
	void ShowGameHub();

private:
	friend class FAliveArcadeTest;
	FVector BladeTipLocal = FVector::ZeroVector;
	void ToggleHelp();
	void SetBalanceSceneActive(bool bActive);
	void SetDraftPreview(int32 GameId);
	AStaticMeshActor* SpawnPreviewMesh(UStaticMesh* Mesh, const FVector& Location,
		const FRotator& Rotation, const FVector& Scale, const FLinearColor& Color,
		bool bPreserveMaterial = false);

	UPROPERTY(Transient)
	TArray<TObjectPtr<AStaticMeshActor>> ActivePreviewActors;

	UPROPERTY(Transient)
	TObjectPtr<UAliveGameHubWidget> GameHub;
};