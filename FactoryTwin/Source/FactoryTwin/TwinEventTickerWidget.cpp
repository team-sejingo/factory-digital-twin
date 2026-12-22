// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinEventTickerWidget.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "TwinAlarmSubsystem.h"
#include "TwinEventRowWidget.h"

void UTwinEventTickerWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this))
	{
		Alarms->OnEventAdded.AddUniqueDynamic(this, &UTwinEventTickerWidget::HandleEventAdded);
	}
	Refresh();
}

void UTwinEventTickerWidget::NativeDestruct()
{
	if (UTwinAlarmSubsystem* Alarms = UTwinAlarmSubsystem::Get(this))
	{
		Alarms->OnEventAdded.RemoveDynamic(this, &UTwinEventTickerWidget::HandleEventAdded);
	}
	Super::NativeDestruct();
}

void UTwinEventTickerWidget::HandleEventAdded(const FTwinEvent& Event)
{
	Refresh();
}

void UTwinEventTickerWidget::Refresh()
{
	const UTwinAlarmSubsystem* AlarmSystem = UTwinAlarmSubsystem::Get(this);
	if (!AlarmSystem || !EventRows)
	{
		return;
	}
	if (!RowClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: RowClass가 비어 있습니다. Class Defaults에서 WBP_EventRow를 지정하세요."), *GetName());
		return;
	}

	const TArray<FTwinEvent>& Events = AlarmSystem->GetEvents();
	if (TxtEmpty)
	{
		TxtEmpty->SetVisibility(Events.Num() == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	const int32 Count = FMath::Min(Events.Num(), MaxRows);
	// 최대 50줄. 줄 위젯은 다시 쓰고 글자만 바꾼다 (새 이벤트 하나에 줄을 새로 만들지 않음)
	for (int32 Index = 0; Index < Count; ++Index)
	{
		UTwinEventRowWidget* Row = Cast<UTwinEventRowWidget>(EventRows->GetChildAt(Index));
		if (!Row)
		{
			Row = CreateWidget<UTwinEventRowWidget>(this, RowClass);
			if (!Row)
			{
				break;
			}
			EventRows->AddChild(Row);
		}
		Row->SetEvent(Events[Index]);
		Row->SetVisibility(ESlateVisibility::Visible);
	}
	for (int32 Index = Count; Index < EventRows->GetChildrenCount(); ++Index)
	{
		if (UWidget* Extra = EventRows->GetChildAt(Index))
		{
			Extra->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
