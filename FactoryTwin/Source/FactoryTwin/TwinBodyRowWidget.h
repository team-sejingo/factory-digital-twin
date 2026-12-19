// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "SelectionSubsystem.h"
#include "TwinBodyRowWidget.generated.h"

class UBorder;
class UTextBlock;
class UDataTable;

// 실습 08: 왼쪽 목록의 차체 한 줄 (WBP_BodyRow의 부모). "BODY-003   [P2 · 3/6]"
// 자기 차체의 방송만 듣고 자기만 고친다 (스트립 칸과 같은 방식)
UCLASS(Abstract)
class FACTORYTWIN_API UTwinBodyRowWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

public:
	void InitRow(FName InBodyId, UDataTable* InStationDefs);

	UFUNCTION(BlueprintPure, Category = "Twin")
	FName GetBodyId() const { return BodyId; }

	void RefreshBody();

protected:
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> RowBorder;     // 선택되면 연한 남색

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtBody;    // "BODY-003"

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> StateBadge;    // 배지 바탕 (NG는 흰 바탕 + 진한 글자)

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtState;   // "P2 · 3/6" / "합격" / "불합격"

private:
	FName BodyId;

	UPROPERTY()
	TObjectPtr<UDataTable> StationDefs;

	void RefreshSelected();

	UFUNCTION()
	void HandleBodyIdChanged(FName ChangedId);

	UFUNCTION()
	void HandleStationIdChanged(FName ChangedId);

	UFUNCTION()
	void HandleSelectionChanged(const FSelectionTarget& Target);
};
