#include "AliveGameHubWidget.h"

#include "AlivePlayerController.h"
#include "FinalDemoActor.h"
#include "ImuVisualizerActor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TiltPlatformActorBase.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "AliveArcadeMenu.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScaleBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"

namespace
{
UTextBlock* AddLabel(UWidgetTree* Tree, UVerticalBox* Parent, const FString& Text, int32 Size, bool bBold = false)
{
	UTextBlock* Label = Tree->ConstructWidget<UTextBlock>();
	Label->SetText(FText::FromString(Text));
	Label->SetJustification(ETextJustify::Center);
	Label->SetAutoWrapText(true);
	FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
	Font.LetterSpacing = bBold ? 80 : 20;
	Label->SetFont(Font);
	UVerticalBoxSlot* Slot = Parent->AddChildToVerticalBox(Label);
	Slot->SetPadding(FMargin(0.f, 7.f));
	return Label;
}

}

void UAliveGameHubWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;

	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(.009f, .014f, .048f));
	Background->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* BackSlot = Root->AddChildToOverlay(Background);
	BackSlot->SetHorizontalAlignment(HAlign_Fill);
	BackSlot->SetVerticalAlignment(VAlign_Fill);

	// The play HUD and menu use a common 16:9 coordinate system.
	UScaleBox* PlayScale = WidgetTree->ConstructWidget<UScaleBox>();
	PlayScale->SetStretch(EStretch::ScaleToFit);
	UOverlaySlot* PlaySlot = Root->AddChildToOverlay(PlayScale);
	PlaySlot->SetHorizontalAlignment(HAlign_Fill);
	PlaySlot->SetVerticalAlignment(VAlign_Fill);
	USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>();
	Frame->SetWidthOverride(AliveMenu::Width);
	Frame->SetHeightOverride(AliveMenu::Height);
	PlayScale->AddChild(Frame);
	UCanvasPanel* Layout = WidgetTree->ConstructWidget<UCanvasPanel>();
	Frame->AddChild(Layout);
	Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(FLinearColor(.016f,.023f,.075f));
	Panel->SetPadding(FMargin(22,72,22,12));
	UCanvasPanelSlot* Sidebar = Layout->AddChildToCanvas(Panel);
	Sidebar->SetPosition(FVector2D(951,32));
	Sidebar->SetSize(FVector2D(301,656));
	Content = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Content);
	BuildMenu();
}

void UAliveGameHubWidget::BuildMenu()
{
	Panel->GetParent()->SetVisibility(ESlateVisibility::Collapsed);
	CastChecked<UOverlay>(WidgetTree->RootWidget)->GetChildAt(0)->SetVisibility(ESlateVisibility::HitTestInvisible);
	Content->ClearChildren();
	ActiveGame = EAliveDraftGame::Menu;
	ControlsHelp = nullptr;
	ObjectiveText = nullptr;
	TelemetryText = nullptr;
	StateText = nullptr;
	ProgressBar = nullptr;
	HoveredCard = INDEX_NONE;
	FindTelemetryPlatform();
	bKeyboardSource = TelemetryPlatform.IsValid() && TelemetryPlatform->IsKeyboardSim();
	if (MenuScale)
	{
		MenuScale->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		return;
	}

	MenuScale = WidgetTree->ConstructWidget<UScaleBox>();
	MenuScale->SetStretch(EStretch::ScaleToFit);
	MenuScale->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UOverlaySlot* MenuSlot = CastChecked<UOverlay>(WidgetTree->RootWidget)->AddChildToOverlay(MenuScale);
	MenuSlot->SetHorizontalAlignment(HAlign_Fill);
	MenuSlot->SetVerticalAlignment(VAlign_Fill);
	USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>();
	Frame->SetWidthOverride(AliveMenu::Width);
	Frame->SetHeightOverride(AliveMenu::Height);
	MenuScale->AddChild(Frame);
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	Frame->AddChild(Canvas);

	// NativePaint supplies the pixel lettering and glow above these real UMG buttons.
	for (int32 i = 0; i < UE_ARRAY_COUNT(AliveMenu::Games); ++i)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>();
		Button->SetBackgroundColor(FLinearColor::Transparent);
		UTextBlock* CardLabel = WidgetTree->ConstructWidget<UTextBlock>();
		CardLabel->SetText(FText::FromString(AliveMenu::Games[i].Name));
		CardLabel->SetColorAndOpacity(FSlateColor(FLinearColor::Transparent));
		Button->SetContent(CardLabel);
		UCanvasPanelSlot* Cell = Canvas->AddChildToCanvas(Button);
		Cell->SetPosition(FVector2D(AliveMenu::Left, AliveMenu::CardY(i)));
		Cell->SetSize(FVector2D(AliveMenu::CardWidth, AliveMenu::CardHeight));
		Cards.Add(Button);
	}
	Cards[0]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartBalanceBasin);
	Cards[1]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartHeadingGates);
	Cards[2]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartPrecisionSurgeon);
	Cards[3]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartTiltRhythm);
	Cards[4]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartBombDefusal);
	Cards[5]->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartMosslight);
}

