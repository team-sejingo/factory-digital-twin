#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TwinSimLabelWidget.generated.h"
class UTextBlock;
UCLASS()
class FACTORYTWIN_API UTwinSimLabelWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetLabel(const FString& Value);
protected:
    virtual void NativeOnInitialized() override;
private:
    UPROPERTY(Transient) TObjectPtr<UTextBlock> Label;
};
