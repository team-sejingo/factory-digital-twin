// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinAlarmRowWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "TwinViewLibrary.h"
#include "TwinPalette.h"

#define LOCTEXT_NAMESPACE "TwinAlarmRow"

void UTwinAlarmRowWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (BtnLocate)
	{
		BtnLocate->OnClicked.AddUniqueDynamic(this, &UTwinAlarmRowWidget::HandleLocateClicked);
	}
}

void UTwinAlarmRowWidget::SetAlarm(const FTwinAlarm& InAlarm, const UDataTable* StationDefs)
{
	Alarm = InAlarm;

	const bool bCleared = Alarm.Stage == EAlarmStage::Cleared;
	const bool bField = Alarm.Origin == EAlarmOrigin::Field;

	// 색: 현장 '발생' = 빨강, 현장 '봤다'·트윈 알림 = 주황, 해제 = 회색
	FLinearColor Bar = TwinPalette::WarnBar();
	FLinearColor Bg = TwinPalette::WarnBg();
	if (bCleared)
	{
		Bar = TwinPalette::ClearBar();
		Bg = TwinPalette::RowBg();
	}
	else if (bField && Alarm.Stage == EAlarmStage::Raised)
	{
		Bar = TwinPalette::ErrorBar();
		Bg = TwinPalette::ErrorBg();
	}
	const FLinearColor TextColor = bCleared ? TwinPalette::TextMuted() : TwinPalette::Text();

	if (RowBorder)   { RowBorder->SetBrushColor(Bg); }
	if (SeverityBar) { SeverityBar->SetBrushColor(Bar); }

	if (TxtTime)
	{
		TxtTime->SetText(UTwinViewLibrary::FormatClock(Alarm.RaisedAt));
		TxtTime->SetColorAndOpacity(FSlateColor(bCleared ? TwinPalette::TextMuted() : TwinPalette::TextSub()));
	}
	if (TxtTarget)
	{
		TxtTarget->SetText(UTwinViewLibrary::GetEntityName(StationDefs, Alarm.EntityId));
		TxtTarget->SetColorAndOpacity(FSlateColor(TextColor));
	}
	if (TxtMessage)
	{
		// 현장 이상은 차체까지: "F02 태그 미판독 · BODY-003"
		const FText Message = (bField && !Alarm.BodyId.IsNone())
			? FText::Format(LOCTEXT("MsgBody", "{0} · {1}"), Alarm.Message, FText::FromName(Alarm.BodyId))
			: Alarm.Message;
		TxtMessage->SetText(Message);
		TxtMessage->SetColorAndOpacity(FSlateColor(TextColor));
	}
	if (TxtStage)
	{
		const FText StageText =
			Alarm.Stage == EAlarmStage::Seen ? LOCTEXT("Seen", "봤다") :
			Alarm.Stage == EAlarmStage::Cleared ? LOCTEXT("Cleared", "해제") :
			bField ? LOCTEXT("Raised", "발생 · 미확인") : LOCTEXT("Active", "진행 중");
		TxtStage->SetText(Alarm.bTest ? FText::Format(LOCTEXT("Test", "시험 · {0}"), StageText) : StageText);
		TxtStage->SetColorAndOpacity(FSlateColor(bCleared ? TwinPalette::TextMuted() : (bField && Alarm.Stage == EAlarmStage::Raised ? TwinPalette::ErrorBar() : TwinPalette::WarnText())));
	}

	if (BtnLocate)
	{
		// 서버·중계처럼 고를 대상이 없으면 숨김
		const bool bCanLocate = Alarm.EntityId != TEXT("SERVER") && Alarm.EntityId != TEXT("RELAY") && !Alarm.EntityId.IsNone();
		BtnLocate->SetVisibility(bCanLocate ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (BtnSeen)
	{
		// GT-63: 트윈에서는 '봤다'를 보내지 않는다. WBP_AlarmRow에 버튼이 남아 있어 숨기기만 한다
		BtnSeen->SetVisibility(ESlateVisibility::Collapsed);
	}
}

FReply UTwinAlarmRowWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 줄 아무 곳이나 눌러도 대상 고르기 (버튼이 아닌 곳)
	UTwinViewLibrary::SelectEntity(this, Alarm.EntityId);
	return FReply::Handled();
}

void UTwinAlarmRowWidget::HandleLocateClicked()
{
	UTwinViewLibrary::SelectEntity(this, Alarm.EntityId);
}

#undef LOCTEXT_NAMESPACE
