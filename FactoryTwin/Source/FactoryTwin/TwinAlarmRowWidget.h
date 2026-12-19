// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "FactoryTypes.h"
#include "TwinAlarmRowWidget.generated.h"

class UBorder;
class UButton;
class UTextBlock;
class UDataTable;

// 실습 08: 아래 알림 한 줄 (WBP_AlarmRow의 부모).
// [띠] 14:02:27  P4 의장  데이터 지연 · T-LINK        발생  [위치 보기] [봤다]
UCLASS(Abstract)
class FACTORYTWIN_API UTwinAlarmRowWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

public:
	void SetAlarm(const FTwinAlarm& InAlarm, const UDataTable* StationDefs);

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> RowBorder;      // 줄 바탕

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> SeverityBar;    // 왼쪽 4px 띠 (빨강 · 주황 · 회색)

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtTime;     // "14:02:27"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtTarget;   // "P4 의장"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtMessage;  // "데이터 지연" / "F02 태그 미판독 · BODY-003"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtStage;    // "발생" / "봤다" / "해제" (+ "시험")

	// 없어도 됨: 위치 보기 (대상 고르기)
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> BtnLocate;

	// 없어도 됨: 봤다(SEEN) 버튼. GT-63부터 늘 숨긴다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> BtnSeen;

private:
	FTwinAlarm Alarm;

	UFUNCTION()
	void HandleLocateClicked();
};
