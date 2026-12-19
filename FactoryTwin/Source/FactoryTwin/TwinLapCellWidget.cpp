// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinLapCellWidget.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/DataTable.h"
#include "FactoryStateSubsystem.h"
#include "TwinViewLibrary.h"
#include "TwinPerfSubsystem.h"
#include "TwinPalette.h"
#include "Brushes/SlateRoundedBoxBrush.h"

namespace
{
	const FLinearColor CellNormal = FLinearColor::White;
	const FLinearColor CellSelected = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("E0E7F5")));
	const FLinearColor AgvHereColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("20305F")));
	const FLinearColor AgvComingColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("64748B")));
}

void UTwinLapCellWidget::InitCell(FName InStationId, UDataTable* InStationDefs)
{
	StationId = InStationId;
	StationDefs = InStationDefs;

	if (UFactoryStateSubsystem* Store = GetFactoryStore())
	{
		Store->OnStationIdChanged.AddUniqueDynamic(this, &UTwinLapCellWidget::HandleStationIdChanged);
		Store->OnAgvIdChanged.AddUniqueDynamic(this, &UTwinLapCellWidget::HandleAgvIdChanged);
	}
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.AddUniqueDynamic(this, &UTwinLapCellWidget::HandleSelectionChanged);
	}

	RefreshStation();
	RefreshAgv();
	RefreshSelected();
}

void UTwinLapCellWidget::NativeDestruct()
{
	if (UFactoryStateSubsystem* Store = GetFactoryStore())
	{
		Store->OnStationIdChanged.RemoveDynamic(this, &UTwinLapCellWidget::HandleStationIdChanged);
		Store->OnAgvIdChanged.RemoveDynamic(this, &UTwinLapCellWidget::HandleAgvIdChanged);
	}
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.RemoveDynamic(this, &UTwinLapCellWidget::HandleSelectionChanged);
	}
	Super::NativeDestruct();
}

FReply UTwinLapCellWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 칸을 누르면 그 정지 지점을 고름 
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->SelectStation(StationId);
	}
	return FReply::Handled();
}

// ---------------- 그리기 ----------------

void UTwinLapCellWidget::RefreshStation()
{
	if (!TxtTitle || !TxtState || !StateBadge || !ZoneBar)
	{
		return;
	}
	const double StartSeconds = FPlatformTime::Seconds();
	UTwinPerfSubsystem::TwinCount(this, ETwinPerfCounter::StripRefresh);

	FText Title;
	FText StateText;
	FLinearColor StateColor;
	FLinearColor ZoneColor;
	// 상태 글자(IDLE/WAIT/WORK/DONE/FAULT)와 색은 목록 줄과 같은 함수 한 곳에서 나온다
	UTwinViewLibrary::GetStationRowView(this, StationDefs, StationId, Title, StateText, StateColor, ZoneColor);

	TxtTitle->SetText(StepCircle ? UTwinViewLibrary::GetStationName(StationDefs, StationId) : Title);
	TxtState->SetText(StateText);
	StateBadge->SetBrushColor(StateColor);
	ZoneBar->SetColorAndOpacity(ZoneColor);

	RefreshTime(); // 실습 08: 상태가 바뀌면 셋째 줄도 바로

	UTwinPerfSubsystem::AddUiTime(this, FPlatformTime::Seconds() - StartSeconds);
}

