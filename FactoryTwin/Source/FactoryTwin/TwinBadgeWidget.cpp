// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinBadgeWidget.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "FactoryStateSubsystem.h"
#include "TwinViewLibrary.h"
#include "TwinPerfSubsystem.h"
#include "TwinPalette.h"

#define LOCTEXT_NAMESPACE "TwinBadge"

void UTwinBadgeWidget::BindStation(FName InStationId)
{
	StationId = InStationId;

	if (UFactoryStateSubsystem* Store = GetFactoryStore())
	{
		Store->OnStationIdChanged.AddUniqueDynamic(this, &UTwinBadgeWidget::HandleStationIdChanged);
	}
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.AddUniqueDynamic(this, &UTwinBadgeWidget::HandleSelectionChanged);
	}

	RefreshBadge();
	RefreshSelected();
}

void UTwinBadgeWidget::NativeDestruct()
{
	if (UFactoryStateSubsystem* Store = GetFactoryStore())
	{
		Store->OnStationIdChanged.RemoveDynamic(this, &UTwinBadgeWidget::HandleStationIdChanged);
	}
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->OnSelectionChanged.RemoveDynamic(this, &UTwinBadgeWidget::HandleSelectionChanged);
	}
	Super::NativeDestruct();
}

FReply UTwinBadgeWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 배지를 눌러도 그 정지 지점을 고름
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->SelectStation(StationId);
	}
	return FReply::Handled();
}

void UTwinBadgeWidget::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    const auto* Sim=USimulationSubsystem::Get(this);
    const bool Active=Sim && Sim->GetMode()==ETwinViewMode::Simulation;
    if(Active || bWasSimulation) RefreshBadge();
    bWasSimulation=Active;
}

void UTwinBadgeWidget::RefreshBadge()
{
	if (!BadgeBorder || !TxtBadge || StationId.IsNone())
	{
		return;
	}
    if(const auto* Sim=USimulationSubsystem::Get(this); Sim && Sim->GetMode()==ETwinViewMode::Simulation)
    {
        const auto Op=Sim->GetStationOperationAt(StationId,Sim->GetTimeSec());
        const TCHAR* State=Op==EOperationState::Working?TEXT("WORK"):Op==EOperationState::Complete?TEXT("BLOCK"):TEXT("IDLE");
        TxtBadge->SetText(FText::FromString(FString::Printf(TEXT("%s · %s"),*UTwinViewLibrary::GetStationName(nullptr,StationId).ToString(),State)));
        TxtBadge->SetColorAndOpacity(TwinPalette::AccentText()); BadgeBorder->SetBrushColor(FLinearColor::White);
        return;
    }
	const double StartSeconds = FPlatformTime::Seconds();
	UTwinPerfSubsystem::TwinCount(this, ETwinPerfCounter::BadgeRefresh);

	FText Title;
	FText StateText;
	FLinearColor StateColor;
	FLinearColor ZoneColor;
	// 배지에는 구역색이 필요 없으므로 StationDefs 없이 부름
	UTwinViewLibrary::GetStationRowView(this, nullptr, StationId, Title, StateText, StateColor, ZoneColor);

	TxtBadge->SetText(FText::Format(LOCTEXT("Badge", "{0} · {1}"), UTwinViewLibrary::GetStationName(nullptr, StationId), StateText));
	BadgeBorder->SetBrushColor(FLinearColor(1,1,1,.94f));
	FStationState State;
	const UFactoryStateSubsystem* Store = GetFactoryStore();
	const bool Known = Store && Store->GetStationState(StationId, State);
	const FLinearColor TextColor = Known && State.Connection == EDataFreshness::Online
		? (State.Operation == EOperationState::Error ? TwinPalette::ErrorBar() : TwinPalette::Text())
		: !Known && StationId == TEXT("LOAD") ? TwinPalette::TextSub() : TwinPalette::WarnText();
	TxtBadge->SetColorAndOpacity(FSlateColor(TextColor));

	UTwinPerfSubsystem::AddUiTime(this, FPlatformTime::Seconds() - StartSeconds);
}

void UTwinBadgeWidget::RefreshSelected()
{
	const USelectionSubsystem* Selection = GetSelection();
	const bool bSelected = Selection && Selection->IsSelected(ESelectionKind::Station, StationId);
	SetRenderScale(bSelected ? FVector2D(1.15f, 1.15f) : FVector2D(1.0f, 1.0f));
}

void UTwinBadgeWidget::HandleStationIdChanged(FName ChangedId)
{
	if (UTwinPerfSubsystem::IsUiOptimized() && ChangedId != StationId)
	{
		return;
	}
	RefreshBadge();
}

void UTwinBadgeWidget::HandleSelectionChanged(const FSelectionTarget& Target)
{
	RefreshSelected();
}

#undef LOCTEXT_NAMESPACE
