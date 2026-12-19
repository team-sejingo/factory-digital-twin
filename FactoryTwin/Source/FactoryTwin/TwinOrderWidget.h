#pragma once
#include "Blueprint/UserWidget.h"
#include "TwinOrderSubsystem.h"
#include "TwinOrderWidget.generated.h"

UCLASS()
class FACTORYTWIN_API UTwinOrderWidget : public UUserWidget
{
    GENERATED_BODY()
protected:
    void NativeConstruct() override;
    void NativeDestruct() override;
    FReply NativeOnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
private:
    UPROPERTY(Transient) TObjectPtr<UTwinOrderSubsystem> Orders;
    UPROPERTY(Transient) TMap<FString,TObjectPtr<UTexture2D>> Textures;
    UPROPERTY(EditDefaultsOnly, Category="Orders")
    TSoftClassPtr<class UTwinRunningOrderCard> RunningCardClass{FSoftObjectPath(TEXT("/Game/UI/Twin/WBP_TwinRunningOrderCard.WBP_TwinRunningOrderCard_C"))};
    UPROPERTY(EditDefaultsOnly, Category="Orders")
    TSoftClassPtr<class UTwinWaitingOrderRow> WaitingRowClass{FSoftObjectPath(TEXT("/Game/UI/Twin/WBP_TwinWaitingOrderRow.WBP_TwinWaitingOrderRow_C"))};
    TOptional<ETwinCarModel> Model;
    TOptional<ETwinCarColor> Color;
    FString Notice;
    FString RunningKey, WaitingKey;      // 바뀐 쪽 목록만 다시 만들려고
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> SuvButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> SedanButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> RedButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> BlueButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> WhiteButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> BlackButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UButton> RegisterButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> SpecName;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> QueuePosition;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> Availability;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> Feedback;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> MissingImage;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> RunningCount;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> WaitingCount;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UImage> PreviewImage;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UNativeWidgetHost> RunningRows;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<class UNativeWidgetHost> WaitingRows;
    UFUNCTION() void SelectSuv();
    UFUNCTION() void SelectSedan();
    UFUNCTION() void SelectRed();
    UFUNCTION() void SelectBlue();
    UFUNCTION() void SelectWhite();
    UFUNCTION() void SelectBlack();
    UFUNCTION() void Submit();
    void CancelWaitingOrder(FString OrderId);
    void ShowNotice(bool bRegistered, const FString& Text);
    void RefreshSelection();
    void RefreshStatus();
};