void UAliveGameHubWidget::BuildGameScreen(const FString& Title, const FString& Instructions)
{
	MenuScale->SetVisibility(ESlateVisibility::Collapsed);
	Panel->GetParent()->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	CastChecked<UOverlay>(WidgetTree->RootWidget)->GetChildAt(0)->SetVisibility(
		ActiveGame == EAliveDraftGame::BalanceBasin || ActiveGame == EAliveDraftGame::PrecisionSurgeon
		? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	Content->ClearChildren();
	GameTitle = Title;
	InputSource = bKeyboardSource ? TEXT("KEYBOARD SIM") : TEXT("SENSOR INPUT");
	UTextBlock* InstructionsText = AddLabel(WidgetTree, Content, Instructions, 13);
	InstructionsText->SetJustification(ETextJustify::Left);
	InstructionsText->SetColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.f, 1.f)));

	ObjectiveText = AddLabel(WidgetTree, Content, TEXT("Preparing challenge..."), 13, true);
	ObjectiveText->SetJustification(ETextJustify::Left);
	ProgressBar = WidgetTree->ConstructWidget<UProgressBar>();
	FProgressBarStyle Meter = ProgressBar->GetWidgetStyle();
	Meter.BackgroundImage = FSlateColorBrush(FLinearColor(.066f,.07f,.19f));
	Meter.FillImage = FSlateColorBrush(FLinearColor::White);
	ProgressBar->SetWidgetStyle(Meter);
	ProgressBar->SetBarFillStyle(EProgressBarFillStyle::Scale);
	ProgressBar->SetPercent(0.f);
	ProgressBar->SetFillColorAndOpacity(FLinearColor(0.1f, 0.75f, 0.45f, 1.f));
	UVerticalBoxSlot* ProgressSlot = Content->AddChildToVerticalBox(ProgressBar);
	ProgressSlot->SetPadding(FMargin(0.f, 12.f));

	TelemetryText = AddLabel(WidgetTree, Content, TEXT("Waiting for sensor..."), 13);
	TelemetryText->SetJustification(ETextJustify::Left);
	StateText = AddLabel(WidgetTree, Content, TEXT(""), 13);
	StateText->SetJustification(ETextJustify::Left);
	StateText->SetColorAndOpacity(FSlateColor(FLinearColor(.38f,1.f,.82f)));
	TelemetryText->SetColorAndOpacity(FSlateColor(FLinearColor(.56f,.73f,1.f)));
	UTextBlock* Footer = AddLabel(WidgetTree, Content, TEXT("M  /  RETURN TO ARCADE"), 12, true);
	if (TelemetryPlatform.IsValid() && TelemetryPlatform->IsKeyboardSim())
	{
		Footer->SetText(FText::FromString(TEXT("M   Arcade     Shift   Fine tilt")));
		ControlsHelp = AddLabel(WidgetTree, Content,
			TEXT("WASD / Arrows   Tilt\nShift   Fine control\nQ E   Yaw     R   Center\nH   Pulse     G   Skin response\nB   Bio on/off     Hold X   Drop"), 11);
		ControlsHelp->SetJustification(ETextJustify::Left);
		ControlsHelp->SetVisibility(ESlateVisibility::Collapsed);
	}
	Footer->SetJustification(ETextJustify::Left);
	Footer->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.8f, 1.f, 1.f)));
}

