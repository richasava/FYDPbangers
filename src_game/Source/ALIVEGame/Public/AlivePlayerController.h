#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "AlivePlayerController.generated.h"

class AStaticMeshActor;
class UAliveGameHubWidget;

UCLASS()
class ALIVEGAME_API AAlivePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Game Hub")
	void StartBalanceGame();

	void StartNativeMiniGame(int32 GameId);

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Game Hub")
	void ShowGameHub();

private:
	void SetBalanceSceneActive(bool bActive);
	void SetDraftPreview(int32 GameId);

	UPROPERTY(Transient)
	TObjectPtr<AStaticMeshActor> ActivePreviewActor;

	UPROPERTY(Transient)
	TObjectPtr<UAliveGameHubWidget> GameHub;
};