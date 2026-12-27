#if WITH_DEV_AUTOMATION_TESTS
#include "AliveGameHubWidget.h"
#include "../AliveArcadeMenu.h"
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
	Queue([this, Hub, Capture]()
	{
		if (!Hub.IsValid()) return;
		const auto& Root = Hub->GetCachedGeometry();
		const FVector2D Size = Root.GetLocalSize();
		const double Fit = FMath::Min(Size.X/AliveMenu::Width, Size.Y/AliveMenu::Height);
		for (int i=0; i<Hub->Cards.Num(); ++i)
		{
			const auto& Card = Hub->Cards[i]->GetCachedGeometry();
			const FVector2D Center = Root.AbsoluteToLocal(Card.LocalToAbsolute(Card.GetLocalSize()*.5f));
			const FVector2D Expected = Size*.5 + Fit*FVector2D(AliveMenu::Left+AliveMenu::CardWidth*.5-640.,
				AliveMenu::CardY(i)+AliveMenu::CardHeight*.5-360.);
			TestTrue(TEXT("Menu artwork and hit area match"), Center.Equals(Expected,2.));
		}
		Capture(0);
	});
	for (int i = 0; i < 12; ++i)
	{
		const int Index = i % 6;
		Queue([this, Hub, Index, i]()
		{
			if (!Hub.IsValid() || !TestEqual(TEXT("Six menu cards"), Hub->Cards.Num(), 6)) return;
			if (i<6) Hub->Cards[Index]->OnClicked.Broadcast();
			else
			{
				const auto PressMenuKey = [Hub](FKey Button)
				{
					return Hub->NativeOnKeyDown(Hub->GetCachedGeometry(),
						FKeyEvent(Button, FModifierKeysState(), 0, false, 0, 0)).IsEventHandled();
				};
				Hub->Selection = (Index + 5) % 6;
				TestTrue(TEXT("Menu handles down arrow"), PressMenuKey(EKeys::Down));
				TestEqual(TEXT("Correct selection"), Hub->Selection, Index);
				TestTrue(TEXT("Menu handles Enter"), PressMenuKey(EKeys::Enter));
			}
			TestEqual(TEXT("New session starts at stage zero"), Hub->StageIndex, 0);
			TestEqual(TEXT("Fresh health"), Hub->Runner.health, 100);
			TestEqual(TEXT("New session has no saved basin time"), Hub->Basin.seconds, 0.);
			TestEqual(TEXT("New session has no dial charge"), Hub->Dial.held, 0.f);
		});
		Queue([this, Hub, Index, Key]()
		{
			if (!Hub.IsValid()) return;
			auto* Controller = Cast<AAlivePlayerController>(Hub->GetOwningPlayer());
			const auto* Ball = Cast<ABallPlayerPawn>(Hub->GetOwningPlayerPawn());
			auto* Platform = Hub->TelemetryPlatform.Get();
			if (!Controller || !Ball || !Platform) { AddError(TEXT("Missing gameplay actor")); return; }
			if (Index == 0)
			{
				// Two short visits with a gap. A signal loss follows later in this round.
				for (int j=0; j<20; ++j) Hub->UpdateBalanceBasin(.1f, j<10?0.:100.);
				Hub->UpdateBalanceBasin(.1f, 101.);
				TestEqual(TEXT("Exiting preserves basin charge"), Hub->Basin.seconds, 2., .001);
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
			TestEqual(TEXT("Scene props"), Controller->ActivePreviewActors.Num(), Index==2 ? 6 : 0);
			for (const auto& Prop : Controller->ActivePreviewActors)
				TestEqual(TEXT("No prop collisions"), int32(Prop->GetStaticMeshComponent()->GetCollisionEnabled()), int32(ECollisionEnabled::NoCollision));
			if (Index == 2 && Controller->ActivePreviewActors.Num()==6)
			{
				const auto* Tool = Controller->ActivePreviewActors[5].Get();
				const auto* BallTarget = Controller->ActivePreviewActors[4].Get();
				const auto Distance = [Tool,BallTarget,Controller]()
				{
					const FVector Tip = Tool->GetActorTransform().TransformPosition(Controller->BladeTipLocal);
					return FVector::Dist(Tip, BallTarget->GetActorLocation());
				};
				for (float Radius : {4.f, 2.5f})
				{
					for (double Pitch : {-4.,4.})
					{
						const FVector2D Goal(5.,Pitch);
						Controller->UpdateSurgeon(Goal, Goal, Radius, 170.f);
						TestEqual(TEXT("Tip touches sphere centerline"), Distance(), 6.*Radius, .02);
						Controller->UpdateSurgeon(Goal+FVector2D(Radius,0.),Goal,Radius,-170.f);
						TestEqual(TEXT("Tip touches scoring boundary"), Distance(), 6.*Radius, .02);
						Controller->UpdateSurgeon(FVector2D(-14.,14.),Goal,Radius,0.f);
						TestTrue(TEXT("Miss clears target"), Distance() > 6.*Radius);
					}
				}
				Key(EKeys::W, IE_Pressed);
			}
			Key(Index==4 ? EKeys::E : EKeys::D, IE_Pressed);
		}, .5f);
		if (Index == 2)
		{
			Queue([Key](){ Key(EKeys::D, IE_Released); Key(EKeys::W, IE_Released); }, .07f);
		}
		Queue([this, Hub, Key, Capture, i, Index]()
		{
			Key(Index==4 ? EKeys::E : EKeys::D, IE_Released);
			if (!Hub.IsValid() || !Hub->TelemetryPlatform.IsValid()) return;
			if (Index==4)
			{
				TestTrue(TEXT("Holding E stops in the dial zone"), alive::DefusalDial::Contains(Hub->CurrentYaw));
				TestTrue(TEXT("Dial is charging"), Hub->Dial.held > 0.f);
			}
			else TestTrue(TEXT("Keyboard reached the platform"), Hub->TelemetryPlatform->LastRollDeg > 0.f);
			if (i < 6) Capture(Index + 1);
			else
			{
				// Exercise the actual game rule functions with known poses, independent of frame rate.
				Hub->CurrentStress = 1.f;
				if (Index == 0)
				{
					for (int j=0; j<31 && !Hub->bGameFinished; ++j) Hub->UpdateBalanceBasin(.1f, 88.);
					TestTrue(TEXT("Two visits finish the basin challenge"), Hub->bGameFinished);
				}
				else if (Index == 1)
				{
					for (float Angle : {-20.f,20.f,-10.f,10.f,0.f})
						for (int j=0; j<11 && !Hub->bGameFinished; ++j)
							Hub->UpdateHeadingGates(.1f,0.f,0.f,Hub->YawBaseline+Angle);
					TestTrue(TEXT("All five headings reachable"), Hub->bGameFinished);
				}
				else if (Index == 2)
				{
					for (int j=0; j<125 && !Hub->bGameFinished; ++j)
					{
						const float Phase = Hub->ToolPhase + .115f;
						Hub->UpdatePrecisionSurgeon(.1f, 5.f*FMath::Sin(Phase),4.f*FMath::Cos(Phase*.77f),0.f);
					}
					TestTrue(TEXT("Full procedure reachable"), Hub->bGameFinished);
				}
				else if (Index == 3)
				{
					for (int j=0; j<8 && !Hub->bGameFinished; ++j)
					{
						const int Pad = Hub->HighlightPad;
						Hub->UpdateTiltRhythm(.1f,Pad==0?-9.f:Pad==1?9.f:0.f,Pad==2?9.f:Pad==3?-9.f:0.f,0.f);
					}
					TestEqual(TEXT("Perfect rhythm score"),Hub->Score,8);
				}
				else if (Index == 4)
				{
					for (int j=0; j<70 && !Hub->bGameFinished; ++j)
						Hub->UpdateBombDefusal(.1f, Hub->StageIndex==2?-9.f:0.f,
							Hub->StageIndex==3?9.f:0.f, Hub->YawBaseline+11.f);
					TestEqual(TEXT("Reached all four locks"),Hub->StageIndex,4);
				}
			}
		}, .4f);
		if (i==4)
		{
			Queue([this,Hub]()
			{
				if (Hub.IsValid()) TestEqual(TEXT("E alone opens dial lock"), Hub->StageIndex, 1);
			}, .8f);
		}
		Queue([Key](){ Key(EKeys::X, IE_Pressed); });
		Queue([this, Hub, Key, i]()
		{
			if (i==0 && Hub.IsValid())
				TestTrue(TEXT("Signal loss keeps earned basin time"), Hub->Basin.seconds >= 1.999);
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
