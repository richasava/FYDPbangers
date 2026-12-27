#include "AliveGameHubWidget.h"

#include "AlivePlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

namespace
{
UTextBlock* AddLabel(UWidgetTree* Tree, UVerticalBox* Parent, const FString& Text, int32 Size)
{
	UTextBlock* Label = Tree->ConstructWidget<UTextBlock>();
	Label->SetText(FText::FromString(Text));
	Label->SetJustification(ETextJustify::Center);
	FSlateFontInfo Font = Label->GetFont();
	Font.Size = Size;
	Label->SetFont(Font);
	Parent->AddChildToVerticalBox(Label);
	return Label;
}

UButton* AddGameButton(UWidgetTree* Tree, UVerticalBox* Parent, const FString& Text)
{
	UButton* Button = Tree->ConstructWidget<UButton>();
	Button->SetBackgroundColor(FLinearColor(0.08f, 0.35f, 0.55f, 1.f));
	UTextBlock* Label = Tree->ConstructWidget<UTextBlock>();
	Label->SetText(FText::FromString(Text));
	Label->SetJustification(ETextJustify::Center);
	Label->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	FSlateFontInfo Font = Label->GetFont();
	Font.Size = 22;
	Label->SetFont(Font);
	Button->AddChild(Label);
	UVerticalBoxSlot* Slot = Parent->AddChildToVerticalBox(Button);
	Slot->SetPadding(FMargin(0.f, 5.f));
	Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return Button;
}
}
void UAliveGameHubWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;

	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrushColor(FLinearColor(0.015f, 0.025f, 0.04f, 0.96f));
	Panel->SetPadding(FMargin(44.f, 32.f));
	UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Panel);
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Menu = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Menu);

	AddLabel(WidgetTree, Menu, TEXT("ALIVE MOTION ARCADE"), 36);
	AddLabel(WidgetTree, Menu, TEXT("Hardware-driven mini-game test suite"), 18);

	USpacer* Spacer = WidgetTree->ConstructWidget<USpacer>();
	Spacer->SetSize(FVector2D(500.f, 18.f));
	Menu->AddChildToVerticalBox(Spacer);

	UButton* BalanceButton = AddGameButton(WidgetTree, Menu, TEXT("1  Balance Basin"));
	BalanceButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::StartBalanceBasin);

	UButton* HeadingButton = AddGameButton(WidgetTree, Menu, TEXT("2  Heading Gates  [Coming Soon]"));
	HeadingButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::ShowHeadingGatesPlaceholder);

	UButton* SteadyButton = AddGameButton(WidgetTree, Menu, TEXT("3  Steady Hold  [Coming Soon]"));
	SteadyButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::ShowSteadyHoldPlaceholder);

	UButton* RhythmButton = AddGameButton(WidgetTree, Menu, TEXT("4  Tilt Rhythm  [Coming Soon]"));
	RhythmButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::ShowTiltRhythmPlaceholder);

	UButton* MazeButton = AddGameButton(WidgetTree, Menu, TEXT("5  Motion Maze  [Coming Soon]"));
	MazeButton->OnClicked.AddDynamic(this, &UAliveGameHubWidget::ShowMotionMazePlaceholder);

	StatusText = AddLabel(WidgetTree, Menu, TEXT("Balance Basin uses live roll and pitch. Press Esc to return."), 16);
	StatusText->SetAutoWrapText(true);
	StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.8f, 1.f, 1.f)));
}

void UAliveGameHubWidget::StartBalanceBasin()
{
	if (AAlivePlayerController* Controller = Cast<AAlivePlayerController>(GetOwningPlayer()))
	{
		Controller->StartBalanceGame();
	}
}

void UAliveGameHubWidget::ShowHeadingGatesPlaceholder()
{
	SetStatus(FText::FromString(TEXT("Heading Gates will test controlled yaw turns through timed targets.")));
}

void UAliveGameHubWidget::ShowSteadyHoldPlaceholder()
{
	SetStatus(FText::FromString(TEXT("Steady Hold will score how accurately you maintain an orientation.")));
}

void UAliveGameHubWidget::ShowTiltRhythmPlaceholder()
{
	SetStatus(FText::FromString(TEXT("Tilt Rhythm will test quick roll and pitch responses to visual prompts.")));
}

void UAliveGameHubWidget::ShowMotionMazePlaceholder()
{
	SetStatus(FText::FromString(TEXT("Motion Maze will combine roll, pitch, and yaw in one course.")));
}

void UAliveGameHubWidget::SetStatus(const FText& Message)
{
	if (StatusText)
	{
		StatusText->SetText(Message);
	}
}