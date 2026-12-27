#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AliveGameHubWidget.generated.h"

class AFinalDemoActor;
class ATiltPlatformActorBase;
class UBorder;
class UOverlaySlot;
class UProgressBar;
class UTextBlock;
class UVerticalBox;

enum class EAliveDraftGame : uint8
{
	Menu,
	HeadingGates,
	PrecisionSurgeon,
	TiltRhythm,
	BombDefusal
};

UCLASS()
class ALIVEGAME_API UAliveGameHubWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowMenuAndReset();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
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

	void BuildMenu();
	void BuildGameScreen(const FString& Title, const FString& Instructions);
	void EnterGame(EAliveDraftGame NewGame);
	void ResetGameState();
	void FindTelemetryPlatform();
	void UpdateHeadingGates(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdatePrecisionSurgeon(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdateTiltRhythm(float DeltaTime, float Roll, float Pitch, float Yaw);
	void UpdateBombDefusal(float DeltaTime, float Roll, float Pitch, float Yaw);
	void FinishGame(const FString& Message);
	void SetTelemetry(float Roll, float Pitch, float Yaw);

	UPROPERTY(Transient)
	TObjectPtr<UBorder> Panel;

	UPROPERTY(Transient)
	TObjectPtr<UOverlaySlot> PanelSlot;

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
	TWeakObjectPtr<AFinalDemoActor> LiveTelemetry;
	EAliveDraftGame ActiveGame = EAliveDraftGame::Menu;
	float GameTimeSeconds = 0.f;
	float StageTimeSeconds = 0.f;
	float Progress = 0.f;
	float YawBaseline = 0.f;
	int32 StageIndex = 0;
	int32 Score = 0;
	float CurrentStress = 0.f;
	bool bStressDataValid = false;
	bool bGameFinished = false;
};