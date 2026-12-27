#include "AliveGameHubWidget.h"

#include "AlivePlayerController.h"
#include "FinalDemoActor.h"
#include "TiltPlatformActorBase.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"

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
	Slot->SetPadding(FMargin(0.f, 4.f));
	return Label;
}

UButton* AddGameCard(UWidgetTree* Tree, UVerticalBox* Parent, const FString& Title,
	const FString& Subtitle, const FString& Glyph, const FLinearColor& Accent)
{
	UButton* Button = Tree->ConstructWidget<UButton>();
	Button->SetBackgroundColor(FLinearColor(0.04f, 0.09f, 0.15f, 1.f));

	UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>();
	Button->AddChild(Row);

	USizeBox* IconSize = Tree->ConstructWidget<USizeBox>();
	IconSize->SetWidthOverride(76.f);
	IconSize->SetHeightOverride(64.f);
	UBorder* IconBackground = Tree->ConstructWidget<UBorder>();
	IconBackground->SetBrushColor(Accent);
	IconBackground->SetPadding(FMargin(8.f));
	IconSize->AddChild(IconBackground);
	UTextBlock* Icon = Tree->ConstructWidget<UTextBlock>();
	Icon->SetText(FText::FromString(Glyph));
	Icon->SetJustification(ETextJustify::Center);
	Icon->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 30));
	Icon->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	IconBackground->SetContent(Icon);
	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(IconSize);
	IconSlot->SetPadding(FMargin(8.f, 7.f, 16.f, 7.f));
	IconSlot->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Copy = Tree->ConstructWidget<UVerticalBox>();
	UTextBlock* TitleText = Tree->ConstructWidget<UTextBlock>();
	TitleText->SetText(FText::FromString(Title));
	FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 23);
	TitleFont.LetterSpacing = 45;
	TitleText->SetFont(TitleFont);
	TitleText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	Copy->AddChildToVerticalBox(TitleText);
	UTextBlock* SubtitleText = Tree->ConstructWidget<UTextBlock>();
	SubtitleText->SetText(FText::FromString(Subtitle));
	SubtitleText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15));
	SubtitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.72f, 0.85f, 1.f)));
	Copy->AddChildToVerticalBox(SubtitleText);
	UHorizontalBoxSlot* CopySlot = Row->AddChildToHorizontalBox(Copy);
	CopySlot->SetPadding(FMargin(0.f, 11.f, 18.f, 8.f));
	CopySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	CopySlot->SetVerticalAlignment(VAlign_Center);

	UVerticalBoxSlot* Slot = Parent->AddChildToVerticalBox(Button);
	Slot->SetPadding(FMargin(0.f, 5.f));
	return Button;
}
}

void UAliveGameHubWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;

	Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(FLinearColor(0.012f, 0.035f, 0.065f, 0.985f));
	Panel->SetPadding(FMargin(52.f, 38.f));
	PanelSlot = Root->AddChildToOverlay(Panel);
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Center);

	Content = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Content);
	BuildMenu();
}

