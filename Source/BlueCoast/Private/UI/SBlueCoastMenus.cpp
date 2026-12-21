#include "UI/SBlueCoastMenus.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastGameState.h"
#include "BlueCoastPlayerController.h"
#include "BoatCatalog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "BlueCoastMenus"

namespace
{
	const FLinearColor PanelColor(0.0f, 0.02f, 0.05f, 0.82f);
	const FLinearColor Accent(0.1f, 0.65f, 0.95f, 1.0f);
	const FLinearColor TextColor(0.92f, 0.95f, 0.98f, 1.0f);

	const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

	TSharedRef<SWidget> Panel(TSharedRef<SWidget> Content, float Width = 760.0f)
	{
		return SNew(SBox).WidthOverride(Width)
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(PanelColor).Padding(28.0f)
				[
					Content
				]
			];
	}
}

// ------------------------------------------------------------------ shared widgets

FSlateFontInfo BlueCoastUI::Font(int32 Size, bool bBold)
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
}

FText BlueCoastUI::WeatherName(EWeatherPreset W)
{
	switch (W)
	{
	case EWeatherPreset::Clear: return LOCTEXT("Clear", "Clear skies");
	case EWeatherPreset::FairCumulus: return LOCTEXT("Fair", "Fair, scattered cumulus");
	case EWeatherPreset::Overcast: return LOCTEXT("Overcast", "Overcast");
	case EWeatherPreset::Rain: return LOCTEXT("Rain", "Rain");
	case EWeatherPreset::Storm: return LOCTEXT("Storm", "Thunderstorm");
	case EWeatherPreset::Fog: return LOCTEXT("Fog", "Sea fog");
	}
	return FText::GetEmpty();
}

TSharedRef<SWidget> BlueCoastUI::Title(const FText& Text)
{
	return SNew(STextBlock).Text(Text).Font(Font(30, true)).ColorAndOpacity(FSlateColor(Accent));
}

TSharedRef<SWidget> BlueCoastUI::MenuButton(const FText& Text, FOnClicked OnClicked)
{
	return SNew(SBox).HeightOverride(52.0f).Padding(FMargin(0, 4))
		[
			SNew(SButton).OnClicked(OnClicked).HAlign(HAlign_Center).VAlign(VAlign_Center).IsFocusable(true)
			[
				SNew(STextBlock).Text(Text).Font(Font(18, true))
			]
		];
}

static TSharedRef<SWidget> LabelledRow(const FText& Label, TSharedRef<SWidget> Control)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.45f).VAlign(VAlign_Center).Padding(0, 4)
		[
			SNew(STextBlock).Text(Label).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor))
		]
		+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center).Padding(0, 4)
		[
			Control
		];
}

TSharedRef<SWidget> BlueCoastUI::FloatRow(const FText& Label, TAttribute<float> Value, TFunction<void(float)> OnChanged, float Min, float Max, float Step, const FText& Suffix)
{
	return LabelledRow(Label,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SNew(SSpinBox<float>).MinValue(Min).MaxValue(Max).Delta(Step).Value(Value)
			.OnValueChanged_Lambda([OnChanged](float V) { OnChanged(V); })
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
		[
			SNew(STextBlock).Text(Suffix).Font(Font(13))
		]);
}

TSharedRef<SWidget> BlueCoastUI::IntRow(const FText& Label, TAttribute<int32> Value, TFunction<void(int32)> OnChanged, int32 Min, int32 Max)
{
	return LabelledRow(Label,
		SNew(SSpinBox<int32>).MinValue(Min).MaxValue(Max).Delta(1).Value(Value)
		.OnValueChanged_Lambda([OnChanged](int32 V) { OnChanged(V); }));
}

TSharedRef<SWidget> BlueCoastUI::BoolRow(const FText& Label, TAttribute<bool> Value, TFunction<void(bool)> OnChanged)
{
	return LabelledRow(Label,
		SNew(SCheckBox)
		.IsChecked_Lambda([Value]() { return Value.Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([OnChanged](ECheckBoxState S) { OnChanged(S == ECheckBoxState::Checked); }));
}

TSharedRef<SWidget> BlueCoastUI::CycleRow(const FText& Label, TAttribute<FText> Value, FOnClicked OnPrev, FOnClicked OnNext)
{
	return LabelledRow(Label,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(LOCTEXT("Prev", "<")).OnClicked(OnPrev)]
		+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(Value).Font(Font(14, true))
		]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(LOCTEXT("Next", ">")).OnClicked(OnNext)]);
}

