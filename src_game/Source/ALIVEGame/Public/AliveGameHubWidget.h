#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AliveGameHubWidget.generated.h"

class UTextBlock;

UCLASS()
class ALIVEGAME_API UAliveGameHubWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION()
	void StartBalanceBasin();

	UFUNCTION()
	void ShowHeadingGatesPlaceholder();

	UFUNCTION()
	void ShowSteadyHoldPlaceholder();

	UFUNCTION()
	void ShowTiltRhythmPlaceholder();

	UFUNCTION()
	void ShowMotionMazePlaceholder();

	void SetStatus(const FText& Message);

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;
};