void UAliveGameHubWidget::ResetGameState()
{
	bSignal = false;
	bOnTarget = false;
	CurrentYaw = 0.f;
	HeadingTarget = 0.f;
	HighlightPad = 0;
	BeatFlash = 0.f;
	GameTimeSeconds = 0.f;
	StageTimeSeconds = 0.f;
	Progress = 0.f;
	YawBaseline = 0.f;
	StageIndex = 0;
	Score = 0;
	CurrentStress = 0.f;
	bHelp = false;
	bGameFinished = false;
	TelemetryPlatform.Reset();
	Runner = {};
	Basin = {};
	Dial = {};
	StepRemainder = 0.;
	ToolPhase = BombElapsed = 0.f;
	bNeedYaw = true;
}

void UAliveGameHubWidget::FindTelemetryPlatform()
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
		{
			TelemetryPlatform = *It;
			bNeedYaw = true;
			return;
		}
	}
}

void UAliveGameHubWidget::EnterGame(EAliveDraftGame NewGame)
{
	ResetGameState();
	ActiveGame = NewGame;
	FindTelemetryPlatform();

	switch (NewGame)
	{
	case EAliveDraftGame::Mosslight:
		BuildGameScreen(TEXT("MOSSLIGHT"), TEXT("Roll right to run. Pitch up to jump, then level to rearm. Reach the beacon. GSR helps charge your shield."));
		break;
	case EAliveDraftGame::HeadingGates:
		BuildGameScreen(TEXT("HEADING GATES"), TEXT("Turn to each yaw heading and hold it steady for one second."));
		break;
	case EAliveDraftGame::PrecisionSurgeon:
		BuildGameScreen(TEXT("PRECISION SURGEON"), TEXT("Touch the ball with the blade tip. Keep it green to build progress."));
		break;
	case EAliveDraftGame::TiltRhythm:
		BuildGameScreen(TEXT("TILT RHYTHM"), TEXT("Tilt toward each lit arrow. Aim for eight hits."));
		break;
	case EAliveDraftGame::BombDefusal:
		BuildGameScreen(TEXT("BOMB DEFUSAL"), TEXT("Complete four locks before time runs out. Keep the needle in the lit zone."));
		break;
	default:
		return;
	}

	if (AAlivePlayerController* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
	{
		Controller->StartNativeMiniGame(static_cast<int32>(NewGame));
	}
}

void UAliveGameHubWidget::ShowMenuAndReset()
{
	ResetGameState();
	BuildMenu();
}

void UAliveGameHubWidget::ToggleHelp()
{
	if (ControlsHelp)
	{
		bHelp = !bHelp;
		ControlsHelp->SetVisibility(bHelp ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
}

void UAliveGameHubWidget::StartMosslight()
{
	EnterGame(EAliveDraftGame::Mosslight);
}

void UAliveGameHubWidget::StartBalanceBasin()
{
	ResetGameState();
	ActiveGame = EAliveDraftGame::BalanceBasin;
	FindTelemetryPlatform();
	BuildGameScreen(TEXT("BALANCE BASIN"), FString::Printf(
		TEXT("Collect five seconds inside the mint circle. Each visit counts. Radius %.0f cm."), ATiltPlatformActorBase::GoalRadiusCm));
	if (AAlivePlayerController* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
	{
		Controller->StartBalanceGame();
	}
}

void UAliveGameHubWidget::StartHeadingGates()
{
	EnterGame(EAliveDraftGame::HeadingGates);
}

void UAliveGameHubWidget::StartPrecisionSurgeon()
{
	EnterGame(EAliveDraftGame::PrecisionSurgeon);
}

void UAliveGameHubWidget::StartTiltRhythm()
{
	EnterGame(EAliveDraftGame::TiltRhythm);
}

void UAliveGameHubWidget::StartBombDefusal()
{
	EnterGame(EAliveDraftGame::BombDefusal);
}

FReply UAliveGameHubWidget::NativeOnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (ActiveGame == EAliveDraftGame::Menu && !Cards.IsEmpty())
	{
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Escape && !InKeyEvent.IsRepeat() && GetWorld() && GetWorld()->WorldType == EWorldType::Game)
		{
			UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
			return FReply::Handled();
		}
		const int32 Direction = (Key == EKeys::Up || Key == EKeys::W) ? -1
			: (Key == EKeys::Down || Key == EKeys::S) ? 1 : 0;
		if (Direction)
		{
			Selection = (Selection + Direction + Cards.Num()) % Cards.Num();
			return FReply::Handled();
		}
		if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
		{
			Cards[Selection]->OnClicked.Broadcast();
			return FReply::Handled();
		}
	}
	if ((InKeyEvent.GetKey() == EKeys::M || InKeyEvent.GetKey() == EKeys::Escape)
		&& ActiveGame != EAliveDraftGame::Menu)
	{
		if (AAlivePlayerController* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
		{
			Controller->ShowGameHub();
		}
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(MyGeometry, InKeyEvent);
}

void UAliveGameHubWidget::SetTelemetry(float Roll, float Pitch, float Yaw)
{
	const auto& Input = TelemetryPlatform->Adaptive;
	const auto& Frame = Input.sample;
	CurrentStress = Input.load;
	const FString HR = Frame.hr_valid ? FString::Printf(TEXT("%.0f bpm"), Frame.hr_bpm) : TEXT("--");
	const FString GSR = Frame.gsr_valid ? FString::Printf(TEXT("%.2f"), Frame.gsr_conductance) : TEXT("--");
	const FString Load = Input.available ? FString::Printf(TEXT("%.0f%%"), CurrentStress * 100.f)
		: (Frame.hr_valid && Frame.gsr_valid && !Input.calibration.IsCalibrated() ? TEXT("Baseline") : TEXT("--"));
	InputSource = TelemetryPlatform->IsKeyboardSim() ? TEXT("KEYBOARD SIM")
		: (TelemetryPlatform->IsA<AFinalDemoActor>() ? TEXT("MQTT") : TEXT("UDP"));
	TelemetryText->SetText(FText::FromString(FString::Printf(
		TEXT("Roll  %+.1f    Pitch  %+.1f\nYaw  %+.1f\nHR  %s    GSR  %s\nAdaptive load   %s"),
		Roll, Pitch, Yaw, *HR, *GSR, *Load)));
}

void UAliveGameHubWidget::FinishGame(const FString& Message)
{
	bGameFinished = true;
	Progress = 1.f;
	if (ProgressBar)
	{
		ProgressBar->SetPercent(1.f);
	}
	if (ObjectiveText)
	{
		ObjectiveText->SetText(FText::FromString(TEXT("ROUND COMPLETE")));
	}
	if (StateText)
	{
		StateText->SetText(FText::FromString(Message + TEXT("  Press M to return.")));
	}
}

void UAliveGameHubWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	PreviewTime += InDeltaTime;
	if (ActiveGame == EAliveDraftGame::Menu)
	{
		const int32 Hover = Cards.IndexOfByPredicate([](const auto& Card) { return Card->IsHovered(); });
		if (Hover != HoveredCard && Hover != INDEX_NONE) Selection = Hover;
		HoveredCard = Hover;
		return;
	}
	if (bGameFinished)
	{
		return;
	}

	if (!TelemetryPlatform.IsValid())
	{
		FindTelemetryPlatform();
	}
	if (!TelemetryPlatform.IsValid() || !TelemetryPlatform->bInputFresh)
	{
		bSignal = false;
		bNeedYaw = true;
		TelemetryText->SetText(FText::FromString(TEXT("INPUT PAUSED   /   No fresh frame")));
		if (ActiveGame != EAliveDraftGame::TiltRhythm) StageTimeSeconds = 0.f;
		bOnTarget = false;
		if (ActiveGame == EAliveDraftGame::BombDefusal)
		{
			Dial = {};
			Progress = StageIndex / 4.f;
			ProgressBar->SetPercent(Progress);
		}
		if (StateText)
		{
			StateText->SetText(FText::FromString(bKeyboardSource ? TEXT("Release all simulator keys to resume.") : TEXT("Check the sensor and connection.")));
		}
		return;
	}

	const float Roll = TelemetryPlatform->LastRollDeg;
	const float Pitch = TelemetryPlatform->LastPitchDeg;
	const float Yaw = TelemetryPlatform->LastYawDeg;
	if (bNeedYaw)
	{
		YawBaseline = Yaw;
		bNeedYaw = false;
	}
	bSignal = true;
	CurrentYaw = FMath::UnwindDegrees(Yaw - YawBaseline);
	InDeltaTime = FMath::Min(InDeltaTime, 0.1f);
	GameTimeSeconds += InDeltaTime;
	SetTelemetry(Roll, Pitch, Yaw);

	switch (ActiveGame)
	{
	case EAliveDraftGame::Mosslight:
	{
		const auto& Input = TelemetryPlatform->Adaptive;
		const auto& Base = Input.calibration.GsrBaseline();
		const bool bValid = Input.sample.gsr_valid && Base.valid;
		const float Rise = bValid ? Input.sample.gsr_conductance - static_cast<float>(Base.mean) : 0.f;
		StepRemainder += InDeltaTime;
		while (StepRemainder >= 0.01)
		{
			Runner.Step(Roll, Pitch, Rise, bValid);
			StepRemainder -= 0.01;
		}
		ProgressBar->SetPercent(Runner.x / Runner.Finish);
		ObjectiveText->SetText(FText::FromString(FString::Printf(TEXT("BEACON   %.0f%%   /   %d shards"),
			100.f * Runner.x / Runner.Finish, Runner.shards)));
		const FString Change = bValid ? FString::Printf(TEXT("GSR change  %+.2f"), Rise)
			: (Input.sample.gsr_valid ? TEXT("Calibrating GSR") : TEXT("GSR unavailable"));
		StateText->SetText(FText::FromString(FString::Printf(
			TEXT("HP %d    Shield %.0f%%\nSpeed  %.0f px/s\n%s\nRecharge  %.1f%% per second"),
			Runner.health, Runner.shield * 100.f, FMath::Abs(Runner.vx), *Change,
			100.f * alive::Runner::RechargeRate(Rise, bValid))));
		if (Runner.Done())
		{
			bGameFinished = true;
			ObjectiveText->SetText(FText::FromString(Runner.health > 0 ? TEXT("BEACON REACHED") : TEXT("LIGHT LOST   /   M to retry")));
		}
		break;
	}
	case EAliveDraftGame::BalanceBasin:
		if (const APawn* Ball = GetOwningPlayerPawn())
		{
			// Measure in the tilted plane, using centimetres rather than scaled mesh units.
			const FVector Local = TelemetryPlatform->VisualMesh->GetComponentTransform()
				.InverseTransformPositionNoScale(Ball->GetActorLocation());
			UpdateBalanceBasin(InDeltaTime, Local.Size2D());
		}
		break;
	case EAliveDraftGame::HeadingGates:
		UpdateHeadingGates(InDeltaTime, Roll, Pitch, Yaw);
		break;
	case EAliveDraftGame::PrecisionSurgeon:
		UpdatePrecisionSurgeon(InDeltaTime, Roll, Pitch, Yaw);
		break;
	case EAliveDraftGame::TiltRhythm:
		UpdateTiltRhythm(InDeltaTime, Roll, Pitch, Yaw);
		break;
	case EAliveDraftGame::BombDefusal:
		UpdateBombDefusal(InDeltaTime, Roll, Pitch, Yaw);
		break;
	default:
		break;
	}

}

void UAliveGameHubWidget::UpdateBalanceBasin(float DeltaTime, double Radius)
{
	bOnTarget = Radius <= ATiltPlatformActorBase::GoalRadiusCm;
	Basin.Step(DeltaTime, bOnTarget);
	Progress = Basin.Fraction();
	ProgressBar->SetPercent(Progress);
	const double Shown = FMath::FloorToDouble(Basin.seconds * 10.) / 10.;
	ObjectiveText->SetText(FText::FromString(FString::Printf(
		TEXT("COLLECTED   %.1f / %.0f s"), Shown, alive::BasinScore::GoalSeconds)));
	const TCHAR* Status = bOnTarget ? TEXT("ADDING TIME") : Basin.seconds > 0. ? TEXT("TIME SAVED") : TEXT("OUTSIDE");
	StateText->SetText(FText::FromString(FString::Printf(TEXT("%s    %.0f cm"), Status, Radius)));
	if (Basin.Complete()) FinishGame(TEXT("Five seconds collected."));
}

void UAliveGameHubWidget::UpdateHeadingGates(float DeltaTime, float Roll, float Pitch, float Yaw)
{
	(void)Roll;
	(void)Pitch;
	static constexpr float Targets[] = {-20.f, 20.f, -10.f, 10.f, 0.f};
	const int32 TargetCount = UE_ARRAY_COUNT(Targets);
	if (StageIndex >= TargetCount)
	{
		FinishGame(TEXT("All heading gates cleared."));
		return;
	}

	const float RelativeYaw = FMath::UnwindDegrees(Yaw - YawBaseline);
	const float Tolerance = 6.f - 2.f * CurrentStress;
	const float Error = FMath::Abs(FMath::UnwindDegrees(RelativeYaw - Targets[StageIndex]));
	StageTimeSeconds = Error <= Tolerance
		? StageTimeSeconds + DeltaTime
		: 0.f;
	if (StageTimeSeconds >= 1.f)
	{
		StageIndex++;
		StageTimeSeconds = 0.f;
		if (StageIndex == TargetCount)
		{
			FinishGame(TEXT("All heading gates cleared."));
			return;
		}
	}

	HeadingTarget = Targets[FMath::Min(StageIndex, TargetCount - 1)];
	bOnTarget = StageTimeSeconds > 0;
	Progress = FMath::Clamp((StageIndex + StageTimeSeconds) / TargetCount, 0.f, 1.f);
	ProgressBar->SetPercent(Progress);
	ObjectiveText->SetText(FText::FromString(FString::Printf(
		TEXT("GATE %d/%d  |  TARGET YAW %+.0f"), FMath::Min(StageIndex + 1, TargetCount), TargetCount,
		Targets[FMath::Min(StageIndex, TargetCount - 1)])));
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("Relative yaw %+.1f   Error %.1f   Tolerance %.1f   Hold %.1f / 1.0 s"),
		RelativeYaw, Error, Tolerance, StageTimeSeconds)));
}

