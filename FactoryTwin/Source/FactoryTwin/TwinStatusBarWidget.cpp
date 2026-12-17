// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinStatusBarWidget.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "FactoryApiSubsystem.h"
#include "TwinViewLibrary.h"
#include "Components/Border.h"
#include "TwinBridgeSubsystem.h"
#include "TwinAlarmSubsystem.h"
#include "TwinPalette.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Brushes/SlateRoundedBoxBrush.h"

#define LOCTEXT_NAMESPACE "TwinStatusBar"

namespace
{
	// 상태바 바탕이 어두워도 밝아도 읽히는 색. 바꾸고 싶으면 여기만
	const FLinearColor LinkOk      = TwinPalette::AccentText();
	const FLinearColor LinkLost    = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("F59E0B")));
	const FLinearColor LinkWaiting = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("94A3B8")));
}

void UTwinStatusBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BuildNavigation();
	if(auto* Sim=USimulationSubsystem::Get(this)) Sim->OnModeChanged.AddUniqueDynamic(this,&UTwinStatusBarWidget::ModeChanged);

	if (UFactoryApiSubsystem* Api = UFactoryApiSubsystem::Get(this))
	{
		Api->OnServerLostChanged.AddUniqueDynamic(this, &UTwinStatusBarWidget::HandleServerLostChanged);
	}
	if (UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this))
	{
		Alarms->OnAlarmsChanged.AddUniqueDynamic(this, &UTwinStatusBarWidget::HandleAlarmsChanged);
	}

	if (UWorld* World = GetWorld())
	{
		// "n초 전"과 시계 때문에 1초마다
		World->GetTimerManager().SetTimer(TickHandle, this, &UTwinStatusBarWidget::HandleTick1s, 1.0f, true);
	}

	RefreshAll();
}

void UTwinStatusBarWidget::NativeDestruct()
{
	if(auto* Sim=USimulationSubsystem::Get(this)) Sim->OnModeChanged.RemoveDynamic(this,&UTwinStatusBarWidget::ModeChanged);
	if (UFactoryApiSubsystem* Api = UFactoryApiSubsystem::Get(this))
	{
		Api->OnServerLostChanged.RemoveDynamic(this, &UTwinStatusBarWidget::HandleServerLostChanged);
	}
	if (UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this))
	{
		Alarms->OnAlarmsChanged.RemoveDynamic(this, &UTwinStatusBarWidget::HandleAlarmsChanged);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TickHandle);
	}
	Super::NativeDestruct();
}

