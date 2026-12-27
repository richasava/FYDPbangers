#include "BallGameMode.h"

#include "AlivePlayerController.h"
#include "BallPlayerPawn.h"
#include "ImuVisualizerActor.h"
#include "FinalDemoActor.h"
#include "TiltPlatformActorBase.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PointLight.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"

ABallGameMode::ABallGameMode()
{
	DefaultPawnClass = ABallPlayerPawn::StaticClass();
	PlayerControllerClass = AAlivePlayerController::StaticClass();
}

void ABallGameMode::StartPlay()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		Super::StartPlay();
		return;
	}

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
		if (FParse::Param(FCommandLine::Get(), TEXT("AliveMQTT")))
		{
			World->SpawnActor<AFinalDemoActor>(SpawnLocation, FRotator::ZeroRotator);
		}
		else
		{
			// Preserve UDP defaults for actors explicitly placed in other maps.
			const FTransform Transform(SpawnLocation);
			if (auto* Device = World->SpawnActorDeferred<AImuVisualizerActor>(
				AImuVisualizerActor::StaticClass(), Transform))
			{
				Device->bKeyboard = !FParse::Param(FCommandLine::Get(), TEXT("AliveUDP"));
				Device->FinishSpawning(Transform);
			}
		}
	}

	if (!TActorIterator<ADirectionalLight>(World))
	{
		ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(
			FVector(0.f, 0.f, 700.f), FRotator(-55.f, -35.f, 0.f));
		if (Sun && Sun->GetLightComponent())
		{
			Sun->GetLightComponent()->SetIntensity(5.f);
		}
	}

	if (!TActorIterator<APointLight>(World))
	{
		APointLight* Fill = World->SpawnActor<APointLight>(
			FVector(0.f, 0.f, 800.f), FRotator::ZeroRotator);
		if (Fill)
		{
			if (UPointLightComponent* Light = Cast<UPointLightComponent>(Fill->GetLightComponent()))
			{
				Light->SetIntensity(8000.f);
				Light->SetAttenuationRadius(2500.f);
			}
		}
	}

	Super::StartPlay();

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Controller = It->Get();
		if (Controller && !Controller->GetPawn())
		{
			RestartPlayerAtTransform(Controller, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 250.f)));
		}
	}
}