TSharedRef<SWidget> BlueCoastUI::TextRow(const FText& Label, const FString& Initial, TFunction<void(const FString&)> OnCommitted, TSharedPtr<SEditableTextBox>* OutBox)
{
	TSharedRef<SEditableTextBox> Box = SNew(SEditableTextBox).Text(FText::FromString(Initial)).Font(Font(14))
		.OnTextChanged_Lambda([OnCommitted](const FText& T) { OnCommitted(T.ToString()); })
		.OnTextCommitted_Lambda([OnCommitted](const FText& T, ETextCommit::Type) { OnCommitted(T.ToString()); });
	if (OutBox)
	{
		*OutBox = Box;
	}
	return LabelledRow(Label, Box);
}

// ------------------------------------------------------------------ loading screen

void SBlueCoastLoadingScreen::Construct(const FArguments& InArgs)
{
	StartTime = FPlatformTime::Seconds();
	Tips = {
		LOCTEXT("Tip1", "Trim the drive up once on plane: the bow lifts, wetted surface drops and speed rises - until the prop starts to ventilate."),
		LOCTEXT("Tip2", "Higher prop pitch = more top speed but fewer RPM. If you can't reach the engine's rated RPM band, drop pitch."),
		LOCTEXT("Tip3", "Jack plates raise the engine: less drag, more speed - but too high and the prop blows out in turns."),
		LOCTEXT("Tip4", "Antifouling matters: a fouled bottom can cost you over 30% more drag. Clean it at any port."),
		LOCTEXT("Tip5", "Over the capacity plate? Reinforce the transom, add a bracket, or switch the server to Unrestricted builds."),
		LOCTEXT("Tip6", "Head sea: trim down and slow down. Following sea: trim up slightly and watch for stuffing the bow."),
		LOCTEXT("Tip7", "Hosting? Forward UDP port 7777 on your router and give friends your public IP."),
	};
	ChildSlot
	[
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.03f, 0.07f, 1.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0f)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(LOCTEXT("Game", "BLUE COAST")).Font(BlueCoastUI::Font(64, true)).ColorAndOpacity(FSlateColor(Accent))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 6)
			[
				SNew(STextBlock).Text(LOCTEXT("Sub", "Boating Simulator")).Font(BlueCoastUI::Font(22)).ColorAndOpacity(FSlateColor(TextColor))
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(40, 10)
			[
				SNew(STextBlock).Text(this, &SBlueCoastLoadingScreen::GetTip).Font(BlueCoastUI::Font(16)).AutoWrapText(true)
				.ColorAndOpacity(FSlateColor(TextColor))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 10, 0, 40)
			[
				SNew(STextBlock).Text(FText::FromString(InArgs._Status.IsEmpty() ? TEXT("Loading the coast...") : InArgs._Status))
				.Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(FLinearColor(0.6f, 0.7f, 0.8f)))
			]
		]
	];
}

FText SBlueCoastLoadingScreen::GetTip() const
{
	const int32 Idx = static_cast<int32>((FPlatformTime::Seconds() - StartTime) / 6.0) % FMath::Max(Tips.Num(), 1);
	return Tips.IsValidIndex(Idx) ? Tips[Idx] : FText::GetEmpty();
}

// ------------------------------------------------------------------ environment editor