void UTwinStatusBarWidget::RefreshAll()
{
	const auto* Sim=USimulationSubsystem::Get(this);
	if(Sim && Sim->GetMode()==ETwinViewMode::Simulation)
	{
		if(TxtMode) TxtMode->SetText(FText::FromString(TEXT("● SIMULATED")));
		if(TxtLink) {TxtLink->SetText(FText::FromString(TEXT("가상 재생"))); TxtLink->SetColorAndOpacity(TwinPalette::AccentText());}
		if(TxtLastReceive) TxtLastReceive->SetText(FText::FromString(TEXT("현장 데이터 별도 수신 중")));
		if(TxtClock) TxtClock->SetText(FText::FromString(FString::Printf(TEXT("T+%.0f초"),Sim->GetTimeSec())));
		if(TxtRelay) TxtRelay->SetVisibility(ESlateVisibility::Collapsed);
		if(AlarmBadge) AlarmBadge->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	if(TxtRelay) TxtRelay->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if(AlarmBadge) AlarmBadge->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const UFactoryApiSubsystem* Api = UFactoryApiSubsystem::Get(this);
	const bool bServer = Api && Api->IsEnabled();

	if (TxtMode)
	{
		TxtMode->SetText(bServer ? LOCTEXT("ModeServer", "● SERVER") : LOCTEXT("ModeMock", "● MOCK"));
	}

	if (TxtLastReceive)
	{
		// 서버 모드: 서버 응답을 마지막으로 받은 때. Mock: 저장소가 마지막으로 받은 때 (실습 04와 같음)
		const FText Age = bServer
			? UTwinViewLibrary::FormatAge(Api->GetLastSuccessSeconds())
			: UTwinViewLibrary::GetLastReceiveText(this);
		TxtLastReceive->SetText(FText::Format(LOCTEXT("LastReceive", "마지막 갱신 {0}"), Age));
	}

	if (TxtClock)
	{
		TxtClock->SetText(UTwinViewLibrary::GetClockText());
	}

	RefreshLink();
	RefreshRelay();
	RefreshAlarm();
}

void UTwinStatusBarWidget::RefreshLink()
{
	if (!TxtLink)
	{
		return;
	}

	const UFactoryApiSubsystem* Api = UFactoryApiSubsystem::Get(this);
	if (!Api || !Api->IsEnabled())
	{
		TxtLink->SetText(LOCTEXT("LinkSim", "● SIM"));
		TxtLink->SetColorAndOpacity(FSlateColor(LinkWaiting));
		return;
	}

	if (Api->IsServerLost())
	{
		TxtLink->SetText(LOCTEXT("LinkLost", "● 서버 끊김"));
		TxtLink->SetColorAndOpacity(FSlateColor(TwinPalette::WarnText()));
	}
	else if (!Api->HasEverReceived())
	{
		TxtLink->SetText(LOCTEXT("LinkWaiting", "● 연결 중…"));
		TxtLink->SetColorAndOpacity(FSlateColor(LinkWaiting));
	}
	else
	{
		TxtLink->SetText(LOCTEXT("LinkOk", "● 서버 연결"));
		TxtLink->SetColorAndOpacity(FSlateColor(LinkOk));
	}
}

void UTwinStatusBarWidget::HandleServerLostChanged(bool bLost)
{
	RefreshAll(); // Respect the current page even when a live callback arrives.
}

void UTwinStatusBarWidget::HandleTick1s()
{
	RefreshAll();
}

// ---------------- 실습 08 ----------------

void UTwinStatusBarWidget::RefreshRelay()
{
	if (!TxtRelay)
	{
		return;
	}
	const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(this);
	FText Text;
	FLinearColor Color = TwinPalette::LinkIdle();

	if (!Bridge || !Bridge->IsEnabled())
	{
		Text = LOCTEXT("RelayOff", "● 중계 꺼짐");
	}
	else if (!Bridge->HasEverReceived())
	{
		Text = LOCTEXT("RelayWaiting", "● 중계 기다리는 중");
	}
	else if (Bridge->IsRelayLost())
	{
		Text = LOCTEXT("RelayLost", "● 중계 끊김");
		Color = TwinPalette::WarnText();
	}
	else if (!Bridge->IsRelayCameraOk())
	{
		Text = LOCTEXT("CamOff", "● 웹캠 꺼짐");
		Color = TwinPalette::WarnText();
	}
	else
	{
		Text = LOCTEXT("RelayOk", "● 중계 받는 중");
		Color = TwinPalette::LinkOk();
	}
	TxtRelay->SetText(Text);
	TxtRelay->SetColorAndOpacity(FSlateColor(Color));
}

void UTwinStatusBarWidget::RefreshAlarm()
{
	if (!TxtAlarm)
	{
		return;
	}
	int32 Active = 0;
	int32 Unseen = 0;
	if (const UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this))
	{
		Alarms->GetAlarmCounts(Active, Unseen);
	}

	TxtAlarm->SetText(Active > 0
		? FText::Format(LOCTEXT("AlarmCount", "▲ 알림 {0}"), Active)
		: LOCTEXT("AlarmNone", "알림 없음"));

	if (TxtAlarm) TxtAlarm->SetColorAndOpacity(FSlateColor(Active > 0 ? FLinearColor::White : TwinPalette::TextSub()));

	if (AlarmBadge)
	{
		// 현장 이상 '발생'(아무도 안 봄)이 있으면 빨강, 그 밖의 활성 알림은 주황, 없으면 투명
		const FLinearColor Badge = Unseen > 0 ? TwinPalette::ErrorBar()
			: Active > 0 ? TwinPalette::WarnBar()
			: TwinPalette::ChipGreyBg();
		AlarmBadge->SetBrushColor(Badge);
	}
}

void UTwinStatusBarWidget::HandleAlarmsChanged()
{
	RefreshAll(); // Live alarms must not overwrite the simulation header.
}

