#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BallGameMode.generated.h"

// Swaps in ABallPlayerPawn as the default pawn instead of the FirstPerson
// template's character, so the level's PlayerStart spawns a rolling ball.
UCLASS()
class ALIVEGAME_API ABallGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABallGameMode();
};
