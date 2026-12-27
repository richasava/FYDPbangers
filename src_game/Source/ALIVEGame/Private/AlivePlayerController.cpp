#include "AlivePlayerController.h"

#include "AliveGameHubWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"

void AAlivePlayerController::BeginPlay()
{
	Super::BeginPlay();
	ShowGameHub();
}

void AAlivePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindAction(TEXT("ReturnToHub"), IE_Pressed, this, &AAlivePlayerController::ShowGameHub);
}

void AAlivePlayerController::StartBalanceGame()
{
	if (GameHub)
	{
		GameHub->SetVisibility(ESlateVisibility::Collapsed);
	}

	SetPause(false);
	bShowMouseCursor = false;
	UWidgetBlueprintLibrary::SetInputMode_GameOnly(this);
}

void AAlivePlayerController::StartNativeMiniGame()
{
	SetPause(false);
	bShowMouseCursor = false;
	UWidgetBlueprintLibrary::SetInputMode_GameAndUIEx(
		this, GameHub, EMouseLockMode::DoNotLock, false);
	if (GameHub)
	{
		GameHub->SetKeyboardFocus();
	}
}

void AAlivePlayerController::ShowGameHub()
{
	if (!GameHub)
	{
		GameHub = CreateWidget<UAliveGameHubWidget>(this, UAliveGameHubWidget::StaticClass());
		if (GameHub)
		{
			GameHub->AddToViewport(100);
		}
	}

	if (GameHub)
	{
		GameHub->SetVisibility(ESlateVisibility::Visible);
		GameHub->ShowMenuAndReset();
		GameHub->SetKeyboardFocus();
	}

	bShowMouseCursor = true;
	UWidgetBlueprintLibrary::SetInputMode_UIOnlyEx(this, GameHub, EMouseLockMode::DoNotLock);
	SetPause(true);
}