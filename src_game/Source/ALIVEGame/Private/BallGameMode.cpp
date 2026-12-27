#include "BallGameMode.h"

#include "AlivePlayerController.h"
#include "BallPlayerPawn.h"
#include "ImuVisualizerActor.h"
#include "TiltPlatformActorBase.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"

ABallGameMode::ABallGameMode()
{
	DefaultPawnClass = ABallPlayerPawn::StaticClass();
	PlayerControllerClass = AAlivePlayerController::StaticClass();
}

void ABallGameMode::StartPlay()
{
	UWorld* World = GetWorld();
	bool bHasPlatform = false;
	for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
	{
		bHasPlatform = true;
		break;
	}

	if (!bHasPlatform)
	{
		FVector SpawnLocation = FVector::ZeroVector;
		for (TActorIterator<APlayerStart> It(World); It; ++It)
		{
			SpawnLocation = It->GetActorLocation() - FVector(0.f, 0.f, 120.f);
			break;
		}
		World->SpawnActor<AImuVisualizerActor>(SpawnLocation, FRotator::ZeroRotator);
	}

	Super::StartPlay();
}