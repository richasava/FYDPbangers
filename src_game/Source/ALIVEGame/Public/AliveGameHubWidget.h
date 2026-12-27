#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/AliveRunner.h"
#include "Core/AliveObjectives.h"
#include "AliveGameHubWidget.generated.h"

class ATiltPlatformActorBase;
class UButton;
class UScaleBox;
class UBorder;
class UProgressBar;
class UTextBlock;
class UVerticalBox;

enum class EAliveDraftGame : uint8
{
	Menu,
	HeadingGates,
	PrecisionSurgeon,
	TiltRhythm,
	BombDefusal,
	BalanceBasin,
	Mosslight
};

UCLASS()
class ALIVEGAME_API UAliveGameHubWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowMenuAndReset();
	void ToggleHelp();
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Cull,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const override;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	friend class FAliveArcadeTest;
	UFUNCTION()
	void StartBalanceBasin();

	UFUNCTION()
	void StartHeadingGates();

	UFUNCTION()
	void StartPrecisionSurgeon();

	UFUNCTION()
	void StartTiltRhythm();

	UFUNCTION()
	void StartBombDefusal();

	UFUNCTION()
	void StartMosslight();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UButton>> Cards;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ControlsHelp;

	UPROPERTY(Transient)
	TObjectPtr<UScaleBox> MenuScale;

	int32 Selection = 0;
	int32 HoveredCard = INDEX_NONE;
	bool bKeyboardSource = false;
	alive::Runner Runner;
	alive::BasinScore Basin;
	alive::DefusalDial Dial;
	double StepRemainder = 0;
	float PreviewTime = 0;
	bool bHelp = false;
	void BuildMenu();
	void BuildGameScreen(const FString& Title, const FString& Instructions);
	void EnterGame(EAliveDraftGame NewGame);
	void ResetGameState();
	void FindTelemetryPlatform();
	void UpdateBalanceBasin(float DeltaTime, double Radius);
	void UpdateHeadingGates(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdatePrecisionSurgeon(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdateTiltRhythm(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdateBombDefusal(float DeltaTime, float Roll, float Pitch, float Yaw);
	void FinishGame(const FString& Message);
	void SetTelemetry(float Roll, float Pitch, float Yaw);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Panel;

	FString GameTitle;
	FString InputSource;
	float CurrentYaw = 0.f;
	float HeadingTarget = 0.f;
	float BeatFlash = 0.f;
	bool bOnTarget = false;
	bool bSignal = false;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Content;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ObjectiveText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TelemetryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StateText;

	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> ProgressBar;

	TWeakObjectPtr<ATiltPlatformActorBase> TelemetryPlatform;
	float BombElapsed = 0.f;
	float ToolPhase = 0.f;
	int32 HighlightPad = 0;
	bool bNeedYaw = true;
	EAliveDraftGame ActiveGame = EAliveDraftGame::Menu;
	float GameTimeSeconds = 0.f;
	float StageTimeSeconds = 0.f;
	float Progress = 0.f;
	float YawBaseline = 0.f;
	int32 StageIndex = 0;
	int32 Score = 0;
	float CurrentStress = 0.f;
	bool bGameFinished = false;
};