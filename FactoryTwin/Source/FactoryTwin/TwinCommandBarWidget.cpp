// Fill out your copyright notice in the Description page of Project Settings.

#include "TwinCommandBarWidget.h"

void UTwinCommandBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
}