void UAliveGameHubWidget::BuildMenu()
{
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Center);
	PanelSlot->SetPadding(FMargin(0.f));
	Panel->SetPadding(FMargin(52.f, 38.f));
	Content->ClearChildren();
	ActiveGame = EAliveDraftGame::Menu;
	ObjectiveText = nullptr;
	TelemetryText = nullptr;
	StateText = nullptr;
	ProgressBar = nullptr;

	UTextBlock* Eyebrow = AddLabel(WidgetTree, Content, TEXT("BIOMETRIC PLAY LAB"), 14, true);
	Eyebrow->SetColorAndOpacity(FSlateColor(FLinearColor(0.2f, 0.8f, 1.f, 1.f)));
	AddLabel(WidgetTree, Content, TEXT("ALIVE MOTION ARCADE"), 38, true);
	AddLabel(WidgetTree, Content, TEXT("Choose a live motion-control experiment"), 17);

	USpacer* Spacer = WidgetTree->ConstructWidget<USpacer>();
	Spacer->SetSize(FVector2D(700.f, 18.f));
	Content->AddChildToVerticalBox(Spacer);

	UButton* BalanceButton = AddGameCard(WidgetTree, Content,
		TEXT("BALANCE BASIN"), TEXT("ROLL + PITCH  /  PHYSICS"), TEXT("O"), FLinearColor(0.05f, 0.55f, 0.85f, 1.f));
	BalanceButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartBalanceBasin);
	UButton* HeadingButton = AddGameCard(WidgetTree, Content,
		TEXT("HEADING GATES"), TEXT("YAW  /  ORIENTATION"), TEXT("N"), FLinearColor(0.25f, 0.45f, 0.95f, 1.f));
	HeadingButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartHeadingGates);
	UButton* SurgeonButton = AddGameCard(WidgetTree, Content,
		TEXT("PRECISION SURGEON"), TEXT("STEADINESS  /  SCALPEL"), TEXT("/"), FLinearColor(0.05f, 0.7f, 0.5f, 1.f));
	SurgeonButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartPrecisionSurgeon);
	UButton* RhythmButton = AddGameCard(WidgetTree, Content,
		TEXT("TILT RHYTHM"), TEXT("ROLL + PITCH  /  TIMING"), TEXT("||"), FLinearColor(0.75f, 0.25f, 0.85f, 1.f));
	RhythmButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartTiltRhythm);
	UButton* BombButton = AddGameCard(WidgetTree, Content,
		TEXT("BOMB DEFUSAL"), TEXT("COMBINED MOTION  /  TIMER"), TEXT("!"), FLinearColor(0.9f, 0.25f, 0.2f, 1.f));
	BombButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartBombDefusal);

	UTextBlock* Footer = AddLabel(WidgetTree, Content, TEXT("M  /  RETURN TO ARCADE"), 14, true);
	Footer->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.8f, 1.f, 1.f)));
}

void UAliveGameHubWidget::BuildGameScreen(const FString& Title, const FString& Instructions)
{
	PanelSlot->SetHorizontalAlignment(HAlign_Right);
	PanelSlot->SetVerticalAlignment(VAlign_Fill);
	PanelSlot->SetPadding(FMargin(0.f, 24.f, 24.f, 24.f));
	Panel->SetPadding(FMargin(28.f, 32.f));
	Content->ClearChildren();

	USpacer* WidthGuide = WidgetTree->ConstructWidget<USpacer>();
	WidthGuide->SetSize(FVector2D(420.f, 8.f));
	Content->AddChildToVerticalBox(WidthGuide);

	UTextBlock* TitleText = AddLabel(WidgetTree, Content, Title, 30, true);
	TitleText->SetJustification(ETextJustify::Left);
	UTextBlock* InstructionsText = AddLabel(WidgetTree, Content, Instructions, 16);
	InstructionsText->SetJustification(ETextJustify::Left);
	InstructionsText->SetColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.f, 1.f)));

	ObjectiveText = AddLabel(WidgetTree, Content, TEXT("Preparing challenge..."), 22, true);
	ObjectiveText->SetJustification(ETextJustify::Left);
	ProgressBar = WidgetTree->ConstructWidget<UProgressBar>();
	ProgressBar->SetPercent(0.f);
	ProgressBar->SetFillColorAndOpacity(FLinearColor(0.1f, 0.75f, 0.45f, 1.f));
	UVerticalBoxSlot* ProgressSlot = Content->AddChildToVerticalBox(ProgressBar);
	ProgressSlot->SetPadding(FMargin(0.f, 12.f));

	TelemetryText = AddLabel(WidgetTree, Content, TEXT("Waiting for sensor..."), 16);
	TelemetryText->SetJustification(ETextJustify::Left);
	StateText = AddLabel(WidgetTree, Content, TEXT(""), 17);
	StateText->SetJustification(ETextJustify::Left);
	UTextBlock* Footer = AddLabel(WidgetTree, Content, TEXT("M  /  RETURN TO ARCADE"), 14, true);
	Footer->SetJustification(ETextJustify::Left);
	Footer->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.8f, 1.f, 1.f)));
}

void UAliveGameHubWidget::ResetGameState()
{
	GameTimeSeconds = 0.f;
	StageTimeSeconds = 0.f;
	Progress = 0.f;
	YawBaseline = 0.f;
	StageIndex = 0;
	Score = 0;
	CurrentStress = 0.f;
	bStressDataValid = false;
	bGameFinished = false;
	TelemetryPlatform.Reset();
	LiveTelemetry.Reset();
}