void UTwinStatusBarWidget::BuildNavigation()
{
    UHorizontalBox* H=nullptr;
    WidgetTree->ForEachWidget([&](UWidget* W){if(auto* Row=Cast<UHorizontalBox>(W); Row && Row->GetName().StartsWith(TEXT("GT25_Status"))) H=Row;});
    if(!H || LiveTab) return;
    TArray<UWidget*> OldTabs;
    for(auto* W:H->GetAllChildren()) if(W->GetName().StartsWith(TEXT("GT25_Tab"))) OldTabs.Add(W);
    for(auto* W:OldTabs) H->RemoveChild(W);
    // Rebuild the row order once; adding at a specific index after Slate construction is unreliable.
    const auto Tail=H->GetAllChildren();
    struct FSlot { UWidget* W; FSlateChildSize Size; FMargin Pad; EHorizontalAlignment H; EVerticalAlignment V; };
    TArray<FSlot> Saved;
    for(int32 I=2;I<Tail.Num();++I)
    {
        auto* S=CastChecked<UHorizontalBoxSlot>(Tail[I]->Slot);
        Saved.Add({Tail[I],S->GetSize(),S->GetPadding(),S->GetHorizontalAlignment(),S->GetVerticalAlignment()});
        Tail[I]->RemoveFromParent();
    }
    for(int32 I=0;I<3;++I)
    {
        auto* B=WidgetTree->ConstructWidget<UButton>();
        auto* T=WidgetTree->ConstructWidget<UTextBlock>();
        T->SetText(FText::FromString(I==0?TEXT("현장 관제"):I==1?TEXT("시뮬레이션"):TEXT("생산 주문")));
        FSlateFontInfo F=TxtMode->GetFont(); F.Size=12; T->SetFont(F); B->AddChild(T);
        auto* S=H->AddChildToHorizontalBox(B); S->SetPadding(FMargin(I==0?20:4,0,0,0)); S->SetVerticalAlignment(VAlign_Center);
        if(I==0){LiveTab=B; B->OnClicked.AddDynamic(this,&UTwinStatusBarWidget::LiveClicked);}
        else if(I==2){OrderTab=B; B->OnClicked.AddDynamic(this,&UTwinStatusBarWidget::OrderClicked);}
        else {SimTab=B; B->OnClicked.AddDynamic(this,&UTwinStatusBarWidget::SimClicked);}
    }
    for(const auto& Item:Saved){auto* S=H->AddChildToHorizontalBox(Item.W); S->SetSize(Item.Size); S->SetPadding(Item.Pad); S->SetHorizontalAlignment(Item.H); S->SetVerticalAlignment(Item.V);}
    ModeChanged(USimulationSubsystem::Get(this)?USimulationSubsystem::Get(this)->GetMode():ETwinViewMode::Live);
}
void UTwinStatusBarWidget::OrderClicked(){if(auto* S=USimulationSubsystem::Get(this)) S->SetMode(ETwinViewMode::Order);}
void UTwinStatusBarWidget::LiveClicked(){if(auto* S=USimulationSubsystem::Get(this)) S->SetMode(ETwinViewMode::Live);}
void UTwinStatusBarWidget::SimClicked(){if(auto* S=USimulationSubsystem::Get(this)) S->SetMode(ETwinViewMode::Simulation);}
void UTwinStatusBarWidget::ModeChanged(ETwinViewMode Mode)
{
    for(UButton* B:{LiveTab.Get(),SimTab.Get(),OrderTab.Get()}) if(B)
    {
        const bool Active=Mode==(B==LiveTab?ETwinViewMode::Live:B==SimTab?ETwinViewMode::Simulation:ETwinViewMode::Order);
        FButtonStyle Style=B->GetStyle();
        Style.SetNormal(FSlateRoundedBoxBrush(Active?TwinPalette::Accent():FLinearColor::Transparent,4.f));
        Style.SetHovered(FSlateRoundedBoxBrush(Active?TwinPalette::AccentDeep():TwinPalette::Selected(),4.f));
        Style.SetPressed(FSlateRoundedBoxBrush(TwinPalette::AccentDeep(),4.f));
        Style.NormalPadding=FMargin(12,6); Style.PressedPadding=Style.NormalPadding; B->SetStyle(Style);
        if(auto* T=Cast<UTextBlock>(B->GetContent())) T->SetColorAndOpacity(Active?FLinearColor::White:TwinPalette::Text());
    }
    RefreshAll();
}

#undef LOCTEXT_NAMESPACE
