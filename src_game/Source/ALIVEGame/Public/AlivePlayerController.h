#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "AlivePlayerController.generated.h"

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

	void StartNativeMiniGame();

	UFUNCTION(BlueprintCallable, Category = "ALIVE|Game Hub")
	void ShowGameHub();

private:
	UPROPERTY(Transient)
	TObjectPtr<UAliveGameHubWidget> GameHub;
};