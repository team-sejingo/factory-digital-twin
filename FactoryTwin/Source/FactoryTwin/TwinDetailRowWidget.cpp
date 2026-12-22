// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinDetailRowWidget.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Blueprint/WidgetTree.h"
#include "TwinPerfSubsystem.h"

void UTwinDetailRowWidget::SetRow(const FTwinDetailRow& Row, bool bForce)
{
	if (!TxtLabel || !TxtValue)
	{
		return;
	}

	const bool bAll = bForce || !bHasRow;
	int32 Changed = 0;

	if (bAll || !Current.Label.EqualTo(Row.Label))
	{
		TxtLabel->SetText(Row.Label);
		const bool bNewSection = Row.Label.EqualTo(NSLOCTEXT("TwinView", "Connection", "연결"))
			|| Row.Label.EqualTo(NSLOCTEXT("TwinView", "Body", "현재 차체"))
			|| Row.Label.EqualTo(NSLOCTEXT("TwinView", "BatteryRow", "배터리"))
			|| Row.Label.EqualTo(NSLOCTEXT("TwinView", "Carrier", "적재 차체"))
			|| Row.Label.EqualTo(NSLOCTEXT("TwinView", "BodyResult", "검사 결과"))
			|| Row.Label.EqualTo(NSLOCTEXT("TwinView", "BodyHistory", "이벤트 기록"));
		if (WidgetTree)
			if (UBorder* Root = Cast<UBorder>(WidgetTree->RootWidget))
				Root->SetPadding(FMargin(0, bNewSection ? 22.f : 7.f, 0, 7.f));
		++Changed;
	}
	if (bAll || !Current.Value.EqualTo(Row.Value))
	{
		TxtValue->SetText(Row.Value);
		++Changed;
	}
	if (bAll || !Current.ValueColor.Equals(Row.ValueColor))
	{
		TxtValue->SetColorAndOpacity(FSlateColor(Row.ValueColor));
		++Changed;
	}

	Current = Row;
	bHasRow = true;

	if (Changed > 0)
	{
		UTwinPerfSubsystem::TwinCount(this, ETwinPerfCounter::DetailTextSet, Changed);
	}
}