void UAliveGameHubWidget::UpdatePrecisionSurgeon(float DeltaTime, float Roll, float Pitch, float Yaw)
{
	const float TargetSpeed = 0.65f + 0.5f * CurrentStress;
	const float SafeRadius = 4.f - 1.5f * CurrentStress;
	ToolPhase += DeltaTime * TargetSpeed;
	const float TargetRoll = 5.f * FMath::Sin(ToolPhase);
	const float TargetPitch = 4.f * FMath::Cos(ToolPhase * 0.77f);
	// All targets plus their widest hit radius fit within this range.
	const FVector2D Aim(FMath::Clamp(Roll, -14.f, 14.f), FMath::Clamp(Pitch, -14.f, 14.f));
	const FVector2D Target(TargetRoll, TargetPitch);
	if (auto* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
	{
		Controller->UpdateSurgeon(Aim, Target, SafeRadius, FMath::UnwindDegrees(Yaw - YawBaseline));
	}
	const double Error = (Aim - Target).Size();
	const bool bSafe = Error <= SafeRadius;
	bOnTarget = bSafe;
	Progress = bSafe
		? FMath::Min(1.f, Progress + DeltaTime / 12.f)
		: FMath::Max(0.f, Progress - DeltaTime * 0.025f);
	ProgressBar->SetPercent(Progress);

	ObjectiveText->SetText(FText::FromString(FString::Printf(
		TEXT("AIM   R %+.1f    P %+.1f"), TargetRoll, TargetPitch)));
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("%s   Distance %.1f / %.1f   Procedure %.0f%%"),
		bSafe ? TEXT("ON TARGET") : TEXT("OFF TARGET"), Error, SafeRadius, Progress * 100.f)));
	if (Progress >= 1.f)
	{
		FinishGame(TEXT("Procedure completed with stable instrument control."));
	}
}

