// Fill out your copyright notice in the Description page of Project Settings.


#include "TwinPanelWidget.h"
#include "Components/Border.h"
#include "TwinPalette.h"
#include "Engine/GameInstance.h"
#include "FactoryStateSubsystem.h"
#include "SelectionSubsystem.h"
#include "TwinSimulationWidget.h"
#include "TwinOrderWidget.h"
#include "TwinChatWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/SizeBox.h"

#include "UObject/ConstructorHelpers.h"

UTwinPanelWidget::UTwinPanelWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	static ConstructorHelpers::FClassFinder<UTwinOrderWidget> Page(TEXT("/Game/UI/Twin/WBP_TwinOrder"));
	OrderClass=Page.Class;
}

void UTwinPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (!GetClass()->GetName().StartsWith(TEXT("WBP_TwinRoot"))) return;
	auto* Canvas = Cast<UCanvasPanel>(WidgetTree->RootWidget);
	if (!Canvas) return;
	if (!LivePage)
	{
		LivePage = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("LivePage"));
		LivePage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		const auto Children = Canvas->GetAllChildren();
		// The first card is the shared status/navigation bar. Keep its original slot.
		for (int32 I=1; I<Children.Num(); ++I)
		{
			auto* Old = Cast<UCanvasPanelSlot>(Children[I]->Slot); if (!Old) continue;
			const FAnchors A=Old->GetAnchors(); const FMargin O=Old->GetOffsets();
			const FVector2D Align=Old->GetAlignment(); const int32 Z=Old->GetZOrder(); const bool Auto=Old->GetAutoSize();
			Children[I]->RemoveFromParent();
            UWidget* Content=Children[I];
            if(Content->GetClass()->GetName().StartsWith(TEXT("WBP_ServerBanner")))
            {
                // Connection state remains in the header and alarm list; remove the duplicate full-width warning ribbon.
                auto* Hidden=WidgetTree->ConstructWidget<USizeBox>();Hidden->AddChild(Content);Hidden->SetVisibility(ESlateVisibility::Collapsed);Content=Hidden;
            }
            auto* S=LivePage->AddChildToCanvas(Content);
			S->SetAnchors(A); S->SetOffsets(O); S->SetAlignment(Align); S->SetZOrder(Z); S->SetAutoSize(Auto);
		}
		auto* L=Canvas->AddChildToCanvas(LivePage); L->SetAnchors(FAnchors(0,0,1,1)); L->SetOffsets(FMargin(0)); L->SetZOrder(1);
		// 상단 UI 뒤를 막는 띠. 카드 배경이 투명해서 3D 공정 배지가 글자 사이로 비치던 것을 가린다.
		// 상태바·공정 칸(ZOrder 1)보다 뒤, 3D 배지보다 앞
		HeaderBackdrop=WidgetTree->ConstructWidget<UBorder>();
		HeaderBackdrop->SetBrush(FSlateRoundedBoxBrush(TwinPalette::SceneBg(),0.f));
		auto* H=Canvas->AddChildToCanvas(HeaderBackdrop); H->SetAnchors(FAnchors(0,0,1,0)); H->SetOffsets(FMargin(0,0,0,172)); H->SetZOrder(0);
		auto* Chat=CreateWidget<UTwinChatWidget>(GetOwningPlayer(),UTwinChatWidget::StaticClass());
		auto* ChatSlot=LivePage->AddChildToCanvas(Chat); ChatSlot->SetZOrder(4);
		Chat->Dock(this,ChatSlot);
		SimulationPage=CreateWidget<UTwinSimulationWidget>(GetOwningPlayer(),UTwinSimulationWidget::StaticClass());
		auto* S=Canvas->AddChildToCanvas(SimulationPage); S->SetAnchors(FAnchors(0,0,1,1)); S->SetOffsets(FMargin(16,76,16,16)); S->SetZOrder(2);
		if(OrderClass)
		{
			OrderPage=CreateWidget<UTwinOrderWidget>(GetOwningPlayer(), OrderClass);
			auto* OrderSlot=Canvas->AddChildToCanvas(OrderPage);
			OrderSlot->SetAnchors(FAnchors(0,0,1,1));
			OrderSlot->SetOffsets(FMargin(0));
			OrderSlot->SetZOrder(-1);
		}
	}
	if(auto* Sim=USimulationSubsystem::Get(this))
	{
		Sim->OnModeChanged.AddUniqueDynamic(this,&UTwinPanelWidget::HandlePageMode);
		HandlePageMode(Sim->GetMode());
	}
}
void UTwinPanelWidget::NativeDestruct()
{
	if(auto* Sim=USimulationSubsystem::Get(this)) Sim->OnModeChanged.RemoveDynamic(this,&UTwinPanelWidget::HandlePageMode);
	Super::NativeDestruct();
}
void UTwinPanelWidget::HandlePageMode(ETwinViewMode Mode)
{
    // Both pages use floating navigation. Keep live process steps without a full-width card background.
    auto ClearHeader=[](UWidget* Candidate)
    {
        if(auto* Card=Cast<UUserWidget>(Candidate);Card && Card->WidgetTree)
            Card->WidgetTree->ForEachWidget([](UWidget* W)
            {
                if(auto* B=Cast<UBorder>(W);B && B->GetName().StartsWith(TEXT("GT25_Card")))
                    B->SetBrush(FSlateRoundedBoxBrush(FLinearColor::Transparent,0.f));
            });
    };
    if(LivePage)
    {
        if(auto* Canvas=Cast<UCanvasPanel>(WidgetTree->RootWidget))ClearHeader(Canvas->GetChildAt(0));
        if(LivePage->GetChildrenCount()>0)ClearHeader(LivePage->GetChildAt(0));
    }
	if(LivePage) LivePage->SetVisibility(Mode==ETwinViewMode::Live?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
	if(HeaderBackdrop) HeaderBackdrop->SetVisibility(Mode==ETwinViewMode::Live?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
	if(OrderPage) OrderPage->SetVisibility(Mode==ETwinViewMode::Order?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
	if(SimulationPage) SimulationPage->SetVisibility(Mode==ETwinViewMode::Simulation?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
}


UFactoryStateSubsystem* UTwinPanelWidget::GetFactoryStore() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UFactoryStateSubsystem>() : nullptr;

}

USelectionSubsystem* UTwinPanelWidget::GetSelection() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<USelectionSubsystem>() : nullptr;
}

FReply UTwinPanelWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
	return FReply::Handled();
}


// GT-25: Blueprint row logic still supplies the background; choose readable foregrounds here.
FSlateColor UTwinPanelWidget::GetStateBadgeTextColor() const
{
	const UBorder* Badge = Cast<UBorder>(GetWidgetFromName(TEXT("StateBadge")));
	if (!Badge) return FSlateColor(TwinPalette::TextSub());
	const FLinearColor Bg = Badge->GetBrushColor();
	if (Bg.Equals(TwinPalette::Accent()) || Bg.Equals(TwinPalette::ErrorBar()) || Bg.GetLuminance() < .15f)
		return FSlateColor(FLinearColor::White);
	if (Bg.Equals(TwinPalette::WarnBg())) return FSlateColor(TwinPalette::WarnText());
	if (Bg.Equals(TwinPalette::Selected())) return FSlateColor(TwinPalette::AccentDeep());
	if (Bg.Equals(TwinPalette::ChipGreyBg()) || Bg.Equals(TwinPalette::StepIdleBg())) return FSlateColor(TwinPalette::TextSub());
	return FSlateColor(TwinPalette::Text());
}

ESlateVisibility UTwinPanelWidget::GetLeftCardVisibility() const
{
	const UWidget* Dock = GetWidgetFromName(TEXT("LeftDock"));
	return Dock && !Dock->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible;
}

ESlateVisibility UTwinPanelWidget::GetRightCardVisibility() const
{
	const UWidget* Dock = GetWidgetFromName(TEXT("RightDock"));
	return Dock && !Dock->IsVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible;
}
