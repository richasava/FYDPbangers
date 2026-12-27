#if WITH_DEV_AUTOMATION_TESTS
#include "AliveGameHubWidget.h"
#include "AlivePlayerController.h"
#include "BallPlayerPawn.h"
#include "ImuVisualizerActor.h"
#include "Components/Button.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAliveArcadeTest, "ALIVE.Arcade.RoundTrip",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAliveArcadeTest::RunTest(const FString&)
{
	AAlivePlayerController* PC = nullptr;
	for (const auto& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game && Context.World())
			PC = Cast<AAlivePlayerController>(Context.World()->GetFirstPlayerController());
	}
	if (!PC || !PC->GameHub || PC->GameHub->Cards.Num() != 6)
	{
		AddError(TEXT("Launch ALIVEGame -game with the default keyboard menu"));
		return false;
	}

	auto Queue = [](TFunction<void()> Step, float Wait = .25f)
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FDelayedFunctionLatentCommand>(MoveTemp(Step), Wait));
	};
	auto Key = [Weak = TWeakObjectPtr<AAlivePlayerController>(PC)](FKey K, EInputEvent Event)
	{
		if (Weak.IsValid()) Weak->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0),
			K, Event, Event == IE_Pressed ? 1.f : 0.f, false, FPlatformTime::Cycles64()));
	};
	auto Capture = [](int32 Id)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("AliveScreens")))
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Arcade%d.png"), Id), true, false);
	};
	TWeakObjectPtr<UAliveGameHubWidget> Hub = PC->GameHub;
	Queue([Capture]() { Capture(0); });
	for (int i = 0; i < 12; ++i)
	{
		const int Index = i % 6;
		Queue([this, Hub, Index]()
		{
			if (!Hub.IsValid() || !TestEqual(TEXT("Six menu cards"), Hub->Cards.Num(), 6)) return;
			Hub->Cards[Index]->OnClicked.Broadcast();
			TestEqual(TEXT("New session starts at stage zero"), Hub->StageIndex, 0);
			TestEqual(TEXT("Fresh health"), Hub->Runner.health, 100);
		});
		Queue([this, Hub, Index, Key]()
		{
			if (!Hub.IsValid()) return;
			const auto* Controller = Cast<AAlivePlayerController>(Hub->GetOwningPlayer());
			const auto* Ball = Cast<ABallPlayerPawn>(Hub->GetOwningPlayerPawn());
			auto* Platform = Hub->TelemetryPlatform.Get();
			if (!Controller || !Ball || !Platform) { AddError(TEXT("Missing gameplay actor")); return; }
			if (Index == 0)
			{
				const auto* Goal = FindObject<UStaticMeshComponent>(Platform, TEXT("CenterGoal"));
				if (TestNotNull(TEXT("Basin target"), Goal))
				{
					TestEqual(TEXT("Target radius in cm"), Goal->Bounds.BoxExtent.X, 100., 0.5);
					TestFalse(TEXT("Target cannot block the ball"), Goal->IsCollisionEnabled());
				}
			}
			TestTrue(TEXT("SIM fresh"), Platform->IsKeyboardSim() && Platform->bInputFresh);
			TestEqual(TEXT("Basin collision isolated"), Platform->GetActorEnableCollision(), Index==0);
			TestEqual(TEXT("Ball physics isolated"), Ball->BallMesh->IsSimulatingPhysics(), Index==0);
			TestEqual(TEXT("Ball visibility isolated"), Ball->BallMesh->IsVisible(), Index==0);
			TestEqual(TEXT("Scene props"), Controller->ActivePreviewActors.Num(), Index==0 || Index==5 ? 0 : Index==3 ? 5 : 6);
			for (const auto& Prop : Controller->ActivePreviewActors)
				TestEqual(TEXT("No prop collisions"), int32(Prop->GetStaticMeshComponent()->GetCollisionEnabled()), int32(ECollisionEnabled::NoCollision));
			Key(EKeys::D, IE_Pressed);
		}, .5f);
		Queue([this, Hub, Key, Capture, i, Index]()
		{
			Key(EKeys::D, IE_Released);
			if (!Hub.IsValid() || !Hub->TelemetryPlatform.IsValid()) return;
			TestTrue(TEXT("Keyboard reached the platform"), Hub->TelemetryPlatform->LastRollDeg > 0.f);
			if (i < 6) Capture(Index + 1);
		}, .4f);
		Queue([Key](){ Key(EKeys::X, IE_Pressed); });
		Queue([this, Hub, Key]()
		{
			if (Hub.IsValid() && Hub->TelemetryPlatform.IsValid())
				TestFalse(TEXT("Drop stops input"), Hub->TelemetryPlatform->bInputFresh);
			Key(EKeys::X, IE_Released);
			Key(EKeys::M, IE_Pressed);
		});
		Queue([this, Hub, Key]()
		{
			Key(EKeys::M, IE_Released);
			if (Hub.IsValid()) TestTrue(TEXT("Return via M"), Hub->ActiveGame == EAliveDraftGame::Menu);
		});
	}
	return true;
}
#endif