void UTwinLapCellWidget::RefreshAgv()
{
	if (!TxtAgv)
	{
		return;
	}
	FText Text;
	bool bVisible = false;
	bool bHere = false;
	UTwinViewLibrary::GetAgvMarkerForStation(this, StationId, Text, bVisible, bHere);

	TxtAgv->SetText(Text);
	TxtAgv->SetColorAndOpacity(FSlateColor(bHere ? AgvHereColor : AgvComingColor));
	// Hidden: 자리는 차지해서 칸 높이가 흔들리지 않음
	TxtAgv->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

void UTwinLapCellWidget::RefreshSelected()
{
	if (!CellBorder)
	{
		return;
	}
	if (StepCircle) { RefreshTime(); return; }
	const USelectionSubsystem* Selection = GetSelection();
	const bool bSelected = Selection && Selection->IsSelected(ESelectionKind::Station, StationId);
	CellBorder->SetBrushColor(StepCircle
		? (bSelected ? FLinearColor(CellSelected.R, CellSelected.G, CellSelected.B, .28f) : FLinearColor::Transparent)
		: (bSelected ? CellSelected : CellNormal));
}

// ---------------- 이벤트 ----------------

void UTwinLapCellWidget::HandleStationIdChanged(FName ChangedId)
{
	if (UTwinPerfSubsystem::IsUiOptimized() && ChangedId != StationId)
	{
		return;
	}
	RefreshStation();
}

void UTwinLapCellWidget::HandleAgvIdChanged(FName ChangedId)
{
	// AGV 표시는 어느 칸에 있을지 모르므로 AGV 방송마다 확인 (AGV 1대라 가벼움)
	RefreshAgv();
	RefreshTime(); // 실습 08: "다음 정지 지점"도 AGV 값으로 정해짐
}

void UTwinLapCellWidget::HandleSelectionChanged(const FSelectionTarget& Target)
{
	RefreshSelected();
}

// ---------------- 실습 08: 셋째 줄 ----------------

namespace
{
	// "02:14"
	FText FormatElapsed(double SinceSeconds)
	{
		const int32 Total = FMath::Max(0, FMath::FloorToInt(FPlatformTime::Seconds() - SinceSeconds));
		return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Total / 60, Total % 60));
	}
}

