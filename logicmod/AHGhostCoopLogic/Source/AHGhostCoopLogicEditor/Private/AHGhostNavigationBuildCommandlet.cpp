#include "AHGhostNavigationBuildCommandlet.h"
#include "RafikMeshBuild.h"
#include "Misc/Parse.h"
#include "AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/SizeBox.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Framework/Application/SlateApplication.h"
#include "Interfaces/ISlateRHIRendererModule.h"
#include "Modules/ModuleManager.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_VariableSet.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_CallFunction.h"
#include "K2Node_IfThenElse.h"
#include "Kismet/KismetInputLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionPixelNormalWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "UObject/UnrealType.h"
#include "Engine/Font.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "WidgetBlueprint.h"
#include "Misc/PackageName.h"
#include "Settings/ProjectPackagingSettings.h"
#include "UObject/Package.h"

namespace
{
bool SaveAsset(UPackage* Package,UObject* Asset)
{
    FAssetRegistryModule::AssetCreated(Asset);
    Package->MarkPackageDirty();
    const FString File=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
    return UPackage::SavePackage(Package,Asset,RF_Public|RF_Standalone,*File,GError,nullptr,false,true,SAVE_NoError);
}
bool BuildBackKey(UWidgetBlueprint* Widget)
{
    auto* Signature=UUserWidget::StaticClass()->FindFunctionByName(TEXT("OnPreviewKeyDown"));
    auto* Graph=FBlueprintEditorUtils::CreateNewGraph(Widget,TEXT("OnPreviewKeyDown"),UEdGraph::StaticClass(),UEdGraphSchema_K2::StaticClass());
    if (!Signature || !Graph) return false;
    FBlueprintEditorUtils::AddFunctionGraph(Widget,Graph,false,UUserWidget::StaticClass());
    auto* Schema=CastChecked<UEdGraphSchema_K2>(Graph->GetSchema());
    UK2Node_FunctionEntry* Entry=nullptr; UK2Node_FunctionResult* Result=nullptr;
    for (auto* Node : Graph->Nodes)
    {
        if (auto* Value=Cast<UK2Node_FunctionEntry>(Node)) Entry=Value;
        if (auto* Value=Cast<UK2Node_FunctionResult>(Node)) Result=Value;
    }
    if (!Entry || !Result) return false;
    Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then)->BreakAllPinLinks();
    auto Call=[&](UClass* Owner,const TCHAR* Name)
    {
        auto* Node=NewObject<UK2Node_CallFunction>(Graph); Graph->AddNode(Node,true,false); Node->CreateNewGuid();
        Node->SetFromFunction(Owner->FindFunctionByName(Name)); Node->AllocateDefaultPins(); return Node;
    };
    auto* GetKey=Call(UKismetInputLibrary::StaticClass(),TEXT("GetKey"));
    auto* Equals=Call(UKismetInputLibrary::StaticClass(),TEXT("EqualEqual_KeyKey"));
    Schema->TrySetDefaultValue(*Equals->FindPinChecked(TEXT("B")),TEXT("Escape"));
    auto* Branch=NewObject<UK2Node_IfThenElse>(Graph); Graph->AddNode(Branch,true,false); Branch->CreateNewGuid(); Branch->AllocateDefaultPins();
    auto* Set=NewObject<UK2Node_VariableSet>(Graph); Graph->AddNode(Set,true,false); Set->CreateNewGuid();
    Set->VariableReference.SetSelfMember(TEXT("Request")); Set->AllocateDefaultPins(); Set->FindPinChecked(TEXT("Request"))->DefaultValue=TEXT("1");
    auto* Handled=Call(UWidgetBlueprintLibrary::StaticClass(),TEXT("Handled"));
    auto* Unhandled=Call(UWidgetBlueprintLibrary::StaticClass(),TEXT("Unhandled"));
    auto* Other=NewObject<UK2Node_FunctionResult>(Graph); Graph->AddNode(Other,true,false); Other->CreateNewGuid();
    Other->FunctionReference=Result->FunctionReference; Other->AllocateDefaultPins();
    auto Link=[&](UEdGraphPin* A,UEdGraphPin* B) { return Schema->TryCreateConnection(A,B); };
    auto* KeyEventPin=Entry->FindPin(TEXT("InKeyEvent"));
    auto* InputPin=GetKey->FindPin(TEXT("Input"));
    if (!KeyEventPin || !InputPin) return false;
    return Link(KeyEventPin,InputPin) &&
        Link(GetKey->GetReturnValuePin(),Equals->FindPinChecked(TEXT("A"))) &&
        Link(Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then),Branch->GetExecPin()) &&
        Link(Equals->GetReturnValuePin(),Branch->GetConditionPin()) &&
        Link(Branch->GetThenPin(),Set->FindPinChecked(UEdGraphSchema_K2::PN_Execute)) &&
        Link(Set->FindPinChecked(UEdGraphSchema_K2::PN_Then),Result->FindPinChecked(UEdGraphSchema_K2::PN_Execute)) &&
        Link(Handled->GetReturnValuePin(),Result->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue)) &&
        Link(Branch->GetElsePin(),Other->FindPinChecked(UEdGraphSchema_K2::PN_Execute)) &&
        Link(Unhandled->GetReturnValuePin(),Other->FindPinChecked(UEdGraphSchema_K2::PN_ReturnValue));
}
bool BuildMenu()
{
    UPackage* Package=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/WBP_GhostMenu"));
    UWidgetBlueprint* Widget=CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
        UUserWidget::StaticClass(),Package,TEXT("WBP_GhostMenu"),BPTYPE_Normal,
        UWidgetBlueprint::StaticClass(),UWidgetBlueprintGeneratedClass::StaticClass()));
    FEdGraphPinType Integer; Integer.PinCategory=UEdGraphSchema_K2::PC_Int;
    FBlueprintEditorUtils::AddMemberVariable(Widget,TEXT("Request"),Integer,TEXT("0"));
    auto* Root=Widget->WidgetTree->ConstructWidget<UBorder>();
    Root->SetBrushColor(FLinearColor(.012f,.012f,.012f,.90f)); Root->SetPadding(FMargin(24));
    auto* Frame=Widget->WidgetTree->ConstructWidget<USizeBox>();
    Frame->SetWidthOverride(960); Frame->SetHeightOverride(720); Frame->AddChild(Root);
    auto* Scale=Widget->WidgetTree->ConstructWidget<UScaleBox>();
    Scale->SetStretch(EStretch::ScaleToFit); Scale->SetStretchDirection(EStretchDirection::Both);
    Scale->AddChild(Frame); Widget->WidgetTree->RootWidget=Scale;
    auto* Rows=Widget->WidgetTree->ConstructWidget<UVerticalBox>(); Root->AddChild(Rows);
    auto* Body=Widget->WidgetTree->ConstructWidget<UVerticalBox>();
    UObject* Font=LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto"));
    auto Text=[&](const FString& Name,const FString& Label,int32 Size)
    {
        auto* Value=Widget->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),FName(*Name));
        Value->bIsVariable=true; Value->SetFont(FSlateFontInfo(Font,Size,TEXT("Regular")));
        Value->SetText(FText::FromString(Label)); Value->SetAutoWrapText(true);
        Value->SetColorAndOpacity(FSlateColor(FLinearColor(.82f,.80f,.74f,1))); return Value;
    };
    auto Box=[&](const FString& Name,UWidget* Child,float Height)
    {
        auto* Value=Widget->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),FName(*Name));
        Value->bIsVariable=true; Value->SetMinDesiredHeight(Height); Value->AddChild(Child);
        return Value;
    };
    auto Panel=[&](const TCHAR* Name)
    {
        auto* Value=Widget->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(),Name);
        Value->bIsVariable=true; Body->AddChildToVerticalBox(Value); return Value;
    };
    TArray<UButton*> Buttons; TArray<int32> ActionIds;
    auto Button=[&](const FString& Name,const FString& Label,int32 Action)
    {
        auto* Value=Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(),FName(*Name));
        Value->bIsVariable=true;
        auto Style=Value->WidgetStyle;
        FSlateBrush Brush; Brush.DrawAs=ESlateBrushDrawType::Box; Brush.TintColor=FSlateColor(FLinearColor::White);
        Style.SetNormal(Brush); Style.SetHovered(Brush); Style.SetPressed(Brush);
        Style.Hovered.TintColor=FSlateColor(FLinearColor(1.5f,.32f,.24f,1));
        Style.Pressed.TintColor=FSlateColor(FLinearColor(.7f,.1f,.08f,1));
        Style.NormalPadding=FMargin(0); Style.PressedPadding=FMargin(0);
        Value->SetStyle(Style); Value->SetBackgroundColor(FLinearColor(.025f,.025f,.025f,1));
        auto* Caption=Text(Action>=200 ? FString::Printf(TEXT("TeleportLabel%d"),Action-200) : TEXT("Label")+Name,Label,18);
        Caption->SetAutoWrapText(false); Caption->SetJustification(ETextJustify::Center);
        auto* Slot=CastChecked<UButtonSlot>(Value->AddChild(Caption));
        Slot->SetHorizontalAlignment(HAlign_Fill); Slot->SetVerticalAlignment(VAlign_Center); Slot->SetPadding(FMargin(8,4));
        Buttons.Add(Value); ActionIds.Add(Action); return Value;
    };
    auto Action=[&](int32 Id,const TCHAR* Label,float Height=40.f)
    {
        return Box(FString::Printf(TEXT("ActionRow%d"),Id),Button(FString::Printf(TEXT("Action%d"),Id),Label,Id),Height);
    };
    auto Add=[&](UVerticalBox* Parent,UWidget* Child,float Bottom=2.f)
    { Parent->AddChildToVerticalBox(Child)->SetPadding(FMargin(0,0,0,Bottom)); };
    auto Pair=[&](UVerticalBox* Parent,const TCHAR* Name,int32 First,const TCHAR* A,const TCHAR* B)
    {
        auto* PairRow=Widget->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(),Name);
        PairRow->bIsVariable=true;
        for (int32 Index=0;Index<2;++Index)
        {
            auto* Slot=PairRow->AddChildToHorizontalBox(Action(First+Index,Index ? B : A,40));
            Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Slot->SetPadding(FMargin(Index ? 2 : 0,0,Index ? 0 : 2,0));
        }
        Add(Parent,PairRow,4);
    };
    Add(Rows,Text(TEXT("Title"),TEXT("МУЛЬТИПЛЕЕР"),26),4);
    Add(Rows,Box(TEXT("StatusBox"),Text(TEXT("StatusText"),TEXT("Нет подключения"),14),26),0);
    auto* Notice=Text(TEXT("NoticeText"),TEXT(""),12);
    Notice->SetColorAndOpacity(FSlateColor(FLinearColor(1,.48f,.36f,1)));
    Add(Rows,Box(TEXT("NoticeBox"),Notice,36),0);
    auto* Tabs=Widget->WidgetTree->ConstructWidget<UHorizontalBox>();
    const TCHAR* TabLabels[]={TEXT("Сессия"),TEXT("Игроки"),TEXT("Кастомизация")};
    for (int32 Index=0;Index<3;++Index)
    {
        auto* Slot=Tabs->AddChildToHorizontalBox(Action(21+Index,TabLabels[Index],42));
        Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Slot->SetPadding(FMargin(2,0));
    }
    Add(Rows,Tabs,4); Add(Rows,Text(TEXT("PageTitle"),TEXT("СЕССИЯ"),18),4);
    auto* Scroll=Widget->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(),TEXT("ContentScroll"));
    Scroll->bIsVariable=true; Scroll->SetAllowOverscroll(false); Scroll->SetAlwaysShowScrollbar(false);
    Scroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
    Scroll->SetScrollbarThickness(FVector2D(5,5)); Scroll->AddChild(Body);
    Rows->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    auto Field=[&](UVerticalBox* Parent,const TCHAR* Name,const TCHAR* Caption,const TCHAR* Hint)
    {
        auto* Input=Widget->WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),FName(*(FString(Name)+TEXT("Input"))));
        Input->bIsVariable=true; Input->WidgetStyle.SetFont(FSlateFontInfo(Font,18,TEXT("Regular")));
        Input->WidgetStyle.SetPadding(FMargin(10,5));
        Input->WidgetStyle.SetForegroundColor(FSlateColor(FLinearColor(.82f,.80f,.74f,1)));
        FSlateBrush Brush; Brush.DrawAs=ESlateBrushDrawType::Box; Brush.TintColor=FSlateColor(FLinearColor(.025f,.025f,.025f,.85f));
        Input->WidgetStyle.SetBackgroundImageNormal(Brush); Input->WidgetStyle.SetBackgroundImageHovered(Brush);
        Input->WidgetStyle.SetBackgroundImageFocused(Brush); Input->SetHintText(FText::FromString(Hint));
        auto* Content=Widget->WidgetTree->ConstructWidget<UVerticalBox>();
        Content->AddChildToVerticalBox(Text(FString(Name)+TEXT("Caption"),Caption,12));
        Content->AddChildToVerticalBox(Box(FString(Name)+TEXT("Field"),Input,40));
        Add(Parent,Box(FString(Name)+TEXT("Row"),Content,62),4);
    };
    auto* Session=Panel(TEXT("SessionPanel"));
    Pair(Session,TEXT("IntentRow"),33,TEXT("Создать"),TEXT("Подключиться"));
    Add(Session,Box(TEXT("SessionDetailBox"),Text(TEXT("SessionDetail"),TEXT("Задайте код комнаты. Передайте другу код и свой IP."),14),64),4);
    Field(Session,TEXT("LanAddress"),TEXT("Адрес хоста"),TEXT("Например: 192.168.1.10:47777"));
    Field(Session,TEXT("LanRoom"),TEXT("Код комнаты · одинаковый у всех участников"),TEXT("От 4 до 128 символов"));
    Add(Session,Action(36,TEXT("СОЗДАТЬ LAN-СЕРВЕР")));
    Add(Session,Action(39,TEXT("Покинуть сессию")));
    auto* Players=Panel(TEXT("PlayersPanel"));
    Add(Players,Box(TEXT("PlayersHintBox"),Text(TEXT("PlayersHint"),TEXT("Нажмите «Телепортироваться» справа от нужного напарника."),12),28),0);
    Add(Players,Action(41,TEXT("Показывать напарников: ВКЛ"),40));
    for (int32 Index=0;Index<7;++Index)
    {
        auto* Row=Widget->WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* Caption=Text(FString::Printf(TEXT("ItemLabel%d"),Index),TEXT(""),18);
        Caption->SetAutoWrapText(false);
        Caption->SetClipping(EWidgetClipping::ClipToBounds);
        auto* NameSlot=Row->AddChildToHorizontalBox(Caption);
        NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); NameSlot->SetVerticalAlignment(VAlign_Center);
        NameSlot->SetPadding(FMargin(8,0));
        auto* Teleport=Button(FString::Printf(TEXT("Teleport%d"),Index),TEXT("Телепортироваться"),200+Index);
        auto* ActionBox=Box(FString::Printf(TEXT("TeleportBox%d"),Index),Teleport,40); ActionBox->SetMinDesiredWidth(244);
        Row->AddChildToHorizontalBox(ActionBox);
        Add(Players,Box(FString::Printf(TEXT("ItemRow%d"),Index),Row,40));
    }
    Add(Players,Box(TEXT("PlayersDetailBox"),Text(TEXT("PlayersDetail"),TEXT(""),12),36),0);
    auto* Custom=Panel(TEXT("CustomizationPanel"));
    Field(Custom,TEXT("Name"),TEXT("Ник · 1–24 символа"),TEXT("Ваш ник для других игроков"));
    Add(Custom,Action(40,TEXT("Сохранить ник")));
    Add(Custom,Box(TEXT("NameNoticeBox"),Text(TEXT("NameNotice"),TEXT("Ник изменится у всех участников после сохранения."),12),30),12);
    Add(Custom,Text(TEXT("SkinTitle"),TEXT("ОБЛИК"),18),4);
    Add(Custom,Action(51,TEXT("П-3"))); Add(Custom,Action(52,TEXT("Лариса"))); Add(Custom,Action(53,TEXT("Рафик")));
    Add(Custom,Box(TEXT("SkinHintBox"),Text(TEXT("SkinHint"),TEXT("Облик сохраняется автоматически и виден другим игрокам."),12),36),0);
    Rows->AddChildToVerticalBox(Action(1,TEXT("ЗАКРЫТЬ МЕНЮ   /   HOME"),42))->SetPadding(FMargin(0,8,0,0));
    for (const TCHAR* Name : {TEXT("LanAddressRow"),TEXT("ActionRow39"),
         TEXT("PlayersPanel"),TEXT("CustomizationPanel")})
        Widget->WidgetTree->FindWidget(Name)->SetVisibility(ESlateVisibility::Collapsed);
    FKismetEditorUtilities::CompileBlueprint(Widget);
    UEdGraph* Graph=FBlueprintEditorUtils::FindEventGraph(Widget);
    if (!Graph) return false;
    auto* Schema=CastChecked<UEdGraphSchema_K2>(Graph->GetSchema());
    for (int32 Index=0;Index<Buttons.Num();++Index)
    {
        auto* Property=FindFProperty<FObjectProperty>(Widget->GeneratedClass,Buttons[Index]->GetFName());
        auto* Delegate=FindFProperty<FMulticastDelegateProperty>(UButton::StaticClass(),TEXT("OnClicked"));
        if (!Property || !Delegate) return false;
        auto* Event=NewObject<UK2Node_ComponentBoundEvent>(Graph);
        Graph->AddNode(Event,true,false); Event->CreateNewGuid(); Event->InitializeComponentBoundEventParams(Property,Delegate); Event->AllocateDefaultPins();
        auto* Set=NewObject<UK2Node_VariableSet>(Graph);
        Graph->AddNode(Set,true,false); Set->CreateNewGuid(); Set->VariableReference.SetSelfMember(TEXT("Request")); Set->AllocateDefaultPins();
        Set->FindPinChecked(TEXT("Request"))->DefaultValue=FString::FromInt(ActionIds[Index]);
        if (!Schema->TryCreateConnection(Event->FindPinChecked(UEdGraphSchema_K2::PN_Then),Set->FindPinChecked(UEdGraphSchema_K2::PN_Execute))) return false;
    }
    if (!BuildBackKey(Widget)) return false;
    FKismetEditorUtilities::CompileBlueprint(Widget);
    if (Widget->Status==BS_Error) return false;
    auto* Instance=NewObject<UUserWidget>(GetTransientPackage(),Widget->GeneratedClass);
    if (!Instance->Initialize()) return false;
    auto* Request=FindFProperty<FIntProperty>(Instance->GetClass(),TEXT("Request"));
    if (!Request) return false;
    for (int32 Index=0;Index<Buttons.Num();++Index)
    {
        auto* Value=Cast<UButton>(Instance->GetWidgetFromName(Buttons[Index]->GetFName()));
        if (!Value) return false;
        Request->SetPropertyValue_InContainer(Instance,0); Value->OnClicked.Broadcast();
        if (Request->GetPropertyValue_InContainer(Instance)!=ActionIds[Index]) return false;
    }
    for (const TCHAR* Name : {TEXT("NameInput"),TEXT("LanRoomInput"),TEXT("LanAddressInput")})
        if (!Cast<UEditableTextBox>(Instance->GetWidgetFromName(Name))) return false;
    Request->SetPropertyValue_InContainer(Instance,0);
    const auto Back=Instance->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::Escape,FModifierKeysState(),0,false,0,0));
    if (!Back.NativeReply.IsEventHandled() || Request->GetPropertyValue_InContainer(Instance)!=1) return false;
    Request->SetPropertyValue_InContainer(Instance,0);
    const auto Typing=Instance->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::A,FModifierKeysState(),0,false,0,0));
    if (Typing.NativeReply.IsEventHandled() || Request->GetPropertyValue_InContainer(Instance)!=0) return false;
    auto Show=[&](const TCHAR* Name,bool Visible)
    { Instance->GetWidgetFromName(Name)->SetVisibility(Visible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); };
    auto Label=[&](const TCHAR* Name,const FString& Value)
    { CastChecked<UTextBlock>(Instance->GetWidgetFromName(Name))->SetText(FText::FromString(Value)); };
    auto Tint=[&](const TCHAR* Name,bool Selected)
    { CastChecked<UButton>(Instance->GetWidgetFromName(Name))->SetBackgroundColor(Selected ? FLinearColor(.55f,.025f,.02f,1) : FLinearColor(.025f,.025f,.025f,1)); };
    FWidgetRenderer Renderer(true); auto SlateWidget=Instance->TakeWidget();
    auto Render=[&](const TCHAR* File,float PhysicalScale=1.f,float DPI=1.f)
    {
        const int32 Width=FMath::RoundToInt(960*PhysicalScale),Height=FMath::RoundToInt(720*PhysicalScale);
        const FVector2D DrawSize(Width,Height);
        auto* Target=Renderer.DrawWidget(SlateWidget,DrawSize);
        // ScaleBox and wrapped text settle over multiple layout passes.
        for (int32 Pass=0;Pass<3;++Pass)
        {
            Instance->ForceLayoutPrepass(); Renderer.DrawWidget(Target,SlateWidget,DPI,DrawSize,0);
            FlushRenderingCommands();
        }
        TArray<FColor> Pixels; FReadSurfaceDataFlags Flags; Flags.SetLinearToGamma(false);
        if (!Target || !Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags)) return false;
        TArray<uint8> PNG; FImageUtils::CompressImageArray(Width,Height,Pixels,PNG);
        if (!FFileHelper::SaveArrayToFile(PNG,*(FPaths::ProjectSavedDir()/File))) return false;
        const float FontScale=Instance->GetWidgetFromName(TEXT("Title"))->GetPaintSpaceGeometry().GetAccumulatedLayoutTransform().GetScale();
        if (!FMath::IsNearlyEqual(FontScale,PhysicalScale,.005f))
        { UE_LOG(LogTemp,Error,TEXT("Font raster scale mismatch in %s: %.3f vs %.3f"),File,FontScale,PhysicalScale); return false; }
        auto Visible=[&](UWidget* Value)
        {
            for (auto* Node=Value;Node;Node=Node->GetParent())
                if (Node->GetVisibility()==ESlateVisibility::Collapsed) return false;
            return true;
        };
        const auto ScrollGeometry=Instance->GetWidgetFromName(TEXT("ContentScroll"))->GetPaintSpaceGeometry();
        bool Fits=true;
        Instance->WidgetTree->ForEachWidget([&](UWidget* Value)
        {
            if (!Visible(Value)) return;
            const auto Geometry=Value->GetPaintSpaceGeometry();
            bool InScroll=false;
            for (auto* Node=Value;Node;Node=Node->GetParent()) if (Node->IsA<UScrollBox>()) InScroll=true;
            const float Top=Geometry.GetAbsolutePosition().Y,Bottom=Top+Geometry.GetAbsoluteSize().Y;
            if (InScroll && (Top<ScrollGeometry.GetAbsolutePosition().Y ||
                Bottom>ScrollGeometry.GetAbsolutePosition().Y+ScrollGeometry.GetAbsoluteSize().Y)) return;
            if (Value->IsA<UTextBlock>() || Value->IsA<UEditableTextBox>() || Value->IsA<UButton>())
                if (Geometry.GetLocalSize().Y+.5f<Value->GetDesiredSize().Y)
                { UE_LOG(LogTemp,Error,TEXT("Text height clipped in %s: %s has %.2f, needs %.2f"),File,*Value->GetName(),Geometry.GetLocalSize().Y,Value->GetDesiredSize().Y); Fits=false; }
            if (!InScroll && Value->IsA<UButton>() && Bottom>Height+.5f)
            { UE_LOG(LogTemp,Error,TEXT("Fixed menu controls overflow in %s"),File); Fits=false; }
        });
        return Fits;
    };
    Tint(TEXT("Action21"),true); Tint(TEXT("Action33"),true);
    if (!Render(TEXT("GhostMenu-preview.png"))) return false;
    Show(TEXT("LanAddressRow"),true);
    Label(TEXT("LabelAction36"),TEXT("ПОДКЛЮЧИТЬСЯ")); Tint(TEXT("Action33"),false); Tint(TEXT("Action34"),true);
    Label(TEXT("SessionDetail"),TEXT("Введите адрес хоста и общий код комнаты."));
    if (!Render(TEXT("GhostLanJoin-preview.png"))) return false;
    Show(TEXT("LanAddressRow"),false); Show(TEXT("LanRoomRow"),false); Show(TEXT("IntentRow"),false); Show(TEXT("ActionRow36"),false);
    Show(TEXT("ActionRow39"),true);
    Label(TEXT("StatusText"),TEXT("LAN · Подключено · 2/8"));
    Label(TEXT("SessionDetail"),TEXT("Персонажи напарников: 0/1. Ваш персонаж готов. Ожидание координат напарников."));
    if (!Render(TEXT("GhostSession-preview.png"))) return false;
    Show(TEXT("SessionPanel"),false); Show(TEXT("PlayersPanel"),true);
    Tint(TEXT("Action21"),false); Tint(TEXT("Action22"),true); Label(TEXT("PageTitle"),TEXT("ИГРОКИ"));
    Label(TEXT("StatusText"),TEXT("LAN · Подключено · 8/8"));
    Label(TEXT("PlayersDetail"),TEXT("Персонажи напарников: 7/7. Ваш персонаж готов."));
    for (int32 Index=0;Index<7;++Index)
    {
        Label(*FString::Printf(TEXT("ItemLabel%d"),Index),FString::Printf(TEXT("Игрок %d · %s"),Index+1,Index==6 ? TEXT("другая карта") : TEXT("в игре")));
        Instance->GetWidgetFromName(*FString::Printf(TEXT("Teleport%d"),Index))->SetIsEnabled(Index!=6);
    }
    if (!Render(TEXT("GhostPlayers-preview.png"))) return false;
    for (int32 Index=0;Index<7;++Index)
    {
        const auto NameGeometry=Instance->GetWidgetFromName(*FString::Printf(TEXT("ItemLabel%d"),Index))->GetPaintSpaceGeometry();
        const auto ButtonGeometry=Instance->GetWidgetFromName(*FString::Printf(TEXT("Teleport%d"),Index))->GetPaintSpaceGeometry();
        if (ButtonGeometry.GetAbsolutePosition().X<NameGeometry.GetAbsolutePosition().X+NameGeometry.GetAbsoluteSize().X ||
            FMath::Abs((ButtonGeometry.GetAbsolutePosition().Y+ButtonGeometry.GetAbsoluteSize().Y*.5f)-
                       (NameGeometry.GetAbsolutePosition().Y+NameGeometry.GetAbsoluteSize().Y*.5f))>1.f)
        { UE_LOG(LogTemp,Error,TEXT("Teleport action is not aligned beside player %d"),Index); return false; }
    }
    if (!Render(TEXT("GhostPlayers-720p.png"),.85f,1.25f) ||
        !Render(TEXT("GhostPlayers-1440p.png"),4.f/3.f,1.5f) ||
        !Render(TEXT("GhostPlayers-4k.png"),1.5f,2.f)) return false;
    TArray<TPair<UTextBlock*,FSlateFontInfo>> NormalFonts;
    Instance->WidgetTree->ForEachWidget([&](UWidget* Value)
    {
        if (auto* Block=Cast<UTextBlock>(Value))
        {
            NormalFonts.Emplace(Block,Block->Font);
            auto Large=Block->Font; Large.Size=FMath::CeilToInt(Large.Size*1.35f); Block->SetFont(Large);
        }
    });
    Label(TEXT("ItemLabel0"),TEXT("Друфй gypq · в игре"));
    if (!Render(TEXT("GhostPlayers-font-stress.png"),1.f,1.25f)) return false;
    CastChecked<UScrollBox>(Instance->GetWidgetFromName(TEXT("ContentScroll")))->ScrollToEnd();
    if (!Render(TEXT("GhostPlayers-font-stress-end.png"),1.f,1.25f)) return false;
    CastChecked<UScrollBox>(Instance->GetWidgetFromName(TEXT("ContentScroll")))->ScrollToStart();
    for (const auto& FontEntry : NormalFonts) FontEntry.Key->SetFont(FontEntry.Value);
    Show(TEXT("PlayersPanel"),false); Show(TEXT("CustomizationPanel"),true);
    Tint(TEXT("Action22"),false); Tint(TEXT("Action23"),true); Tint(TEXT("Action53"),true);
    Label(TEXT("PageTitle"),TEXT("КАСТОМИЗАЦИЯ")); Label(TEXT("NameNotice"),TEXT("Ник сохранён"));
    CastChecked<UEditableTextBox>(Instance->GetWidgetFromName(TEXT("NameInput")))->SetText(FText::FromString(TEXT("Советский Рафик")));
    if (!Render(TEXT("GhostCustomization-preview.png"))) return false;
    UE_LOG(LogTemp,Display,TEXT("Home self-test: %d button events, five independent inputs, layout-scaled glyphs at 720p/1440p/4K and fractional DPI; natural text heights and 35 percent font stress including scroll end"),Buttons.Num());
    return SaveAsset(Package,Widget);
}
bool BuildAfterimage()
{
    // Atomic Heart's D3D11 translucent pass does not bind the stock UE4.27
    // material's expected resource table (reported crash: slot 2, RVA 2A34985).
    // A dithered mask fades in the opaque/base pass instead. Use a new asset
    // name so a new DLL paired with an old PAK fails closed before any draw.
    UPackage* Package=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/M_GhostAfterimageMasked"));
    UMaterial* Material=NewObject<UMaterial>(Package,TEXT("M_GhostAfterimageMasked"),RF_Public|RF_Standalone);
    Material->BlendMode=BLEND_Masked;
    Material->DitherOpacityMask=true;
    Material->SetShadingModel(MSM_Unlit);
    Material->bDisableDepthTest=false;
    Material->bUsedWithSkeletalMesh=true;
    Material->bUsedWithMorphTargets=true;
    auto* Tint=NewObject<UMaterialExpressionVectorParameter>(Material);
    Tint->ParameterName=TEXT("Tint"); Tint->DefaultValue=FLinearColor(.12f,.95f,.85f,1);
    Material->Expressions.Add(Tint); Material->EmissiveColor.Expression=Tint;
    auto* Opacity=NewObject<UMaterialExpressionScalarParameter>(Material);
    Opacity->ParameterName=TEXT("Opacity"); Opacity->DefaultValue=0;
    Material->Expressions.Add(Opacity); Material->OpacityMask.Expression=Opacity;
    Material->PostEditChange();
    if (Material->GetBlendMode()!=BLEND_Masked || !Material->DitherOpacityMask || Material->bDisableDepthTest ||
        !Material->bUsedWithSkeletalMesh || !Material->bUsedWithMorphTargets ||
        !Material->GetShadingModels().HasShadingModel(MSM_Unlit)) return false;
    UE_LOG(LogTemp,Display,TEXT("Ghost afterimage material self-test: masked unlit skin, dithered opacity, depth testing; no translucent pass"));
    return SaveAsset(Package,Material);
}
bool BuildOpaqueWeapon()
{
    UPackage* Package=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/M_GhostWeaponOpaque"));
    UMaterial* Material=NewObject<UMaterial>(Package,TEXT("M_GhostWeaponOpaque"),RF_Public|RF_Standalone);
    // The masked depth path keeps textured weapon surfaces stable when
    // viewed up close. Keep the mask fully covered for the visible slots.
    Material->BlendMode=BLEND_Masked;
    Material->DitherOpacityMask=true;
    Material->bDisableDepthTest=false;
    Material->bUsedWithSkeletalMesh=true;
    Material->SetShadingModel(MSM_Unlit);
    auto* Color=NewObject<UMaterialExpressionVectorParameter>(Material);
    Color->ParameterName=TEXT("FallbackColor");
    Color->DefaultValue=FLinearColor(.075f,.095f,.11f);
    Material->Expressions.Add(Color);
    auto* Opacity=NewObject<UMaterialExpressionScalarParameter>(Material);
    Opacity->ParameterName=TEXT("WeaponOpacity");
    Opacity->DefaultValue=1;
    Material->Expressions.Add(Opacity);
    Material->OpacityMask.Connect(0,Opacity);
    auto* UseTextures=NewObject<UMaterialExpressionScalarParameter>(Material);
    UseTextures->ParameterName=TEXT("UseOriginalTextures");
    UseTextures->DefaultValue=0;
    Material->Expressions.Add(UseTextures);
    auto* Diffuse=NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
    Diffuse->ParameterName=TEXT("Diffuse");
    Diffuse->Texture=LoadObject<UTexture2D>(nullptr,TEXT("/Engine/EngineMaterials/DefaultDiffuse.DefaultDiffuse"));
    if (!Diffuse->Texture) return false;
    Diffuse->AutoSetSampleType();
    Diffuse->AutomaticViewMipBias=false;
    auto* CoarseMip=NewObject<UMaterialExpressionScalarParameter>(Material);
    CoarseMip->ParameterName=TEXT("TextureMipBias");
    CoarseMip->DefaultValue=0;
    Material->Expressions.Add(CoarseMip);
    Diffuse->MipValueMode=TMVM_MipBias;
    Diffuse->MipValue.Connect(0,CoarseMip);
    Material->Expressions.Add(Diffuse);
    auto* BaseColor=NewObject<UMaterialExpressionLinearInterpolate>(Material);
    BaseColor->A.Connect(0,Color);
    BaseColor->B.Connect(0,Diffuse);
    BaseColor->Alpha.Connect(0,UseTextures);
    Material->Expressions.Add(BaseColor);
    auto* Normal=NewObject<UMaterialExpressionPixelNormalWS>(Material);
    Material->Expressions.Add(Normal);
    // A fixed world-space fill gives the original albedo some form without
    // running the first-person material's lighting and depth effects.
    auto* Shade=NewObject<UMaterialExpressionCustom>(Material);
    Shade->OutputType=CMOT_Float3;
    Shade->Description=TEXT("Weapon diffuse lighting");
    Shade->Inputs.SetNum(2);
    Shade->Inputs[0].InputName=TEXT("Albedo");
    Shade->Inputs[0].Input.Connect(0,BaseColor);
    Shade->Inputs[1].InputName=TEXT("SurfaceNormal");
    Shade->Inputs[1].Input.Connect(0,Normal);
    Shade->Code=TEXT("float Facing = dot(SurfaceNormal, float3(0.42, -0.36, 0.83));\n"
                     "return Albedo * (0.050 + 0.0475 * saturate(Facing));");
    Material->Expressions.Add(Shade);
    Material->EmissiveColor.Connect(0,Shade);
    Material->PostEditChange();
    if (Material->GetBlendMode()!=BLEND_Masked || !Material->DitherOpacityMask || Material->bDisableDepthTest ||
        !Material->bUsedWithSkeletalMesh || !Material->GetShadingModels().HasShadingModel(MSM_Unlit) ||
        !Material->EmissiveColor.IsConnected() || Material->WorldPositionOffset.IsConnected() ||
        Material->PixelDepthOffset.IsConnected()) return false;
    UE_LOG(LogTemp,Display,TEXT("Ghost weapon material self-test: depth-tested textured fill, no dynamic lighting or depth offsets"));
    return SaveAsset(Package,Material);
}
}