void SBlueCoastEnvironment::Construct(const FArguments& InArgs)
{
	Env = InArgs._Env;
	OnChanged = InArgs._OnChanged;
	check(Env);
	FEnvironmentSettings* E = Env;
	FSimpleDelegate Changed = OnChanged;
	auto Notify = [Changed]() { Changed.ExecuteIfBound(); };

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			BlueCoastUI::CycleRow(LOCTEXT("Weather", "Weather"),
				TAttribute<FText>::CreateLambda([E]() { return BlueCoastUI::WeatherName(E->Weather); }),
				FOnClicked::CreateLambda([E, Notify]() { E->Weather = static_cast<EWeatherPreset>((static_cast<int32>(E->Weather) + 5) % 6); Notify(); return FReply::Handled(); }),
				FOnClicked::CreateLambda([E, Notify]() { E->Weather = static_cast<EWeatherPreset>((static_cast<int32>(E->Weather) + 1) % 6); Notify(); return FReply::Handled(); }))
		]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("Wind", "Wind speed"), TAttribute<float>::CreateLambda([E]() { return E->WindSpeedKn; }), [E, Notify](float V) { E->WindSpeedKn = V; Notify(); }, 0.0f, 60.0f, 1.0f, LOCTEXT("kn", "kn"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("WindDir", "Wind from"), TAttribute<float>::CreateLambda([E]() { return E->WindFromDeg; }), [E, Notify](float V) { E->WindFromDeg = V; Notify(); }, 0.0f, 359.0f, 5.0f, LOCTEXT("deg", "deg"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("Gust", "Gustiness"), TAttribute<float>::CreateLambda([E]() { return E->Gustiness * 100.0f; }), [E, Notify](float V) { E->Gustiness = V / 100.0f; Notify(); }, 0.0f, 100.0f, 5.0f, LOCTEXT("pct", "%"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("Waves", "Wave height (Hs)"), TAttribute<float>::CreateLambda([E]() { return E->WaveHeightM; }), [E, Notify](float V) { E->WaveHeightM = V; Notify(); }, 0.0f, 8.0f, 0.1f, LOCTEXT("m", "m"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("Time", "Time of day"), TAttribute<float>::CreateLambda([E]() { return E->TimeOfDayH; }), [E, Notify](float V) { E->TimeOfDayH = V; Notify(); }, 0.0f, 23.9f, 0.25f, LOCTEXT("h", "h"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("TimeScale", "Time speed"), TAttribute<float>::CreateLambda([E]() { return E->TimeScale; }), [E, Notify](float V) { E->TimeScale = V; Notify(); }, 0.0f, 120.0f, 1.0f, LOCTEXT("x", "x real time"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("Fog", "Fog density"), TAttribute<float>::CreateLambda([E]() { return E->FogDensity; }), [E, Notify](float V) { E->FogDensity = V; Notify(); }, 0.0f, 1.0f, 0.01f, FText::GetEmpty())]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("WaterTemp", "Water temperature"), TAttribute<float>::CreateLambda([E]() { return E->WaterTempC; }), [E, Notify](float V) { E->WaterTempC = V; Notify(); }, 0.0f, 32.0f, 0.5f, LOCTEXT("C", "C"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Salt", "Salt water (fouling grows faster)"), TAttribute<bool>::CreateLambda([E]() { return E->bSaltWater; }), [E, Notify](bool B) { E->bSaltWater = B; Notify(); })]
	];
}

// ------------------------------------------------------------------ settings

void SBlueCoastSettings::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	auto O = [W]() -> FPlayerOptions* { return W.IsValid() ? &W->GetOptions() : nullptr; };
	auto Apply = [W]() { if (W.IsValid()) { W->ApplyOptions(); W->SaveAll(); } };

	auto UnitsText = [O]() -> FText
	{
		const FPlayerOptions* P = O();
		if (!P) return FText::GetEmpty();
		return P->Units == ESpeedUnits::Knots ? LOCTEXT("Kn", "Knots") : P->Units == ESpeedUnits::MPH ? LOCTEXT("Mph", "MPH") : LOCTEXT("Kmh", "km/h");
	};
	auto QualityText = [O]() -> FText
	{
		const FPlayerOptions* P = O();
		static const TCHAR* Names[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };
		return P ? FText::FromString(Names[FMath::Clamp(P->GraphicsQuality, 0, 4)]) : FText::GetEmpty();
	};

	ChildSlot
	[
		SNew(SScrollBox)
		+ SScrollBox::Slot()[BlueCoastUI::Title(LOCTEXT("Settings", "Settings"))]
		+ SScrollBox::Slot().Padding(0, 10, 0, 0)[SNew(STextBlock).Text(LOCTEXT("Player", "PLAYER")).Font(BlueCoastUI::Font(14, true))]
		+ SScrollBox::Slot()[BlueCoastUI::TextRow(LOCTEXT("Name", "Player name"), O() ? O()->PlayerName : FString(), [O](const FString& S) { if (FPlayerOptions* P = O()) P->PlayerName = S.Left(24); })]
		+ SScrollBox::Slot()[BlueCoastUI::CycleRow(LOCTEXT("Units", "Speed units"), TAttribute<FText>::CreateLambda(UnitsText),
			FOnClicked::CreateLambda([O, Apply]() { if (FPlayerOptions* P = O()) { P->Units = static_cast<ESpeedUnits>((static_cast<int32>(P->Units) + 2) % 3); Apply(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([O, Apply]() { if (FPlayerOptions* P = O()) { P->Units = static_cast<ESpeedUnits>((static_cast<int32>(P->Units) + 1) % 3); Apply(); } return FReply::Handled(); }))]
		+ SScrollBox::Slot().Padding(0, 10, 0, 0)[SNew(STextBlock).Text(LOCTEXT("Gfx", "GRAPHICS")).Font(BlueCoastUI::Font(14, true))]
		+ SScrollBox::Slot()[BlueCoastUI::CycleRow(LOCTEXT("Quality", "Quality preset"), TAttribute<FText>::CreateLambda(QualityText),
			FOnClicked::CreateLambda([O, Apply]() { if (FPlayerOptions* P = O()) { P->GraphicsQuality = FMath::Max(0, P->GraphicsQuality - 1); Apply(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([O, Apply]() { if (FPlayerOptions* P = O()) { P->GraphicsQuality = FMath::Min(4, P->GraphicsQuality + 1); Apply(); } return FReply::Handled(); }))]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("Fullscreen", "Fullscreen"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bFullscreen; }), [O, Apply](bool B) { if (FPlayerOptions* P = O()) { P->bFullscreen = B; Apply(); } })]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("VSync", "V-Sync"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bVSync; }), [O, Apply](bool B) { if (FPlayerOptions* P = O()) { P->bVSync = B; Apply(); } })]
		+ SScrollBox::Slot()[BlueCoastUI::FloatRow(LOCTEXT("FOV", "Field of view"), TAttribute<float>::CreateLambda([O]() { return O() ? O()->FieldOfView : 80.0f; }), [O](float V) { if (FPlayerOptions* P = O()) P->FieldOfView = V; }, 60.0f, 110.0f, 1.0f, LOCTEXT("deg2", "deg"))]
		+ SScrollBox::Slot().Padding(0, 10, 0, 0)[SNew(STextBlock).Text(LOCTEXT("Audio", "AUDIO")).Font(BlueCoastUI::Font(14, true))]
		+ SScrollBox::Slot()[BlueCoastUI::FloatRow(LOCTEXT("Master", "Master volume"), TAttribute<float>::CreateLambda([O]() { return O() ? O()->MasterVolume * 100.0f : 100.0f; }), [O](float V) { if (FPlayerOptions* P = O()) P->MasterVolume = V / 100.0f; }, 0.0f, 100.0f, 5.0f, LOCTEXT("pct2", "%"))]
		+ SScrollBox::Slot()[BlueCoastUI::FloatRow(LOCTEXT("EngineVol", "Engine volume"), TAttribute<float>::CreateLambda([O]() { return O() ? O()->EngineVolume * 100.0f : 100.0f; }), [O](float V) { if (FPlayerOptions* P = O()) P->EngineVolume = V / 100.0f; }, 0.0f, 100.0f, 5.0f, LOCTEXT("pct3", "%"))]
		+ SScrollBox::Slot().Padding(0, 10, 0, 0)[SNew(STextBlock).Text(LOCTEXT("Controls", "CONTROLS (keyboard, gamepad and steering wheel are all active)")).Font(BlueCoastUI::Font(14, true))]
		+ SScrollBox::Slot()[BlueCoastUI::FloatRow(LOCTEXT("SteerSens", "Steering sensitivity"), TAttribute<float>::CreateLambda([O]() { return O() ? O()->SteeringSensitivity : 1.0f; }), [O](float V) { if (FPlayerOptions* P = O()) P->SteeringSensitivity = V; }, 0.3f, 2.0f, 0.05f, FText::GetEmpty())]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("InvSteer", "Wheel: invert steering"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bInvertWheelSteering; }), [O](bool B) { if (FPlayerOptions* P = O()) P->bInvertWheelSteering = B; })]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("InvPedal", "Wheel: invert pedals"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bInvertWheelPedals; }), [O](bool B) { if (FPlayerOptions* P = O()) P->bInvertWheelPedals = B; })]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("PedalRange", "Wheel: pedals full range (turn off if pedals only work from halfway)"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bWheelPedalFullRange; }), [O](bool B) { if (FPlayerOptions* P = O()) P->bWheelPedalFullRange = B; })]
		+ SScrollBox::Slot()[BlueCoastUI::BoolRow(LOCTEXT("PedalRange", "Wheel: pedals report -1..1"), TAttribute<bool>::CreateLambda([O]() { return O() && O()->bWheelPedalFullRange; }), [O](bool B) { if (FPlayerOptions* P = O()) P->bWheelPedalFullRange = B; })]
		+ SScrollBox::Slot().Padding(0, 16, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back", "Back"), FOnClicked::CreateLambda([W, Back = InArgs._OnBack]() { if (W.IsValid()) { W->ApplyOptions(); W->SaveAll(); } return Back.IsBound() ? Back.Execute() : FReply::Handled(); }))]
	];
}

