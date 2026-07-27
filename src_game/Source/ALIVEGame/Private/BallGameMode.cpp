#include "BallGameMode.h"

#include "BallPlayerPawn.h"

ABallGameMode::ABallGameMode()
{
	DefaultPawnClass = ABallPlayerPawn::StaticClass();
}
