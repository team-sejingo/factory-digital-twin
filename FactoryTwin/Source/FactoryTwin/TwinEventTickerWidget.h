// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "FactoryTypes.h"
#include "TwinEventTickerWidget.generated.h"

class UPanelWidget;
class UTextBlock;
class UTwinEventRowWidget;

// 실습 08: 아래 오른쪽 최근 이벤트 (WBP_EventTicker의 부모). UI 시안 ⑫. 최신이 위, 최근 50개
UCLASS(Abstract)
class FACTORYTWIN_API UTwinEventTickerWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

public:
	// Class Defaults에서 WBP_EventRow 지정
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Twin")
	TSubclassOf<UTwinEventRowWidget> RowClass;

	UFUNCTION(BlueprintCallable, Category = "Twin")
	void Refresh();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> EventRows;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TxtEmpty;   // "아직 이벤트 없음"

private:
	static constexpr int32 MaxRows = 50;

	UFUNCTION()
	void HandleEventAdded(const FTwinEvent& Event);
};