// ------------------------------------------------------------------ main menu

void SBlueCoastMainMenu::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	PC = InArgs._Controller;
	JoinAddress = GI.IsValid() ? GI->GetOptions().LastJoinAddress : TEXT("127.0.0.1");

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.25f))
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(80, 40)
		[
			SAssignNew(Switcher, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[BuildHome()]
			+ SWidgetSwitcher::Slot()[BuildHost(true)]
			+ SWidgetSwitcher::Slot()[BuildHost(false)]
			+ SWidgetSwitcher::Slot()[BuildJoin()]
			+ SWidgetSwitcher::Slot()[BuildGarage()]
			+ SWidgetSwitcher::Slot()[Panel(SNew(SBlueCoastSettings).GameInstance(GI).OnBack(FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0)))]
		]
	];
}

FReply SBlueCoastMainMenu::Show(int32 Page)
{
	if (Switcher.IsValid())
	{
		Switcher->SetActiveWidgetIndex(Page);
	}
	return FReply::Handled();
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildHome()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	TWeakObjectPtr<ABlueCoastPlayerController> P = PC;
	return Panel(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(LOCTEXT("Logo", "BLUE COAST")).Font(BlueCoastUI::Font(48, true)).ColorAndOpacity(FSlateColor(Accent))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)[SNew(STextBlock).Text(LOCTEXT("Tag", "Boating Simulator - free roam sandbox")).Font(BlueCoastUI::Font(16)).ColorAndOpacity(FSlateColor(TextColor))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("FreeRoam", "Free Roam (offline)"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 1))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Host", "Host Multiplayer Server"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 2))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Join", "Join Server"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 3))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Garage", "Garage"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 4))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("SettingsBtn", "Settings"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 5))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Quit", "Quit"), FOnClicked::CreateLambda([P]()
			{
				if (P.IsValid()) { UKismetSystemLibrary::QuitGame(P.Get(), P.Get(), EQuitPreference::Quit, false); }
				return FReply::Handled();
			}))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
		[
			SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.8f, 0.4f)))
			.Text_Lambda([W]() { return W.IsValid() ? FText::FromString(W->StatusMessage) : FText::GetEmpty(); })
		], 520.0f);
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildHost(bool bOffline)
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	FServerSettings* S = W.IsValid() ? &W->GetServerSettings() : nullptr;
	check(S);
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[BlueCoastUI::Title(bOffline ? LOCTEXT("Offline", "Free Roam") : LOCTEXT("HostTitle", "Host Server"))];
	if (!bOffline)
	{
		Box->AddSlot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("SrvName", "Server name"), S->ServerName, [S](const FString& V) { S->ServerName = V.Left(40); })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::IntRow(LOCTEXT("MaxP", "Max players"), TAttribute<int32>::CreateLambda([S]() { return S->MaxPlayers; }), [S](int32 V) { S->MaxPlayers = V; }, 2, 32)];
		Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Coll", "Boat-to-boat collisions"), TAttribute<bool>::CreateLambda([S]() { return S->bBoatCollisions; }), [S](bool B) { S->bBoatCollisions = B; })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Names", "Show player names"), TAttribute<bool>::CreateLambda([S]() { return S->bShowPlayerNames; }), [S](bool B) { S->bShowPlayerNames = B; })];
	}
	Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Unres", "Allow unrestricted builds (over capacity plate)"), TAttribute<bool>::CreateLambda([S]() { return S->bAllowUnrestrictedBuilds; }), [S](bool B) { S->bAllowUnrestrictedBuilds = B; })];
	Box->AddSlot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("Spawn", "Start location id (blank = first port)"), S->SpawnLocationId, [S](const FString& V) { S->SpawnLocationId = V; })];
	Box->AddSlot().AutoHeight().Padding(0, 12, 0, 4)[SNew(STextBlock).Text(LOCTEXT("Cond", "CONDITIONS")).Font(BlueCoastUI::Font(14, true))];
	Box->AddSlot().AutoHeight()[SNew(SBlueCoastEnvironment).Env(&S->Environment)];
	if (!bOffline)
	{
		Box->AddSlot().AutoHeight().Padding(0, 8)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.0f)))
			.Text(LOCTEXT("PortHelp", "Friends join with your public IP. Forward UDP port 7777 on your router to this PC (and allow the game through Windows Firewall)."))];
	}
	Box->AddSlot().AutoHeight().Padding(0, 10, 0, 0)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back2", "Back"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0))]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6, 0, 0, 0)[BlueCoastUI::MenuButton(bOffline ? LOCTEXT("Start", "Start") : LOCTEXT("StartHost", "Start Server"),
			FOnClicked::CreateLambda([W, bOffline]()
			{
				if (W.IsValid())
				{
					bOffline ? W->PlayOffline(W->GetServerSettings()) : W->HostGame(W->GetServerSettings());
				}
				return FReply::Handled();
			}))]
	];
	return Panel(SNew(SScrollBox) + SScrollBox::Slot()[Box]);
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildJoin()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	return Panel(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("JoinTitle", "Join Server"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("Addr", "Host IP (or IP:port)"), JoinAddress, [this](const FString& V) { JoinAddress = V; })]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.0f)))
			.Text(LOCTEXT("JoinHelp", "Your selected garage boat comes with you; other players see your exact build."))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back3", "Back"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0))]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(6, 0, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("Connect", "Connect"),
				FOnClicked::CreateLambda([this, W]() { if (W.IsValid()) { W->JoinGame(JoinAddress); } return FReply::Handled(); }))]
		], 620.0f);
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildGarage()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	List->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("GarageTitle", "Garage"))];
	List->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[SNew(STextBlock).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(TextColor)).AutoWrapText(true)
		.Text(LOCTEXT("GarageHelp", "Pick the boat you take out. Full customisation (hull length, engines, props, jack plate, paint, upholstery) is done in the garage at any port."))];
	if (W.IsValid())
	{
		for (int32 i = 0; i < W->GetGarage().Num(); ++i)
		{
			const FBoatLoadout& L = W->GetGarage()[i];
			const FText Label = FText::FromString(FString::Printf(TEXT("%s  -  %s, %d x %s"), *L.Nickname, *L.HullId, L.EngineCount, *L.EngineId));
			List->AddSlot().AutoHeight()
			[
				SNew(SBox).HeightOverride(46.0f).Padding(FMargin(0, 3))
				[
					SNew(SButton).OnClicked_Lambda([W, i]() { if (W.IsValid()) { W->SetSelectedBoat(i); W->SaveAll(); } return FReply::Handled(); })
					[
						SNew(STextBlock).Text(Label).Font(BlueCoastUI::Font(14))
						.ColorAndOpacity_Lambda([W, i]() { return FSlateColor(W.IsValid() && W->GetSelectedBoat() == i ? Accent : TextColor); })
					]
				]
			];
		}
	}
	List->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back4", "Back"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0))];
	return Panel(SNew(SScrollBox) + SScrollBox::Slot()[List]);
}