void UAliveGameHubWidget::UpdateTiltRhythm(float DeltaTime, float Roll, float Pitch, float Yaw)
{
	(void)Yaw;
	static constexpr int32 Sequence[] = {0, 1, 2, 3, 1, 0, 3, 2};
	static const TCHAR* Names[] = {TEXT("TILT LEFT"), TEXT("TILT RIGHT"), TEXT("TILT FORWARD"), TEXT("TILT BACK")};
	const int32 BeatCount = UE_ARRAY_COUNT(Sequence);
	if (StageIndex >= BeatCount)
	{
		FinishGame(FString::Printf(TEXT("You matched %d of %d beats."), Score, BeatCount));
		return;
	}

	const int32 Direction = Sequence[StageIndex];
	const float BeatWindow = 3.f - CurrentStress;
	const bool bMatched = (Direction == 0 && Roll <= -8.f)
		|| (Direction == 1 && Roll >= 8.f)
		|| (Direction == 2 && Pitch >= 8.f)
		|| (Direction == 3 && Pitch <= -8.f);
	StageTimeSeconds += DeltaTime;
	BeatFlash = FMath::Max(0.f, BeatFlash - DeltaTime);
	if (bMatched)
	{
		BeatFlash = .32f;
		bOnTarget = true;
		Score++;
		StageIndex++;
		StageTimeSeconds = 0.f;
	}
	else if (StageTimeSeconds >= BeatWindow)
	{
		BeatFlash = .32f;
		bOnTarget = false;
		StageIndex++;
		StageTimeSeconds = 0.f;
	}

	if (StageIndex == BeatCount)
	{
		FinishGame(FString::Printf(TEXT("You matched %d of %d beats."), Score, BeatCount));
		return;
	}
	HighlightPad = Sequence[StageIndex];
	Progress = FMath::Clamp(static_cast<float>(StageIndex) / BeatCount, 0.f, 1.f);
	ProgressBar->SetPercent(Progress);
	ObjectiveText->SetText(FText::FromString(FString::Printf(
		TEXT("BEAT %d/%d  |  %s"), StageIndex + 1, BeatCount, Names[HighlightPad])));
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("Score %d / 8     Beat %.1f / %.1f s"),
		Score, StageTimeSeconds, BeatWindow)));
}

