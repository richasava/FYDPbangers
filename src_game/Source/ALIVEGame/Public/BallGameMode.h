#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BallGameMode.generated.h"

UCLASS()
class ALIVEGAME_API ABallGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABallGameMode();
	virtual void StartPlay() override;
};