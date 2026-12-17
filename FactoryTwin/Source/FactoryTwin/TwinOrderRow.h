#pragma once
#include "Blueprint/UserWidget.h"
#include "TwinOrderSubsystem.h"
#include "TwinOrderRow.generated.h"

class UBorder;
class UButton;
class UTextBlock;
class UHorizontalBox;

UCLASS(Abstract)
class FACTORYTWIN_API UTwinOrderRow : public UUserWidget
{
    GENERATED_BODY()
protected:
    void ShowOrder(const FTwinOrder& Order);
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> OrderNumber;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> CarDetails;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> PaintFill;
};

UCLASS(Abstract)
class FACTORYTWIN_API UTwinRunningOrderCard : public UTwinOrderRow
{
    GENERATED_BODY()
public:
    void SetOrder(const FTwinOrder& Order);
private:
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> BodyNumber;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> ProgressText;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> Departure;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> P1;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> P2;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> P3;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> P4;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> Inspection;
};

DECLARE_DELEGATE_OneParam(FOnOrderCancelRequested,FString);

UCLASS(Abstract)
class FACTORYTWIN_API UTwinWaitingOrderRow : public UTwinOrderRow
{
    GENERATED_BODY()
public:
    void SetOrder(const FTwinOrder& Order,int32 Position);
    FOnOrderCancelRequested OnCancelRequested;
protected:
    void NativeOnInitialized() override;
private:
    FString OrderId;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> QueueNumber;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> CancelButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UHorizontalBox> ConfirmActions;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> KeepButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> ConfirmButton;
    UFUNCTION() void OpenConfirmation();
    UFUNCTION() void KeepOrder();
    UFUNCTION() void ConfirmCancellation();
};