void UTwinLapCellWidget::RefreshTime()
{
	const UFactoryStateSubsystem* Store = GetFactoryStore();
	const FStationDefRow* Def = StationDefs ? StationDefs->FindRow<FStationDefRow>(StationId, TEXT("Timeline"), false) : nullptr;
	if (!Store || !Def) return;
	const TArray<FName> Ids = UTwinViewLibrary::GetStationIdsInOrder(StationDefs);
	const int32 LastOrder = Ids.IsEmpty() ? 0 : StationDefs->FindRow<FStationDefRow>(Ids.Last(), TEXT("Timeline"))->Order;
	FStationState State;
	const bool bKnown = Store->GetStationState(StationId, State);
	const bool bNoDevice = !bKnown && StationId == TEXT("LOAD");   // 출발 칸에는 연결할 장치가 없다
	const bool bWarn = !bNoDevice && (!bKnown || State.Connection != EDataFreshness::Online || State.Operation == EOperationState::Error);

	FBodyState Body;
	bool bHasBody = false;
	for (const FAgvState& Agv : Store->GetAllAgvs())
	{
		if (!Agv.CarrierBodyId.IsNone() && Store->GetBodyState(Agv.CarrierBodyId, Body)) { bHasBody = true; break; }
	}
	if (!bHasBody)
	{
		for (const FBodyState& Candidate : Store->GetAllBodies())
		{
			if (Candidate.State == TEXT("RUN") && (!bHasBody || Candidate.LastReceivedSeconds >= Body.LastReceivedSeconds))
			{ Body = Candidate; bHasBody = true; }
		}
	}
	int32 CurrentOrder = INDEX_NONE;
	if (bHasBody)
	{
		int32 Step = 0, Total = 0;
		UTwinViewLibrary::GetBodyProgress(StationDefs, Body, Step, Total);
		CurrentOrder = Step; // Number of completed stops = zero-based next stop.
	}
	// A working/waiting station is authoritative, including MOCK without /state bodies.
	for (FName Id : Ids)
	{
		FStationState Active;
		if (Store->GetStationState(Id, Active) && (!bHasBody || Active.BodyId == Body.BodyId)
			&& (Active.Operation == EOperationState::Working || Active.Operation == EOperationState::Waiting || Active.Operation == EOperationState::Error))
		{
			CurrentOrder = StationDefs->FindRow<FStationDefRow>(Id, TEXT("Timeline"))->Order;
			break;
		}
	}
	const bool bCurrent = Def->Order == CurrentOrder;
	const bool bPassed = CurrentOrder != INDEX_NONE && Def->Order < CurrentOrder;
	const USelectionSubsystem* Selection = GetSelection();
	const bool bSelected = Selection && Selection->IsSelected(ESelectionKind::Station, StationId);
	if (CellBorder)
	{
		const FLinearColor Outline = bCurrent ? (bWarn ? TwinPalette::WarnBar() : TwinPalette::Accent()) : FLinearColor::Transparent;
		CellBorder->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, 4.f, Outline, bCurrent ? 1.5f : 0.f));
		CellBorder->SetBrushColor(bCurrent ? (bWarn ? TwinPalette::WarnBg() : TwinPalette::Hex(TEXT("DBEAFE")))
			: bSelected ? TwinPalette::Selected() : FLinearColor::Transparent);
	}
	if (TxtTitle) TxtTitle->SetColorAndOpacity(FSlateColor(bCurrent ? TwinPalette::AccentDeep() : TwinPalette::Text()));
	FLinearColor Bg = TwinPalette::StepIdleBg(), Fg = TwinPalette::TextMuted(), BigColor = Fg;
	if (bPassed) { Bg = TwinPalette::Selected(); Fg = TwinPalette::AccentDeep(); BigColor = TwinPalette::Text(); }
	if (bCurrent) { Bg = TwinPalette::Accent(); Fg = FLinearColor::White; BigColor = TwinPalette::Accent(); }
	if (bWarn) { Bg = TwinPalette::WarnBg(); Fg = BigColor = TwinPalette::WarnText(); }
	if (StepCircle) StepCircle->SetBrushColor(Bg);
	if (TxtStepNo) { TxtStepNo->SetText(FText::AsNumber(Def->Order)); TxtStepNo->SetColorAndOpacity(FSlateColor(Fg)); }
	if (StepLine)
	{
		StepLine->SetVisibility(Def->Order == LastOrder ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
		StepLine->SetColorAndOpacity(bPassed ? TwinPalette::Accent() : TwinPalette::Line());
	}
	FText Big = FText::FromString(TEXT("—"));
	FText Sub = NSLOCTEXT("TwinTimeline", "Idle", "대기");
	FLinearColor SubColor = TwinPalette::TextSub();
	if (bCurrent && bKnown)
	{
		if (State.StateSinceSeconds > 0.0 && State.Operation != EOperationState::Idle)
			Big = FormatElapsed(State.StateSinceSeconds);
		Sub = State.Operation == EOperationState::Working ? NSLOCTEXT("TwinTimeline", "Working", "작업 중")
			: State.Operation == EOperationState::Error ? NSLOCTEXT("TwinTimeline", "Fault", "장비 이상")
			: NSLOCTEXT("TwinTimeline", "Waiting", "대기 중");
	}
	else if (bPassed) Sub = NSLOCTEXT("TwinTimeline", "Done", "완료");
	if (bWarn)
	{
		Sub = !bKnown || State.Connection == EDataFreshness::Offline
			? UFactoryStateSubsystem::GetConnectionLabel(EDataFreshness::Offline)
			: State.Connection == EDataFreshness::Stale ? NSLOCTEXT("TwinTimeline", "Stale", "데이터 지연")
			: NSLOCTEXT("TwinTimeline", "Fault", "장비 이상");
		SubColor = TwinPalette::WarnText();
	}
	if (Def->Order == LastOrder && !bCurrent)
	{
		// 실린 차체가 있으면 그 차체의 결과만 보여 준다 (검사 전이면 비움).
		// 직전 차체의 결과는 다음 차체가 시작되기 전까지만 남긴다
		bool bStarting = false;
		const FBodyState* Latest = nullptr;
		const TArray<FBodyState> Bodies = Store->GetAllBodies();
		for (const FBodyState& Candidate : Bodies)
		{
			bStarting |= Candidate.State == TEXT("READY");
			if (Candidate.Result != EInspectionResult::None && (!Latest || Candidate.LastReceivedSeconds >= Latest->LastReceivedSeconds)) Latest = &Candidate;
		}
		if (bHasBody) Latest = Body.Result != EInspectionResult::None ? &Body : nullptr;
		else if (bStarting) Latest = nullptr;
		if (Latest)
		{
			Big = FText::FromString(Latest->Result == EInspectionResult::Ok ? TEXT("합격") : TEXT("불합격"));
			if (!bWarn) Sub = bHasBody ? FText::FromName(Latest->BodyId)
				: FText::Format(NSLOCTEXT("TwinTimeline", "Last", "직전 {0}"), FText::FromName(Latest->BodyId));
		}
	}
	if (TxtBig) { TxtBig->SetText(Big); TxtBig->SetColorAndOpacity(FSlateColor(BigColor)); }
	if (TxtSub) { TxtSub->SetText(Sub); TxtSub->SetColorAndOpacity(FSlateColor(SubColor)); }
}
