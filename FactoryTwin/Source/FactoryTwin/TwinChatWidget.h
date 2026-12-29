#pragma once
#include "CoreMinimal.h"
#include "TwinPanelWidget.h"
#include "TwinChatWidget.generated.h"

class UButton; class UTextBlock; class UEditableTextBox; class UScrollBox; class USizeBox; class UBorder; class UCanvasPanelSlot;
class UTwinChatSubsystem;

// 현장 관제 오른쪽 아래의 챗봇. 3D를 덜 가리려고 평소에는 로봇 버튼만 보인다.
// 누르면 왼쪽으로 한 줄 질문창이 펼쳐지고, 마지막 질문과 답만 위에 잠깐 떴다 사라진다.
// 오른쪽 패널이 열려 있으면 그 왼쪽에, 닫히면 화면 오른쪽 끝에 붙는다.
UCLASS()
class FACTORYTWIN_API UTwinChatWidget : public UTwinPanelWidget
{
    GENERATED_BODY()
public:
    // Root: 오른쪽 패널이 접혔는지 물어볼 화면. InSlot: 이 위젯이 놓인 자리
    void Dock(UTwinPanelWidget* Root, UCanvasPanelSlot* InSlot);
protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
    virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
private:
    UPROPERTY(Transient) TObjectPtr<USizeBox> Bar;             // 한 줄 질문창
    UPROPERTY(Transient) TObjectPtr<UBorder> Answer;           // 마지막 질문과 답
    UPROPERTY(Transient) TObjectPtr<UScrollBox> AnswerScroll;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> AskedText;
    UPROPERTY(Transient) TObjectPtr<UTextBlock> AnswerText;
    UPROPERTY(Transient) TObjectPtr<UEditableTextBox> Input;
    UPROPERTY(Transient) TObjectPtr<UButton> SendButton;
    UPROPERTY(Transient) TObjectPtr<UButton> ToggleButton;
    UPROPERTY(Transient) TObjectPtr<UWidget> BotIcon;      // 닫혀 있을 때: 로봇 얼굴
    UPROPERTY(Transient) TObjectPtr<UWidget> CloseIcon;    // 열려 있을 때: X
    UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> DockSlot;
    TWeakObjectPtr<UTwinPanelWidget> DockRoot;
    float RightGap = 0.0f;     // 화면 오른쪽 끝에서 떨어진 거리
    float AnswerLeft = 0.0f;   // 답이 사라질 때까지 남은 초
    bool bOpen = false;

    UTwinChatSubsystem* GetChat() const;
    float TargetGap() const;
    void PlaceDock();
    void SetOpen(bool bNewOpen);
    void Submit();
    void Refresh();
    class UCanvasPanel* MakeIcon(class UOverlay* Parent);
    void AddShape(class UCanvasPanel* Icon, FVector2D Pos, FVector2D Size, float Radius, const FLinearColor& Color, float Angle = 0.0f);
    void ShowAnswer();
    void HideAnswer();
    UTextBlock* Text(const FString& Value, int32 Size, bool Bold = false);
    UFUNCTION() void ToggleClicked();
    UFUNCTION() void SendClicked();
    UFUNCTION() void InputCommitted(const FText& Value, ETextCommit::Type Method);
};
