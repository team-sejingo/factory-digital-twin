// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinEventRowWidget.h"
#include "Components/TextBlock.h"
#include "TwinViewLibrary.h"
#include "SelectionSubsystem.h"
#include "TwinPalette.h"

void UTwinEventRowWidget::SetEvent(const FTwinEvent& InEvent)
{
	BodyId = InEvent.BodyId;

	if (TxtTime)
	{
		TxtTime->SetText(UTwinViewLibrary::FormatClock(InEvent.At));
	}
	if (TxtTarget)
	{
		TxtTarget->SetText(FText::FromName(BodyId));
	}
	if (TxtText)
	{
		TxtText->SetText(InEvent.Text);
		// 글자는 기본 검정, 지연·끊김·이상만 주황 (UI 시안 ⑫)
		TxtText->SetColorAndOpacity(FSlateColor(InEvent.bWarning ? TwinPalette::WarnText() : TwinPalette::Text()));
	}
}

FReply UTwinEventRowWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 줄을 누르면 그 차체의 기록을 보여 줌 (서버 목록에서 빠진 지난 차체도 고를 수 있음)
	if (USelectionSubsystem* Selection = GetSelection())
	{
		Selection->SelectBody(BodyId);
	}
	return FReply::Handled();
}
