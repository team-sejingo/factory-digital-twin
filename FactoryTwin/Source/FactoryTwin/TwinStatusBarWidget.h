// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "TwinStatusBarWidget.generated.h"

class UTextBlock;
class UBorder;

// 실습 06: 위쪽 상태바. WBP_StatusBar의 새 부모 클래스.
// 실습 04의 블루프린트 1초 타이머를 C++로 옮기고, 데이터가 어디서 오는지(MOCK / SERVER)와
// 서버 연결 상태를 함께 보여 준다. TxtLogo · TxtAlarm 은 디자이너 값 그대로 둔다.
UCLASS(Abstract)
class FACTORYTWIN_API UTwinStatusBarWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 디자이너의 위젯 이름이 같아야 함 (실습 04에서 만든 이름 그대로)
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtMode;          // "MOCK" / "SERVER"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtLink;          // "서버 연결" / "서버 끊김" / "연결 중…" / "SIM"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtLastReceive;   // "마지막 갱신 0.4초 전"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtClock;         // "14:02:31 KST"

	// ---- 실습 08 (없어도 빌드됨. WBP에 같은 이름으로 넣으면 채워짐) ----
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TxtRelay;         // "중계 받는 중" / "중계 끊김" / "웹캠 꺼짐" / "중계 꺼짐"

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TxtAlarm;         // "▲ 알림 2" / "알림 없음" (실습 04에서 디자이너 값으로 둔 것)

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> AlarmBadge;          // TxtAlarm을 감싼 배지. 활성 알림이 있으면 주황, 현장 이상 '발생'이 있으면 빨강

private:
	UPROPERTY(Transient) TObjectPtr<class UButton> LiveTab;
	UPROPERTY(Transient) TObjectPtr<class UButton> SimTab;
	UPROPERTY(Transient) TObjectPtr<class UButton> OrderTab;
	UFUNCTION() void OrderClicked();
	void BuildNavigation();
	UFUNCTION() void LiveClicked();
	UFUNCTION() void SimClicked();
	UFUNCTION() void ModeChanged(ETwinViewMode Mode);
	FTimerHandle TickHandle;

	void RefreshAll();
	void RefreshLink();

	UFUNCTION()
	void HandleServerLostChanged(bool bLost);

	UFUNCTION()
	void HandleTick1s();

	void RefreshRelay();
	void RefreshAlarm();

	UFUNCTION()
	void HandleAlarmsChanged();
};
