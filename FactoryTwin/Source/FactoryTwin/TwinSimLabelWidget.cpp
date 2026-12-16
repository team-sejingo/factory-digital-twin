#include "TwinSimLabelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
void UTwinSimLabelWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    auto* Border=WidgetTree->ConstructWidget<UBorder>(); WidgetTree->RootWidget=Border;
    Border->SetBrushColor(FLinearColor(0.01f,0.25f,0.3f,0.95f)); Border->SetPadding(FMargin(5,2));
    Label=WidgetTree->ConstructWidget<UTextBlock>(); Border->AddChild(Label);
    FSlateFontInfo Font=Label->GetFont(); Font.Size=11; Label->SetFont(Font);
    Label->SetJustification(ETextJustify::Center); Label->SetColorAndOpacity(FLinearColor::White);
    SetVisibility(ESlateVisibility::HitTestInvisible);
}
void UTwinSimLabelWidget::SetLabel(const FString& Value){if(Label) Label->SetText(FText::FromString(Value));}