void UAliveGameHubWidget::UpdateBombDefusal(float DeltaTime, float Roll, float Pitch, float Yaw)
{
	const float TotalTime = 30.f;
	BombElapsed += DeltaTime * (1.f + 0.5f * CurrentStress);
	const float Remaining = FMath::Max(0.f, TotalTime - BombElapsed);
	if (Remaining <= 0.f)
	{
		bGameFinished = true;
		ObjectiveText->SetText(FText::FromString(TEXT("SIMULATION FAILED")));
		StateText->SetText(FText::FromString(TEXT("Timer expired. Press M and re-enter to try again.")));
		return;
	}

	const float RelativeYaw = FMath::UnwindDegrees(Yaw - YawBaseline);
	const float HoldScale = 1.f + 0.5f * CurrentStress;
	const float LevelTolerance = 4.f - 1.5f * CurrentStress;
	bool bConditionMet = false;
	float RequiredHold = 0.3f * HoldScale;
	FString Objective;
	switch (StageIndex)
	{
	case 0:
		if (auto* Sim = Cast<AImuVisualizerActor>(TelemetryPlatform.Get()))
		{
			Sim->SetKeyboardYawStop(FMath::UnwindDegrees(YawBaseline + alive::DefusalDial::Center));
		}
		Objective = FString::Printf(TEXT("YAW   +%.0f to +%.0f deg"), alive::DefusalDial::Low, alive::DefusalDial::High);
		bConditionMet = Dial.Step(RelativeYaw, DeltaTime);
		RequiredHold = .8f * HoldScale;
		break;
	case 1:
		Objective = TEXT("STEP 2: HOLD DEVICE LEVEL");
		bConditionMet = FMath::Abs(Roll) <= LevelTolerance && FMath::Abs(Pitch) <= LevelTolerance;
		RequiredHold = 1.5f * HoldScale;
		break;
	case 2:
		Objective = TEXT("STEP 3: TILT LEFT TO CUT BLUE WIRE");
		bConditionMet = Roll <= -8.f;
		break;
	default:
		Objective = TEXT("STEP 4: TILT FORWARD TO DISARM");
		bConditionMet = Pitch >= 8.f;
		break;
	}

	bOnTarget = bConditionMet;
	StageTimeSeconds = StageIndex == 0 ? Dial.held : (bConditionMet ? StageTimeSeconds + DeltaTime : 0.f);
	if (bConditionMet && StageTimeSeconds >= RequiredHold)
	{
		StageIndex++;
		StageTimeSeconds = 0.f;
		if (StageIndex >= 4)
		{
			FinishGame(FString::Printf(TEXT("Bomb disarmed with %.1f seconds remaining."), Remaining));
			return;
		}
	}

	Progress = FMath::Clamp((StageIndex + StageTimeSeconds / RequiredHold) / 4.f, 0.f, 1.f);
	ProgressBar->SetPercent(Progress);
	ObjectiveText->SetText(FText::FromString(Objective));
	const FString Feedback = StageIndex == 0
		? FString::Printf(TEXT("Relative yaw  %+.1f deg\nHold  %.1f / %.1f s"), RelativeYaw, StageTimeSeconds, RequiredHold)
		: FString::Printf(TEXT("Stage %d/4     Hold %.1f / %.1f s"), StageIndex+1, StageTimeSeconds, RequiredHold);
	StateText->SetText(FText::FromString(Feedback));
}