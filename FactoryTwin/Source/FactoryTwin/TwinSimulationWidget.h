#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TwinSimulationWidget.generated.h"
class UButton; class UTextBlock; class USpinBox; class USlider; class UVerticalBox; class UProgressBar; class UCanvasPanelSlot;
UCLASS()
class FACTORYTWIN_API UTwinSimulationWidget : public UUserWidget
{
    GENERATED_BODY()
protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
private:
    UPROPERTY(Transient) TArray<TObjectPtr<USpinBox>> Times;
    UPROPERTY(Transient) TObjectPtr<USpinBox> Travel;
    UPROPERTY(Transient) TObjectPtr<UButton> Run;
    UPROPERTY(Transient) TObjectPtr<UButton> Replay;
    UPROPERTY(Transient) TObjectPtr<UButton> PlayButton;
    UPROPERTY(Transient) TObjectPtr<UButton> ResetButton;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> PlayLabel;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Message;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Clock;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Completed;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Conditions;
    UPROPERTY(Transient) TObjectPtr<USlider> Timeline;
    UPROPERTY(Transient) TArray<TObjectPtr<UButton>> CountButtons;
    UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ResultValues;
    UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ResultNames;
    UPROPERTY(Transient) TArray<TObjectPtr<UButton>> AxisButtons;
    UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> BarSlots;
    UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> ValueSlots;
    UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> AxisTicks;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> SelectedDetails;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Recommendation;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> RecommendationReason;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> ChartScale;
    UPROPERTY(Transient) TArray<TObjectPtr<UButton>> SpeedButtons;
    UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> UtilValues;
    UPROPERTY(Transient) TArray<TObjectPtr<UProgressBar>> UtilBars;
    FTimerHandle RefreshTimer;
    bool bRefreshing=false;
    bool bWasRequesting=false;
    UTextBlock* Text(const FString& Value,int32 Size=12,bool Bold=false);
    UButton* Button(const FString& Value,bool Primary=false);
    void StyleButton(UButton* Button,bool Active=false);
    USpinBox* Input(float Value);
    void SelectCount(int32 Count);
    void SelectSpeed(float Speed);
    void Refresh();
    UFUNCTION() void RunClicked();
    UFUNCTION() void ReplayClicked();
    UFUNCTION() void PlayClicked();
    UFUNCTION() void ResetClicked();
    UFUNCTION() void SeekChanged(float Value);
    UFUNCTION() void Count1();
    UFUNCTION() void Count2();
    UFUNCTION() void Count3();
    UFUNCTION() void Count4();
    UFUNCTION() void Speed1();
    UFUNCTION() void Speed4();
    UFUNCTION() void Speed8();
    UFUNCTION() void Speed16();
    UFUNCTION() void Speed32();
    UFUNCTION() void Failed(const FString& Reason);
};