// ------------------------------------------------------------------ pause menu

void SBlueCoastPauseMenu::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	PC = InArgs._Controller;
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	TWeakObjectPtr<ABlueCoastPlayerController> P = PC;

	if (P.IsValid() && P->GetWorld())
	{
		if (const ABlueCoastGameState* GS = P->GetWorld()->GetGameState<ABlueCoastGameState>())
		{
			LiveEnv = GS->GetEnvironment();
		}
	}
	const bool bHost = P.IsValid() && P->IsHost();

	TSharedRef<SVerticalBox> Home = SNew(SVerticalBox);
	Home->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("Paused", "Menu"))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Resume", "Resume"), FOnClicked::CreateLambda([P]() { if (P.IsValid()) P->CloseMenus(); return FReply::Handled(); }))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Swap", "Change boat (garage)"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 1))];
	if (bHost)
	{
		Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("EnvBtn", "Weather & sea (host)"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 2))];
	}
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Settings2", "Settings"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 3))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Players", "Players"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 4))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(bHost ? LOCTEXT("StopHost", "Stop server & main menu") : LOCTEXT("Leave", "Leave to main menu"),
		FOnClicked::CreateLambda([W]() { if (W.IsValid()) W->ReturnToMainMenu(); return FReply::Handled(); }))];

	TSharedRef<SVerticalBox> Garage = SNew(SVerticalBox);
	Garage->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("Garage2", "Change boat"))];
	if (W.IsValid())
	{
		for (int32 i = 0; i < W->GetGarage().Num(); ++i)
		{
			Garage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(FText::FromString(W->GetGarage()[i].Nickname),
				FOnClicked::CreateLambda([P, i]() { if (P.IsValid()) { P->SelectGarageBoat(i); P->CloseMenus(); } return FReply::Handled(); }))];
		}
	}
	Garage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Back5", "Back"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 0))];

	TSharedRef<SVerticalBox> EnvPage = SNew(SVerticalBox);
	EnvPage->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("EnvTitle", "Weather & sea"))];
	EnvPage->AddSlot().AutoHeight()[SNew(SBlueCoastEnvironment).Env(&LiveEnv)];
	EnvPage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("ApplyEnv", "Apply for everyone"),
		FOnClicked::CreateLambda([this, P]() { if (P.IsValid()) P->ServerSetEnvironment(LiveEnv); return FReply::Handled(); }))];
	EnvPage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Back6", "Back"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 0))];

	TSharedRef<SVerticalBox> PlayersPage = SNew(SVerticalBox);
	PlayersPage->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("PlayersTitle", "Players"))];
	PlayersPage->AddSlot().AutoHeight()
	[
		SNew(STextBlock).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor)).Text_Lambda([P]()
		{
			FString Out;
			if (P.IsValid() && P->GetWorld())
			{
				if (const AGameStateBase* GS = P->GetWorld()->GetGameState())
				{
					for (const APlayerState* PS : GS->PlayerArray)
					{
						if (PS)
						{
							Out += FString::Printf(TEXT("%s   (%d ms)\n"), *PS->GetPlayerName(), static_cast<int32>(PS->GetPingInMilliseconds()));
						}
					}
				}
			}
			return FText::FromString(Out);
		})
	];
	PlayersPage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Back7", "Back"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 0))];

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.35f))]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(80, 40)
		[
			SAssignNew(Switcher, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[Panel(Home, 480.0f)]
			+ SWidgetSwitcher::Slot()[Panel(SNew(SScrollBox) + SScrollBox::Slot()[Garage], 480.0f)]
			+ SWidgetSwitcher::Slot()[Panel(SNew(SScrollBox) + SScrollBox::Slot()[EnvPage])]
			+ SWidgetSwitcher::Slot()[Panel(SNew(SBlueCoastSettings).GameInstance(W).OnBack(FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 0)))]
			+ SWidgetSwitcher::Slot()[Panel(PlayersPage, 480.0f)]
		]
	];
}

FReply SBlueCoastPauseMenu::Show(int32 Page)
{
	if (Switcher.IsValid())
	{
		Switcher->SetActiveWidgetIndex(Page);
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