UAHGhostNavigationBuildCommandlet::UAHGhostNavigationBuildCommandlet()
{
    IsClient=true; // Layout preview needs client textures and the Slate renderer.
    IsEditor=true;
    LogToConsole=true;
}

int32 UAHGhostNavigationBuildCommandlet::Main(const FString& Params)
{
    FString RafikSource;
    if (!FParse::Value(*Params,TEXT("RafikSource="),RafikSource) || !BuildRafikMesh(RafikSource))
    {
        UE_LOG(LogTemp,Error,TEXT("Rafik mesh generation failed; run tools/prepare_rafik.py and pass -RafikSource"));
        return 6;
    }
    if (GetDefault<UProjectPackagingSettings>()->bShareMaterialShaderCode)
    {
        UE_LOG(LogTemp,Error,TEXT("Mod materials must embed shader bytecode: disable bShareMaterialShaderCode"));
        return 5;
    }
    UE_LOG(LogTemp,Display,TEXT("Mod material packaging self-test: shader bytecode embedded in each material"));
    if (!FSlateApplication::IsInitialized())
        FSlateApplication::InitializeAsStandaloneApplication(
            FModuleManager::LoadModuleChecked<ISlateRHIRendererModule>(TEXT("SlateRHIRenderer")).CreateSlateRHIRenderer());
    UPackage* Package=CreatePackage(TEXT("/Game/Mods/AHGhostCoopNavigation/WBP_GhostTag"));
    UWidgetBlueprint* Widget=CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
        UUserWidget::StaticClass(),Package,TEXT("WBP_GhostTag"),BPTYPE_Normal,
        UWidgetBlueprint::StaticClass(),UWidgetBlueprintGeneratedClass::StaticClass()));
    USizeBox* Root=Widget->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("TagRoot"));
    Root->SetWidthOverride(300); Root->SetHeightOverride(90);
    Widget->WidgetTree->RootWidget=Root;
    UVerticalBox* Rows=Widget->WidgetTree->ConstructWidget<UVerticalBox>();
    Root->AddChild(Rows);
    UObject* Font=LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto"));
    if (!Font) return 1;
    for (const FName Name : {FName(TEXT("NameText")),FName(TEXT("DistanceText"))})
    {
        UTextBlock* Text=Widget->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),Name);
        Text->bIsVariable=true;
        Text->SetFont(FSlateFontInfo(Font,Name==TEXT("NameText") ? 22 : 16,TEXT("Bold")));
        Text->SetColorAndOpacity(FSlateColor(FLinearColor(0.25f,0.95f,0.95f,1)));
        Text->SetShadowColorAndOpacity(FLinearColor::Black); Text->SetShadowOffset(FVector2D(1,2));
        Text->SetJustification(ETextJustify::Center); Text->SetAutoWrapText(true);
        Text->SetText(FText::FromString(Name==TEXT("NameText") ? TEXT("Friend") : TEXT("0 m")));
        Rows->AddChildToVerticalBox(Text)->SetHorizontalAlignment(HAlign_Fill);
    }
    FKismetEditorUtilities::CompileBlueprint(Widget);
    if (Widget->Status==BS_Error) return 2;
    FAssetRegistryModule::AssetCreated(Widget);
    Package->MarkPackageDirty();
    const FString File=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());
    if (!UPackage::SavePackage(Package,Widget,RF_Public|RF_Standalone,*File,GError,nullptr,false,true,SAVE_NoError)) return 3;
    return BuildMenu() && BuildOpaqueWeapon() && BuildAfterimage() ? 0 : 4;
}
