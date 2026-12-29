// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "FactoryTypes.h"
#include "TwinEventRowWidget.generated.h"

class UTextBlock;
class UDataTable;

// 실습 08: 최근 이벤트 한 줄 (WBP_EventRow의 부모). "14:00:17  BODY-003  차체 · 작업 시작"
UCLASS(Abstract)
class FACTORYTWIN_API UTwinEventRowWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

public:
	void SetEvent(const FTwinEvent& InEvent);

protected:
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtTime;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtTarget;  // 차체 ID (BODY-003)

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtText;

private:
	FName BodyId;
};
