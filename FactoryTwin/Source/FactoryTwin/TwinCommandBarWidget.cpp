// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinCommandBarWidget.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "FactoryStateSubsystem.h"
#include "FactoryApiSubsystem.h"
#include "TwinBridgeSubsystem.h"
#include "TwinAlarmSubsystem.h"
#include "TwinPalette.h"
#include "SimulationSubsystem.h"

#define LOCTEXT_NAMESPACE "TwinCommandBar"

void UTwinCommandBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.AddUniqueDynamic(this, &UTwinCommandBarWidget::HandleSelectionChanged);
	}
	if (BtnStop)
	{
		BtnStop->OnClicked.AddUniqueDynamic(this, &UTwinCommandBarWidget::HandleStopClicked);
	}
	if (BtnSeen)
	{
		BtnSeen->OnClicked.AddUniqueDynamic(this, &UTwinCommandBarWidget::HandleSeenClicked);
	}
	if (UWorld* World = GetWorld())
	{
		// 중계·서버·이상 상태가 바뀌어도 맞게 0.5초마다 다시 판단 (버튼 두 개라 가벼움)
		World->GetTimerManager().SetTimer(TickHandle, this, &UTwinCommandBarWidget::HandleTick, 0.5f, true);
	}
	Refresh();
}

void UTwinCommandBarWidget::NativeDestruct()
{
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.RemoveDynamic(this, &UTwinCommandBarWidget::HandleSelectionChanged);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TickHandle);
	}
	Super::NativeDestruct();
}

FText UTwinCommandBarWidget::StopBlockedReason(const FSelectionTarget& Target) const
{
	if (Target.Kind != ESelectionKind::Agv)
	{
		return LOCTEXT("StopPick", "AGV를 고르면 누를 수 있음");
	}
	// 요청은 트윈 중계 → 브로커로 나간다. 중계가 없으면 보낼 길이 없음
	const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(this);
	if (!Bridge || !Bridge->IsEnabled())
	{
		return LOCTEXT("StopNoBridge", "중계 꺼짐 (ini TwinBridge bEnabled)");
	}
	if (!Bridge->HasEverReceived() || Bridge->IsRelayLost())
	{
		return LOCTEXT("StopRelayLost", "중계 끊김 · 요청을 보낼 길 없음");
	}
	FAgvState Agv;
	const UFactoryStateSubsystem* Store = GetFactoryStore();
	if (!Store || !Store->GetAgvState(Target.Id, Agv))
	{
		return LOCTEXT("StopNoAgv", "AGV 값 없음");
	}
	if (Agv.Connection == EDataFreshness::Offline)
	{
		return LOCTEXT("StopAgvLost", "AGV 끊김");
	}
	if (Agv.Motion != EAgvMotion::Moving)
	{
		return LOCTEXT("StopAlready", "이미 정차 중");
	}
	return FText::GetEmpty();
}

FText UTwinCommandBarWidget::SeenBlockedReason(const FSelectionTarget& Target) const
{
	if (Target.Kind != ESelectionKind::Station)
	{
		return LOCTEXT("SeenPick", "이상이 난 정지 지점을 고르면 누를 수 있음");
	}
	const UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this);
	if (!Alarms || !Alarms->HasRaisedFieldFault(Target.Id))
	{
		return LOCTEXT("SeenNone", "'발생' 단계 이상 없음");
	}
	const UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(this);
	if (!Bridge || !Bridge->IsEnabled() || !Bridge->HasEverReceived() || Bridge->IsRelayLost())
	{
		return LOCTEXT("SeenRelayLost", "중계 끊김 · 요청을 보낼 길 없음");
	}
	return FText::GetEmpty();
}

void UTwinCommandBarWidget::Refresh()
{
	const USelectionSubsystem* Selection = GetSelection();
	const FSelectionTarget Target = Selection ? Selection->GetSelection() : FSelectionTarget();

	// MOCK 화면에서는 현장 요청을 모두 끈다 (UI 시안 ⑨ 비활성 조건)
	const UFactoryApiSubsystem* Api = UFactoryApiSubsystem::Get(this);
	const auto* Sim=USimulationSubsystem::Get(this);
	const bool bMock = !Api || !Api->IsEnabled() || (Sim && Sim->GetMode()==ETwinViewMode::Simulation);

	const FText StopReason = bMock ? LOCTEXT("Mock", "MOCK 화면 · 요청 없음") : StopBlockedReason(Target);
	const FText SeenReason = bMock ? LOCTEXT("Mock", "MOCK 화면 · 요청 없음") : SeenBlockedReason(Target);

	if (TxtStop) TxtStop->SetColorAndOpacity(FSlateColor(StopReason.IsEmpty() ? FLinearColor::White : TwinPalette::TextMuted()));
	if (TxtSeen) TxtSeen->SetColorAndOpacity(FSlateColor(SeenReason.IsEmpty() ? TwinPalette::AccentText() : TwinPalette::TextMuted()));
	if (BtnStop)       { BtnStop->SetIsEnabled(StopReason.IsEmpty()); }
	if (TxtStopReason) { TxtStopReason->SetText(StopReason); }
	if (BtnSeen)       { BtnSeen->SetIsEnabled(SeenReason.IsEmpty()); }
	if (TxtSeenReason) { TxtSeenReason->SetText(SeenReason); }
}

void UTwinCommandBarWidget::HandleSelectionChanged(const FSelectionTarget& Target)
{
	Refresh();
}

void UTwinCommandBarWidget::HandleTick()
{
	Refresh();
}

void UTwinCommandBarWidget::HandleStopClicked()
{
	if(const auto* S=USimulationSubsystem::Get(this); S && S->GetMode()!=ETwinViewMode::Live) return;
	// UDP 47801 → 중계(relay_mqtt.py) → 브로커 → 엣지. 답은 [TwinBridge] 로그, 결과는 /state의 mv로 본다
	UTwinBridgeSubsystem* Bridge = UTwinBridgeSubsystem::Get(this);
	const bool bSent = Bridge && Bridge->SendRequest(TEXT("STOP"));
	UE_LOG(LogTemp, Display, TEXT("[TwinCmd] 정지 요청 %s"), bSent ? TEXT("보냄") : TEXT("보내지 못함"));
}

void UTwinCommandBarWidget::HandleSeenClicked()
{
	if(const auto* S=USimulationSubsystem::Get(this); S && S->GetMode()!=ETwinViewMode::Live) return;
	UE_LOG(LogTemp, Display, TEXT("[TwinCmd] 봤다 요청 준비됨 (보내기는 실습 10)"));
}

#undef LOCTEXT_NAMESPACE
