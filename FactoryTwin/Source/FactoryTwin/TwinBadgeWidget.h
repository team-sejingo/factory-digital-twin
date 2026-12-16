// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "SelectionSubsystem.h"
#include "TwinBadgeWidget.generated.h"

class UBorder;
class UTextBlock;

// StationActor의 Badge(위젯 컴포넌트)가 이 위젯을 띄우고 BindStation을 부른다.
UCLASS(Abstract)
class FACTORYTWIN_API UTwinBadgeWidget : public UTwinPanelWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Twin")
	void BindStation(FName InStationId);

protected:
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
	bool bWasSimulation=false;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> BadgeBorder;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> TxtBadge;

private:
	FName StationId;

	void RefreshBadge();
	void RefreshSelected();

	UFUNCTION()
	void HandleStationIdChanged(FName ChangedId);

	UFUNCTION()
	void HandleSelectionChanged(const FSelectionTarget& Target);
};