void UAliveGameHubWidget::FindTelemetryPlatform()
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ATiltPlatformActorBase> It(World); It; ++It)
		{
			TelemetryPlatform = *It;
			LiveTelemetry = Cast<AFinalDemoActor>(*It);
			YawBaseline = It->LastYawDeg;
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
	case EAliveDraftGame::HeadingGates:
		BuildGameScreen(TEXT("HEADING GATES"), TEXT("Turn to each yaw heading and hold it steady for one second."));
		break;
	case EAliveDraftGame::PrecisionSurgeon:
		BuildGameScreen(TEXT("PRECISION SURGEON"), TEXT("Guide the virtual instrument along a moving target without touching tissue."));
		break;
	case EAliveDraftGame::TiltRhythm:
		BuildGameScreen(TEXT("TILT RHYTHM"), TEXT("Match eight roll and pitch prompts before each beat expires."));
		break;
	case EAliveDraftGame::BombDefusal:
		BuildGameScreen(TEXT("BOMB DEFUSAL"), TEXT("Complete the motion sequence before the thirty-second timer reaches zero."));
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

void UAliveGameHubWidget::StartBalanceBasin()
{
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
	FString HeartRate = TEXT("--");
	FString Conductance = TEXT("--");
	CurrentStress = 0.f;
	bStressDataValid = false;

	if (LiveTelemetry.IsValid())
	{
		const FAliveBiometricFrame& Frame = LiveTelemetry->LastFrame;
		if (Frame.bHrValid)
		{
			HeartRate = FString::Printf(TEXT("%.0f"), Frame.HrBpm);
			CurrentStress = FMath::Max(CurrentStress, FMath::Clamp((Frame.HrBpm - 70.f) / 70.f, 0.f, 1.f));
			bStressDataValid = true;
		}
		if (Frame.bGsrValid)
		{
			Conductance = FString::Printf(TEXT("%.2f"), Frame.GsrConductance);
			CurrentStress = FMath::Max(CurrentStress, FMath::Clamp(Frame.GsrConductance, 0.f, 1.f));
			bStressDataValid = true;
		}
	}

	if (TelemetryText)
	{
		const FString AdaptiveLoad = bStressDataValid
			? FString::Printf(TEXT("%.0f%%"), CurrentStress * 100.f)
			: TEXT("--");
		TelemetryText->SetText(FText::FromString(FString::Printf(
			TEXT("ROLL %+.1f   PITCH %+.1f   YAW %+.1f\nHR %s BPM   GSR %s   ADAPTIVE LOAD %s"),
			Roll, Pitch, Yaw, *HeartRate, *Conductance, *AdaptiveLoad)));
	}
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
		ObjectiveText->SetText(FText::FromString(TEXT("CHALLENGE COMPLETE")));
	}
	if (StateText)
	{
		StateText->SetText(FText::FromString(Message + TEXT("  Press M to choose another game.")));
	}
}

void UAliveGameHubWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ActiveGame == EAliveDraftGame::Menu || bGameFinished)
	{
		return;
	}

	if (!TelemetryPlatform.IsValid())
	{
		FindTelemetryPlatform();
	}
	if (!TelemetryPlatform.IsValid() || !TelemetryPlatform->bInputFresh)
	{
		if (StateText)
		{
			StateText->SetText(FText::FromString(TEXT("Sensor unavailable. Waiting for fresh IMU frames...")));
		}
		return;
	}

	const float Roll = TelemetryPlatform->LastRollDeg;
	const float Pitch = TelemetryPlatform->LastPitchDeg;
	const float Yaw = TelemetryPlatform->LastYawDeg;
	GameTimeSeconds += InDeltaTime;
	SetTelemetry(Roll, Pitch, Yaw);

	switch (ActiveGame)
	{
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

	if (AAlivePlayerController* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
	{
		Controller->UpdateDraftPreview(
			static_cast<int32>(ActiveGame), StageIndex, Roll, Pitch, Yaw, Progress);
	}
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
		: FMath::Max(0.f, StageTimeSeconds - DeltaTime * 0.5f);
	if (StageTimeSeconds >= 1.f)
	{
		StageIndex++;
		StageTimeSeconds = 0.f;
	}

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
	(void)Yaw;
	const float TargetSpeed = 0.65f + 0.5f * CurrentStress;
	const float SafeRadius = 4.f - 1.5f * CurrentStress;
	const float TargetRoll = 5.f * FMath::Sin(GameTimeSeconds * TargetSpeed);
	const float TargetPitch = 4.f * FMath::Cos(GameTimeSeconds * TargetSpeed * 0.77f);
	const float Error = FVector2D(Roll - TargetRoll, Pitch - TargetPitch).Size();
	const bool bSafe = Error <= SafeRadius;
	Progress = bSafe
		? FMath::Min(1.f, Progress + DeltaTime / 12.f)
		: FMath::Max(0.f, Progress - DeltaTime * 0.025f);
	ProgressBar->SetPercent(Progress);

	ObjectiveText->SetText(FText::FromString(FString::Printf(
		TEXT("TARGET TOOL ANGLE  R %+.1f   P %+.1f"), TargetRoll, TargetPitch)));
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("%s   Distance %.1f / %.1f   Procedure %.0f%%"),
		bSafe ? TEXT("SAFE CORRIDOR") : TEXT("TISSUE CONTACT"), Error, SafeRadius, Progress * 100.f)));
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
		FinishGame(FString::Printf(TEXT("Rhythm sequence finished: %d/%d beats."), Score, BeatCount));
		return;
	}

	const int32 Direction = Sequence[StageIndex];
	const float BeatWindow = 3.f - CurrentStress;
	const bool bMatched = (Direction == 0 && Roll <= -8.f)
		|| (Direction == 1 && Roll >= 8.f)
		|| (Direction == 2 && Pitch >= 8.f)
		|| (Direction == 3 && Pitch <= -8.f);
	StageTimeSeconds += DeltaTime;
	if (bMatched)
	{
		Score++;
		StageIndex++;
		StageTimeSeconds = 0.f;
	}
	else if (StageTimeSeconds >= BeatWindow)
	{
		StageIndex++;
		StageTimeSeconds = 0.f;
	}

	Progress = FMath::Clamp(static_cast<float>(StageIndex) / BeatCount, 0.f, 1.f);
	ProgressBar->SetPercent(Progress);
	ObjectiveText->SetText(FText::FromString(StageIndex < BeatCount
		? FString::Printf(TEXT("BEAT %d/%d  |  %s"), StageIndex + 1, BeatCount, Names[Sequence[StageIndex]])
		: TEXT("SEQUENCE COMPLETE")));
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("Score %d   Beat window %.1f / %.1f s   Adaptive load %.0f%%"),
		Score, StageTimeSeconds, BeatWindow, CurrentStress * 100.f)));
}

void UAliveGameHubWidget::UpdateBombDefusal(float DeltaTime, float Roll, float Pitch, float Yaw)
{
	const float TotalTime = 30.f - 10.f * CurrentStress;
	const float Remaining = FMath::Max(0.f, TotalTime - GameTimeSeconds);
	if (Remaining <= 0.f)
	{
		bGameFinished = true;
		ObjectiveText->SetText(FText::FromString(TEXT("SIMULATION FAILED")));
		StateText->SetText(FText::FromString(TEXT("Timer expired. Press M and re-enter to try again.")));
		return;
	}

	const float RelativeYaw = FMath::UnwindDegrees(Yaw - YawBaseline);
	const float HoldScale = 1.f + 0.5f * CurrentStress;
	const float DialTolerance = 5.f - 2.f * CurrentStress;
	const float LevelTolerance = 4.f - 1.5f * CurrentStress;
	bool bConditionMet = false;
	float RequiredHold = 0.3f * HoldScale;
	FString Objective;
	switch (StageIndex)
	{
	case 0:
		Objective = TEXT("STEP 1: ALIGN DETONATOR DIAL TO +15 YAW");
		bConditionMet = FMath::Abs(RelativeYaw - 15.f) <= DialTolerance;
		RequiredHold = 1.f * HoldScale;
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

	StageTimeSeconds = bConditionMet
		? StageTimeSeconds + DeltaTime
		: FMath::Max(0.f, StageTimeSeconds - DeltaTime * 0.5f);
	if (StageTimeSeconds >= RequiredHold)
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
	StateText->SetText(FText::FromString(FString::Printf(
		TEXT("TIMER %04.1f / %.1f s   Stage %d/4   Hold %.1f / %.1f s   Load %.0f%%"),
		Remaining, TotalTime, StageIndex + 1, StageTimeSeconds, RequiredHold, CurrentStress * 100.f)));
}