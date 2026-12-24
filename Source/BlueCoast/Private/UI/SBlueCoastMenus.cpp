#include "UI/SBlueCoastMenus.h"
#include "HAL/IConsoleManager.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

#include "BlueCoastGameInstance.h"
#include "BlueCoastWheelFF.h"
#include "GameFramework/PlayerController.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonReader.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "BoatPawn.h"
#include "BlueCoastGameState.h"
#include "BlueCoastPlayerController.h"
#include "BlueCoastShowroom.h"
#include "BoatCatalog.h"
#include "BoatTuning.h"
#include "BlueCoastLocations.h"
#include "BlueCoastMapUtil.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Rendering/DrawElements.h"
#include "EngineCatalog.h"
#include "Brushes/SlateImageBrush.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleDefaults.h"
#include "ImageUtils.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

// Engine power range per engine (hp) for hulls built around a power class: the Lvant sport boats (Tools/BoatFactory).
static bool HpRangeFor(const FString& BoatId, float& Lo, float& Hi)
{
	struct FRange { const TCHAR* Id; float Lo; float Hi; };
	static const FRange Ranges[] = {
		{TEXT("Lvant17"), 90.0f, 200.0f}, {TEXT("Lvant19"), 115.0f, 250.0f}, {TEXT("Lvant21"), 150.0f, 450.0f},
		{TEXT("Lvant23"), 150.0f, 300.0f}, {TEXT("Lvant33"), 250.0f, 450.0f}};
	for (const FRange& R : Ranges)
	{
		if (BoatId == R.Id) { Lo = R.Lo; Hi = R.Hi; return true; }
	}
	return false;
}

#define LOCTEXT_NAMESPACE "BlueCoastMenus"

namespace
{
	const FLinearColor PanelColor(0.015f, 0.035f, 0.07f, 0.88f);   // chart navy
	const FLinearColor Accent(0.82f, 0.6f, 0.26f, 1.0f);          // polished brass
	const FLinearColor TextColor(0.96f, 0.91f, 0.8f, 1.0f);       // parchment
	const FLinearColor DimText(0.72f, 0.66f, 0.54f, 1.0f);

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

	bool IsBackKey(const FKey& K)
	{
		return K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right || K == EKeys::BackSpace;
	}

	TSharedPtr<SWidget> FindFocusable(const TSharedRef<SWidget>& W)
	{
		if (!W->GetVisibility().IsVisible() || !W->IsEnabled())
		{
			return nullptr;
		}
		if (W->SupportsKeyboardFocus())
		{
			return W;
		}
		if (FChildren* C = W->GetChildren())
		{
			for (int32 i = 0; i < C->Num(); ++i)
			{
				if (TSharedPtr<SWidget> F = FindFocusable(C->GetChildAt(i)))
				{
					return F;
				}
			}
		}
		return nullptr;
	}
}

/**
 * One settings row for keyboard, mouse, gamepad and wheel: label on the left, < value > on the right.
 * The whole row takes focus; D-pad / arrow keys left-right change the value (hold to go faster), A / Enter steps forward.
 */
class SBlueCoastStepper : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastStepper) {}
		SLATE_ATTRIBUTE(FText, Label)
		SLATE_ATTRIBUTE(FText, Value)
		/** Direction (-1/+1) and how many repeats in a row (for acceleration). */
		SLATE_ARGUMENT(TFunction<void(int32, int32)>, OnStep)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OnStep = InArgs._OnStep;
		ChildSlot
		[
			SNew(SBorder).BorderImage(White()).Padding(FMargin(10, 3))
			.BorderBackgroundColor_Lambda([this]() { return FSlateColor(HasAnyUserFocus().IsSet() ? FLinearColor(0.82f, 0.6f, 0.26f, 0.35f) : FLinearColor(0.96f, 0.91f, 0.8f, 0.04f)); })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.45f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(InArgs._Label).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor)).AutoWrapText(true)
				]
				+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).IsFocusable(false).OnClicked_Lambda([this]() { Step(-1, 0); return FReply::Handled(); })
						[SNew(STextBlock).Text(FText::FromString(TEXT(" < "))).Font(BlueCoastUI::Font(14, true))]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(InArgs._Value).Font(BlueCoastUI::Font(14, true)).ColorAndOpacity(FSlateColor(TextColor))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).IsFocusable(false).OnClicked_Lambda([this]() { Step(1, 0); return FReply::Handled(); })
						[SNew(STextBlock).Text(FText::FromString(TEXT(" > "))).Font(BlueCoastUI::Font(14, true))]
					]
				]
			]
		];
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FNavigationReply OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event) override
	{
		const EUINavigation Nav = Event.GetNavigationType();
		if (Nav == EUINavigation::Left || Nav == EUINavigation::Right)
		{
			Repeats = Event.IsRepeat() ? Repeats + 1 : 0;
			Step(Nav == EUINavigation::Right ? 1 : -1, Repeats);
			return FNavigationReply::Stop();
		}
		return SCompoundWidget::OnNavigation(Geometry, Event);
	}

	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		const FKey K = Event.GetKey();
		if (K == EKeys::Enter || K == EKeys::SpaceBar || K == EKeys::Gamepad_FaceButton_Bottom)
		{
			Step(1, 0);
			return FReply::Handled();
		}
		return SCompoundWidget::OnKeyDown(Geometry, Event);
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
	}

private:
	void Step(int32 Dir, int32 Repeat)
	{
		if (OnStep)
		{
			OnStep(Dir, Repeat);
		}
	}

	TFunction<void(int32, int32)> OnStep;
	int32 Repeats = 0;
};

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

void BlueCoastUI::FocusFirstIn(TSharedRef<SWidget> Owner, TSharedPtr<SWidget> Root)
{
	if (!Root.IsValid())
	{
		return;
	}
	TWeakPtr<SWidget> WeakRoot = Root;
	// Wait one frame so the widgets are on screen (Slate can only focus widgets it has laid out).
	Owner->RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([WeakRoot](double, float)
	{
		if (TSharedPtr<SWidget> R = WeakRoot.Pin())
		{
			if (TSharedPtr<SWidget> F = FindFocusable(R.ToSharedRef()))
			{
				if (FSlateApplication::IsInitialized())
				{
					FSlateApplication::Get().SetAllUserFocus(F, EFocusCause::Navigation);
				}
			}
		}
		return EActiveTimerReturnType::Stop;
	}));
}

TSharedRef<SWidget> BlueCoastUI::Title(const FText& Text)
{
	return SNew(STextBlock).Text(Text).Font(Font(30, true)).ColorAndOpacity(FSlateColor(Accent));
}

namespace
{
	/** A button that lights up in the accent colour while it has gamepad/keyboard focus or the mouse is over it. */
	TSharedRef<SButton> FocusButton(FOnClicked OnClicked, TSharedRef<SWidget> Content)
	{
		TSharedRef<SButton> Btn = SNew(SButton).OnClicked(OnClicked).HAlign(HAlign_Center).VAlign(VAlign_Center).IsFocusable(true)
			[
				Content
			];
		TWeakPtr<SButton> WeakBtn = Btn;
		Btn->SetBorderBackgroundColor(TAttribute<FSlateColor>::CreateLambda([WeakBtn]()
		{
			const TSharedPtr<SButton> B = WeakBtn.Pin();
			const bool bHot = B.IsValid() && (B->HasAnyUserFocus().IsSet() || B->IsHovered());
			return FSlateColor(bHot ? Accent : FLinearColor(0.25f, 0.3f, 0.36f, 1.0f));
		}));
		return Btn;
	}
}

TSharedRef<SWidget> BlueCoastUI::MenuButton(const FText& Text, FOnClicked OnClicked)
{
	return SNew(SBox).HeightOverride(52.0f).Padding(FMargin(0, 4))
		[
			FocusButton(OnClicked, SNew(STextBlock).Text(Text).Font(Font(18, true)))
		];
}

TSharedRef<SWidget> BlueCoastUI::Tile(const FText& TitleText, const FText& Desc, FOnClicked OnClicked)
{
	// Animated tile: lifts and grows when focused/hovered, accent bar sweeps in underneath, text brightens.
	TSharedRef<float> Hot = MakeShared<float>(0.0f);
	TSharedRef<SButton> Btn = SNew(SButton).OnClicked(OnClicked).HAlign(HAlign_Fill).VAlign(VAlign_Fill).IsFocusable(true)
		.ContentPadding(FMargin(0))
		[
			SNew(SOverlay)
			+ SOverlay::Slot().VAlign(VAlign_Center).Padding(10, 0, 10, 10)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Text(TitleText).Font(Font(20, true))
					.ColorAndOpacity_Lambda([Hot]() { return FSlateColor(FMath::Lerp(FLinearColor(0.86f, 0.8f, 0.68f), FLinearColor(1.0f, 0.86f, 0.55f), *Hot)); })
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(4, 8, 4, 0)
				[
					SNew(STextBlock).Text(Desc).Font(Font(11)).AutoWrapText(true).Justification(ETextJustify::Center)
					.ColorAndOpacity_Lambda([Hot]() { return FSlateColor(FLinearColor(0.96f, 0.91f, 0.8f, 0.55f + 0.4f * *Hot)); })
				]
			]
			// accent bar sweeping out from the centre
			+ SOverlay::Slot().VAlign(VAlign_Bottom).HAlign(HAlign_Center)
			[
				SNew(SBox).HeightOverride(4.0f)
				.WidthOverride_Lambda([Hot]() { return FOptionalSize(4.0f + 224.0f * *Hot); })
				[
					SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Accent)
				]
			]
		];
	TWeakPtr<SButton> WeakBtn = Btn;
	Btn->SetBorderBackgroundColor(TAttribute<FSlateColor>::CreateLambda([Hot]()
	{
		return FSlateColor(FMath::Lerp(FLinearColor(0.02f, 0.05f, 0.1f, 0.85f), FLinearColor(0.1f, 0.16f, 0.26f, 0.97f), *Hot));
	}));
	return SNew(SBox).WidthOverride(240.0f).HeightOverride(140.0f).Padding(6.0f)
		.RenderTransformPivot(FVector2D(0.5f, 1.0f))
		.RenderTransform_Lambda([Hot, WeakBtn]()
		{
			const TSharedPtr<SButton> B = WeakBtn.Pin();
			const float Target = B.IsValid() && (B->HasAnyUserFocus().IsSet() || B->IsHovered()) ? 1.0f : 0.0f;
			const float Dt = FMath::Min(FSlateApplication::Get().GetDeltaTime(), 0.05f);
			*Hot = FMath::FInterpTo(*Hot, Target, Dt, 14.0f);
			const float E = *Hot;
			return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FScale2D(1.0f + 0.07f * E), FVector2D(0.0f, -10.0f * E)));
		})
		[
			Btn
		];
}

namespace BlueCoastUI
{
	/** Ease-out cubic of the time since Start, after Delay, over Duration: 0..1. */
	static float EaseIn(double Start, float Delay, float Duration)
	{
		const float T = FMath::Clamp(float(FSlateApplication::Get().GetCurrentTime() - Start - Delay) / Duration, 0.0f, 1.0f);
		return 1.0f - FMath::Pow(1.0f - T, 3.0f);
	}

	/** Fades a widget in while sliding it from Offset. Start is read live, so resetting the clock replays it. */
	static TSharedRef<SWidget> Entrance(TSharedRef<SWidget> Content, const double* Start, float Delay, FVector2D Offset, float Duration = 0.45f)
	{
		return SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(0.0f)
			.ColorAndOpacity_Lambda([Start, Delay, Duration]() { return FLinearColor(1.0f, 1.0f, 1.0f, EaseIn(*Start, Delay, Duration)); })
			.RenderTransform_Lambda([Start, Delay, Offset, Duration]()
			{
				return TOptional<FSlateRenderTransform>(FSlateRenderTransform(Offset * (1.0f - EaseIn(*Start, Delay, Duration))));
			})
			[
				Content
			];
	}
}

/** Animated swell lines along the bottom of the main menu: soft sine waves drifting at different speeds. */
class SBlueCoastMenuWaves : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastMenuWaves) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.0, 100.0); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool) const override
	{
		const FVector2D Size = G.GetLocalSize();
		const float T = float(FSlateApplication::Get().GetCurrentTime());
		const float Fade = Style.GetColorAndOpacityTint().A;
		for (int32 W = 0; W < 4; ++W)
		{
			TArray<FVector2f> Pts;
			const float Base = float(Size.Y) * (0.25f + 0.18f * W);
			const float Amp = 6.0f + 3.0f * W;
			const float K = 0.004f + 0.0015f * W;
			const float Speed = 0.35f + 0.22f * W;
			for (float X = 0.0f; X <= float(Size.X) + 20.0f; X += 20.0f)
			{
				const float Y = Base + Amp * FMath::Sin(X * K + T * Speed + W * 1.7f) + 0.4f * Amp * FMath::Sin(X * K * 2.3f - T * Speed * 1.4f);
				Pts.Add(FVector2f(X, Y));
			}
			FSlateDrawElement::MakeLines(Out, LayerId, G.ToPaintGeometry(), Pts, ESlateDrawEffect::None,
				FLinearColor(Accent.R, Accent.G, Accent.B, (0.16f - 0.03f * W) * Fade), true, 2.0f);
		}
		return LayerId;
	}
};

static TSharedRef<SWidget> LabelledRow(const FText& Label, TSharedRef<SWidget> Control)
{
	return SNew(SBox).Padding(FMargin(0, 2))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.45f).VAlign(VAlign_Center).Padding(10, 4, 0, 4)
			[
				SNew(STextBlock).Text(Label).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor))
			]
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center).Padding(0, 4)
			[
				Control
			]
		];
}

static FString FormatStep(float V, float Step)
{
	return Step < 0.1f ? FString::Printf(TEXT("%.2f"), V) : Step < 1.0f ? FString::Printf(TEXT("%.1f"), V) : FString::Printf(TEXT("%.0f"), V);
}

static float Acceleration(int32 Repeat)
{
	return Repeat > 30 ? 20.0f : Repeat > 12 ? 5.0f : Repeat > 4 ? 2.0f : 1.0f;
}

TSharedRef<SWidget> BlueCoastUI::FloatRow(const FText& Label, TAttribute<float> Value, TFunction<void(float)> OnChanged, float Min, float Max, float Step, const FText& Suffix)
{
	return SNew(SBox).Padding(FMargin(0, 2))
		[
			SNew(SBlueCoastStepper).Label(Label)
			.Value_Lambda([Value, Step, Suffix]()
			{
				return FText::FromString(FormatStep(Value.Get(), Step) + (Suffix.IsEmpty() ? FString() : TEXT(" ") + Suffix.ToString()));
			})
			.OnStep([Value, OnChanged, Min, Max, Step](int32 Dir, int32 Repeat)
			{
				float V = Value.Get() + Dir * Step * Acceleration(Repeat);
				V = FMath::GridSnap(V, Step);
				OnChanged(FMath::Clamp(V, Min, Max));
			})
		];
}

TSharedRef<SWidget> BlueCoastUI::IntRow(const FText& Label, TAttribute<int32> Value, TFunction<void(int32)> OnChanged, int32 Min, int32 Max)
{
	return SNew(SBox).Padding(FMargin(0, 2))
		[
			SNew(SBlueCoastStepper).Label(Label)
			.Value_Lambda([Value]() { return FText::AsNumber(Value.Get()); })
			.OnStep([Value, OnChanged, Min, Max](int32 Dir, int32 Repeat)
			{
				const int32 Delta = Dir * FMath::RoundToInt(Acceleration(Repeat) > 2.0f ? 2.0f : 1.0f);
				OnChanged(FMath::Clamp(Value.Get() + Delta, Min, Max));
			})
		];
}

TSharedRef<SWidget> BlueCoastUI::BoolRow(const FText& Label, TAttribute<bool> Value, TFunction<void(bool)> OnChanged)
{
	return SNew(SBox).Padding(FMargin(0, 2))
		[
			SNew(SBlueCoastStepper).Label(Label)
			.Value_Lambda([Value]() { return Value.Get() ? LOCTEXT("On", "ON") : LOCTEXT("Off", "OFF"); })
			.OnStep([Value, OnChanged](int32, int32 Repeat) { if (Repeat == 0) { OnChanged(!Value.Get()); } })
		];
}

TSharedRef<SWidget> BlueCoastUI::CycleRow(const FText& Label, TAttribute<FText> Value, FOnClicked OnPrev, FOnClicked OnNext)
{
	return SNew(SBox).Padding(FMargin(0, 2))
		[
			SNew(SBlueCoastStepper).Label(Label).Value(Value)
			.OnStep([OnPrev, OnNext](int32 Dir, int32 Repeat)
			{
				if (Repeat % 3 != 0)
				{
					return; // held: step every third repeat so lists don't fly past
				}
				const FOnClicked& Fn = Dir < 0 ? OnPrev : OnNext;
				if (Fn.IsBound()) { Fn.Execute(); }
			})
		];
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
		LOCTEXT("Tip8", "Shift into gear at idle: a clunk is healthy, a grind means the revs are too high."),
	};

	// Splash pictures: loose PNG files in Content/Splash (staged with the game, see DefaultGame.ini).
	TArray<FString> Files;
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Splash");
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.png")), true, false);
	Files.Sort();
	for (const FString& F : Files)
	{
		Slides.Add(MakeShared<FSlateImageBrush>(FName(*(Dir / F)), FVector2D(1920.0f, 1080.0f)));
	}

	TSharedRef<SOverlay> Back = SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.03f, 0.07f, 1.0f))];
	const int32 N = Slides.Num();
	for (int32 i = 0; i < N; ++i)
	{
		const FSlateBrush* Brush = Slides[i].Get();
		// Each picture shows for 7 s with a 1.5 s cross-fade, slowly zooming and drifting (Ken Burns).
		Back->AddSlot()
		[
			SNew(SBox).Clipping(EWidgetClipping::ClipToBounds)
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFill)
				.RenderTransformPivot(FVector2D(0.5f, 0.5f))
				.RenderTransform_Lambda([this, i, N]()
				{
					const double T = FMath::Fmod(Elapsed() + (N - i) * 7.0, N * 7.0);
					const float Zoom = 1.04f + 0.08f * static_cast<float>(T / (N * 7.0));
					const float Dir = (i % 2 == 0) ? 1.0f : -1.0f;
					return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FScale2D(Zoom), FVector2D(Dir * 30.0f * static_cast<float>(T / (N * 7.0)), 0.0f)));
				})
				[
					SNew(SImage).Image(Brush)
					.ColorAndOpacity_Lambda([this, i, N]()
					{
						const double Cycle = N * 7.0;
						const double T = FMath::Fmod(Elapsed(), Cycle);
						const double Start = i * 7.0;
						double Local = T - Start;
						if (Local < -1.5) { Local += Cycle; }
						float A = 0.0f;
						if (N == 1) { A = 1.0f; }
						else if (Local >= -1.5 && Local < 0.0) { A = static_cast<float>(1.0 + Local / 1.5); }
						else if (Local >= 0.0 && Local < 7.0) { A = 1.0f; }
						return FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, FMath::Clamp(A, 0.0f, 1.0f)));
					})
				]
			]
		];
	}

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[Back]
		// darken the bottom for the text
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).HeightOverride(260.0f)
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f))
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(70, 0, 70, 50)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("Game", "BLUE COAST")).Font(BlueCoastUI::Font(54, true)).ColorAndOpacity(FSlateColor(FLinearColor::White))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 18)
			[
				SNew(STextBlock).Text(LOCTEXT("Sub", "Boating Simulator")).Font(BlueCoastUI::Font(18)).ColorAndOpacity(FSlateColor(Accent))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).WidthOverride(1100.0f)
				[
					SNew(STextBlock).Text(this, &SBlueCoastLoadingScreen::GetTip).Font(BlueCoastUI::Font(15)).AutoWrapText(true)
					.ColorAndOpacity(FSlateColor(TextColor))
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 70, 56)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
			[
				SNew(STextBlock).Text(FText::FromString(InArgs._Status.IsEmpty() ? TEXT("Loading the coast") : InArgs._Status))
				.Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(DimText))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SCircularThrobber).Radius(14.0f)
			]
		]
	];
}

FText SBlueCoastLoadingScreen::GetTip() const
{
	const int32 Idx = static_cast<int32>(Elapsed() / 7.0) % FMath::Max(Tips.Num(), 1);
	return Tips.IsValidIndex(Idx) ? Tips[Idx] : FText::GetEmpty();
}

// ------------------------------------------------------------------ environment editor

void SBlueCoastEnvironment::Construct(const FArguments& InArgs)
{
	Env = InArgs._Env;
	OnChanged = InArgs._OnChanged;
	check(Env);
	FBlueCoastEnvironment* E = Env;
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
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("FogDensity", "Fog density"), TAttribute<float>::CreateLambda([E]() { return E->FogDensity; }), [E, Notify](float V) { E->FogDensity = V; Notify(); }, 0.0f, 1.0f, 0.01f, FText::GetEmpty())]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("WaterTemp", "Water temperature"), TAttribute<float>::CreateLambda([E]() { return E->WaterTempC; }), [E, Notify](float V) { E->WaterTempC = V; Notify(); }, 0.0f, 32.0f, 0.5f, LOCTEXT("C", "C"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Salt", "Salt water (fouling grows faster)"), TAttribute<bool>::CreateLambda([E]() { return E->bSaltWater; }), [E, Notify](bool B) { E->bSaltWater = B; Notify(); })]
	];
}

// ------------------------------------------------------------------ settings

namespace
{
	// Keyboard bindings the Controls tab can change (stored in Saved/BlueCoastControls.json, read by ABoatPawn::BuildInput)
	struct FBindRow { const TCHAR* Label; const TCHAR* Action; bool bNegative; const TCHAR* Default; };
	const FBindRow BindRows[] = {
		{ TEXT("Throttle up"), TEXT("ThrottleKeys"), false, TEXT("W") }, { TEXT("Throttle down / astern"), TEXT("ThrottleKeys"), true, TEXT("S") },
		{ TEXT("Steer right"), TEXT("SteerKeys"), false, TEXT("D") }, { TEXT("Steer left"), TEXT("SteerKeys"), true, TEXT("A") },
		{ TEXT("Trim up"), TEXT("Trim"), false, TEXT("PageUp") }, { TEXT("Trim down"), TEXT("Trim"), true, TEXT("PageDown") },
		{ TEXT("Jack plate up"), TEXT("JackPlate"), false, TEXT("Insert") }, { TEXT("Jack plate down"), TEXT("JackPlate"), true, TEXT("Delete") },
		{ TEXT("Ignition key"), TEXT("Ignition"), false, TEXT("I") }, { TEXT("Kill-switch lanyard"), TEXT("Lanyard"), false, TEXT("K") },
		{ TEXT("Shift forward"), TEXT("ShiftForward"), false, TEXT("F") }, { TEXT("Shift neutral"), TEXT("ShiftNeutral"), false, TEXT("N") },
		{ TEXT("Shift reverse"), TEXT("ShiftReverse"), false, TEXT("B") }, { TEXT("Next camera"), TEXT("CycleCamera"), false, TEXT("C") },
		{ TEXT("Helm view"), TEXT("FirstPerson"), false, TEXT("V") }, { TEXT("Photo mode"), TEXT("PhotoMode"), false, TEXT("P") },
		{ TEXT("Reset boat"), TEXT("ResetBoat"), false, TEXT("R") }, { TEXT("Next boat"), TEXT("NextBoat"), false, TEXT("E") },
		{ TEXT("Previous boat"), TEXT("PrevBoat"), false, TEXT("Q") },
	};

	FString ControlsPath() { return FPaths::ProjectSavedDir() / TEXT("BlueCoastControls.json"); }

	/** Current keyboard key of each row (custom or default). */
	TArray<FString> LoadBindings()
	{
		TArray<FString> Keys;
		for (const FBindRow& R : BindRows) { Keys.Add(R.Default); }
		FString Text;
		TSharedPtr<FJsonObject> Obj;
		if (FFileHelper::LoadFileToString(Text, *ControlsPath()) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Obj) && Obj.IsValid())
		{
			for (int32 k = 0; k < (int32)UE_ARRAY_COUNT(BindRows); ++k)
			{
				const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
				if (Obj->TryGetArrayField(BindRows[k].Action, Arr))
				{
					for (const TSharedPtr<FJsonValue>& V : *Arr)
					{
						const FString K = V->AsString();
						if (K.StartsWith(TEXT("-")) == BindRows[k].bNegative)
						{
							Keys[k] = BindRows[k].bNegative ? K.Mid(1) : K;
						}
					}
				}
			}
		}
		return Keys;
	}

	void SaveBindings(const TArray<FString>& Keys, TWeakObjectPtr<UBlueCoastGameInstance> W)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		TMap<FString, TArray<TSharedPtr<FJsonValue>>> PerAction;
		for (int32 k = 0; k < (int32)UE_ARRAY_COUNT(BindRows) && k < Keys.Num(); ++k)
		{
			PerAction.FindOrAdd(BindRows[k].Action).Add(MakeShared<FJsonValueString>((BindRows[k].bNegative ? TEXT("-") : TEXT("")) + Keys[k]));
		}
		for (auto& P : PerAction) { Obj->SetArrayField(P.Key, P.Value); }
		FString Out;
		FJsonSerializer::Serialize(Obj, TJsonWriterFactory<>::Create(&Out));
		FFileHelper::SaveStringToFile(Out, *ControlsPath());
		// the boat you are driving picks the new keys up straight away
		if (W.IsValid() && W->GetWorld())
		{
			for (FConstPlayerControllerIterator It = W->GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				if (APlayerController* PCtl = It->Get())
				{
					if (ABoatPawn* Boat = Cast<ABoatPawn>(PCtl->GetPawn()))
					{
						Boat->RebuildInput();
					}
				}
			}
		}
	}

	/** Button that waits for the next key press and reports it (Escape cancels). */
	class SBlueCoastKeyCapture : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SBlueCoastKeyCapture) {}
			SLATE_ATTRIBUTE(FText, KeyText)
			SLATE_EVENT(TDelegate<void(FKey)>, OnKey)
		SLATE_END_ARGS()

		void Construct(const FArguments& A)
		{
			KeyText = A._KeyText;
			OnKey = A._OnKey;
			ChildSlot
			[
				SNew(SButton).OnClicked_Lambda([this]() { bWaiting = true; FSlateApplication::Get().SetAllUserFocus(SharedThis(this)); return FReply::Handled(); })
				.HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(BlueCoastUI::Font(14, true))
					.Text_Lambda([this]() { return bWaiting ? LOCTEXT("PressKey", "press a key...") : KeyText.Get(); })
					.ColorAndOpacity_Lambda([this]() { return FSlateColor(bWaiting ? Accent : TextColor); })
				]
			];
		}
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& E) override { return Take(E.GetKey()); }
		virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
		{
			if (bWaiting && E.GetEffectingButton() != EKeys::LeftMouseButton) { return Take(E.GetEffectingButton()); }
			return SCompoundWidget::OnMouseButtonDown(G, E);
		}
		virtual void OnFocusLost(const FFocusEvent&) override { bWaiting = false; }

	private:
		FReply Take(const FKey& K)
		{
			if (!bWaiting) { return FReply::Unhandled(); }
			bWaiting = false;
			if (K != EKeys::Escape && !K.IsGamepadKey() && OnKey.IsBound()) { OnKey.Execute(K); }
			return FReply::Handled();
		}
		TAttribute<FText> KeyText;
		TDelegate<void(FKey)> OnKey;
		bool bWaiting = false;
	};
}

void SBlueCoastSettings::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	auto O = [W]() -> FBlueCoastPlayerOptions* { return W.IsValid() ? &W->GetOptions() : nullptr; };
	auto Apply = [W]() { if (W.IsValid()) { W->ApplyOptions(); W->SaveAll(); } };
	TSharedRef<int32> Tab = MakeShared<int32>(0);

	static const TCHAR* QNames[] = { TEXT("Low (weak PCs)"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };
	auto Section = [](const FText& T) -> TSharedRef<SWidget>
	{
		return SNew(SBox).Padding(FMargin(0, 14, 0, 4))[SNew(STextBlock).Text(T).Font(BlueCoastUI::Font(14, true)).ColorAndOpacity(FSlateColor(Accent))];
	};
	auto Note = [](const FText& T) -> TSharedRef<SWidget>
	{
		return SNew(SBox).Padding(FMargin(0, 2, 0, 6))[SNew(STextBlock).Text(T).Font(BlueCoastUI::Font(11)).ColorAndOpacity(FSlateColor(DimText)).AutoWrapText(true)];
	};
	// a -1..4 quality row ("Preset" follows the overall preset)
	auto QRow = [O, Apply](const FText& Label, int32 FBlueCoastPlayerOptions::* Field) -> TSharedRef<SWidget>
	{
		return BlueCoastUI::CycleRow(Label,
			TAttribute<FText>::CreateLambda([O, Field]()
			{
				const FBlueCoastPlayerOptions* P = O();
				if (!P) return FText::GetEmpty();
				const int32 V = P->*Field;
				return V < 0 ? FText::Format(LOCTEXT("PresetQ", "Preset ({0})"), FText::FromString(QNames[FMath::Clamp(P->GraphicsQuality, 0, 4)])) : FText::FromString(QNames[FMath::Clamp(V, 0, 4)]);
			}),
			FOnClicked::CreateLambda([O, Apply, Field]() { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = FMath::Max(-1, P->*Field - 1); Apply(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([O, Apply, Field]() { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = FMath::Min(4, P->*Field + 1); Apply(); } return FReply::Handled(); }));
	};
	auto BRow = [O, Apply](const FText& Label, bool FBlueCoastPlayerOptions::* Field) -> TSharedRef<SWidget>
	{
		return BlueCoastUI::BoolRow(Label, TAttribute<bool>::CreateLambda([O, Field]() { return O() && O()->*Field; }),
			[O, Apply, Field](bool B) { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = B; Apply(); } });
	};
	auto FRow = [O, Apply](const FText& Label, float FBlueCoastPlayerOptions::* Field, float Min, float Max, float Step, const FText& Suffix, float Display = 1.0f) -> TSharedRef<SWidget>
	{
		return BlueCoastUI::FloatRow(Label, TAttribute<float>::CreateLambda([O, Field, Display]() { return O() ? O()->*Field * Display : 0.0f; }),
			[O, Apply, Field, Display](float V) { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = V / Display; Apply(); } }, Min, Max, Step, Suffix);
	};
	auto ListRow = [O, Apply](const FText& Label, int32 FBlueCoastPlayerOptions::* Field, TArray<FText> Names) -> TSharedRef<SWidget>
	{
		const int32 N = Names.Num();
		return BlueCoastUI::CycleRow(Label,
			TAttribute<FText>::CreateLambda([O, Field, Names]() { const FBlueCoastPlayerOptions* P = O(); return P ? Names[FMath::Clamp(P->*Field, 0, Names.Num() - 1)] : FText::GetEmpty(); }),
			FOnClicked::CreateLambda([O, Apply, Field, N]() { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = (P->*Field + N - 1) % N; Apply(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([O, Apply, Field, N]() { if (FBlueCoastPlayerOptions* P = O()) { P->*Field = (P->*Field + 1) % N; Apply(); } return FReply::Handled(); }));
	};

	// ---- Graphics
	TSharedRef<SVerticalBox> Gfx = SNew(SVerticalBox);
	Gfx->AddSlot().AutoHeight()[Section(LOCTEXT("GfxPreset", "QUALITY"))];
	Gfx->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Quality", "Overall preset"),
		TAttribute<FText>::CreateLambda([O]() { const FBlueCoastPlayerOptions* P = O(); return P ? FText::FromString(QNames[FMath::Clamp(P->GraphicsQuality, 0, 4)]) : FText::GetEmpty(); }),
		FOnClicked::CreateLambda([O, Apply]() { if (FBlueCoastPlayerOptions* P = O()) { P->GraphicsQuality = FMath::Max(0, P->GraphicsQuality - 1); Apply(); } return FReply::Handled(); }),
		FOnClicked::CreateLambda([O, Apply]() { if (FBlueCoastPlayerOptions* P = O()) { P->GraphicsQuality = FMath::Min(4, P->GraphicsQuality + 1); Apply(); } return FReply::Handled(); }))];
	Gfx->AddSlot().AutoHeight()[Note(LOCTEXT("GfxNote", "Each setting below can follow the preset or be set on its own. Recommended for an RTX 5070: Epic, TSR at 100%."))];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("ViewDist", "View distance"), &FBlueCoastPlayerOptions::ViewDistanceQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Shadows", "Shadows"), &FBlueCoastPlayerOptions::ShadowQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("GI", "Global illumination (Lumen)"), &FBlueCoastPlayerOptions::GlobalIlluminationQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Refl", "Reflections (water and gelcoat)"), &FBlueCoastPlayerOptions::ReflectionQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Post", "Post-processing"), &FBlueCoastPlayerOptions::PostProcessQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Tex", "Textures"), &FBlueCoastPlayerOptions::TextureQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Fx", "Effects (spray, wakes)"), &FBlueCoastPlayerOptions::EffectsQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Foliage", "Foliage"), &FBlueCoastPlayerOptions::FoliageQuality)];
	Gfx->AddSlot().AutoHeight()[QRow(LOCTEXT("Shading", "Shading"), &FBlueCoastPlayerOptions::ShadingQuality)];
	Gfx->AddSlot().AutoHeight()[Section(LOCTEXT("GfxAA", "IMAGE"))];
	Gfx->AddSlot().AutoHeight()[ListRow(LOCTEXT("AA", "Anti-aliasing"), &FBlueCoastPlayerOptions::AntiAliasing,
		{ LOCTEXT("AA0", "Off"), LOCTEXT("AA1", "FXAA"), LOCTEXT("AA2", "TAA"), LOCTEXT("AA3", "TSR (best)") })];
	Gfx->AddSlot().AutoHeight()[ListRow(LOCTEXT("DLSS", "NVIDIA DLSS"), &FBlueCoastPlayerOptions::DLSSMode,
		{ LOCTEXT("D0", "Off"), LOCTEXT("D1", "Quality"), LOCTEXT("D2", "Balanced"), LOCTEXT("D3", "Performance"), LOCTEXT("D4", "Ultra Performance"), LOCTEXT("D5", "DLAA (native)") })];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("FG", "DLSS Frame Generation (RTX 40/50)"), &FBlueCoastPlayerOptions::bFrameGeneration)];
	Gfx->AddSlot().AutoHeight()[Note(IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.Enable"))
		? LOCTEXT("DlssOn", "DLSS on replaces anti-aliasing and render resolution. RTX 2070: Quality or Balanced. Frame Generation only on RTX 40/50, best above 50 FPS.")
		: LOCTEXT("DlssOff", "DLSS plugin not installed: TSR and the render-resolution slider are used."))];
	Gfx->AddSlot().AutoHeight()[FRow(LOCTEXT("ResScale", "Render resolution"), &FBlueCoastPlayerOptions::ResolutionScale, 30.0f, 100.0f, 5.0f, LOCTEXT("pctR", "%"))];
	Gfx->AddSlot().AutoHeight()[FRow(LOCTEXT("Bright", "Brightness (gamma)"), &FBlueCoastPlayerOptions::Brightness, 1.5f, 3.2f, 0.1f, FText::GetEmpty())];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("MBlur", "Motion blur"), &FBlueCoastPlayerOptions::bMotionBlur)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("DoF", "Depth of field"), &FBlueCoastPlayerOptions::bDepthOfField)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("Bloom", "Bloom"), &FBlueCoastPlayerOptions::bBloom)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("AO", "Ambient occlusion"), &FBlueCoastPlayerOptions::bAmbientOcclusion)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("Flares", "Lens flares"), &FBlueCoastPlayerOptions::bLensFlares)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("Grain", "Film grain"), &FBlueCoastPlayerOptions::bFilmGrain)];
	Gfx->AddSlot().AutoHeight()[BRow(LOCTEXT("Clouds", "Volumetric clouds"), &FBlueCoastPlayerOptions::bVolumetricClouds)];

	// ---- Display
	TArray<FIntPoint> Res;
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(Res);
	TSharedRef<TArray<FIntPoint>> ResList = MakeShared<TArray<FIntPoint>>(Res);
	auto ResStep = [O, Apply, ResList](int32 Dir)
	{
		FBlueCoastPlayerOptions* P = O();
		if (!P) return FReply::Handled();
		int32 Idx = -1; // -1 = desktop
		for (int32 k = 0; k < ResList->Num(); ++k) { if ((*ResList)[k].X == P->ResolutionX && (*ResList)[k].Y == P->ResolutionY) Idx = k; }
		Idx = FMath::Clamp(Idx + Dir, -1, ResList->Num() - 1);
		P->ResolutionX = Idx < 0 ? 0 : (*ResList)[Idx].X;
		P->ResolutionY = Idx < 0 ? 0 : (*ResList)[Idx].Y;
		Apply();
		return FReply::Handled();
	};
	TSharedRef<SVerticalBox> Disp = SNew(SVerticalBox);
	Disp->AddSlot().AutoHeight()[Section(LOCTEXT("DispS", "DISPLAY"))];
	Disp->AddSlot().AutoHeight()[ListRow(LOCTEXT("WinMode", "Window mode"), &FBlueCoastPlayerOptions::WindowMode,
		{ LOCTEXT("WM0", "Fullscreen"), LOCTEXT("WM1", "Borderless window"), LOCTEXT("WM2", "Window") })];
	Disp->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Resolution", "Resolution"),
		TAttribute<FText>::CreateLambda([O]() { const FBlueCoastPlayerOptions* P = O(); return !P || P->ResolutionX <= 0 ? LOCTEXT("Desktop", "Desktop") : FText::FromString(FString::Printf(TEXT("%d x %d"), P->ResolutionX, P->ResolutionY)); }),
		FOnClicked::CreateLambda([ResStep]() { return ResStep(-1); }), FOnClicked::CreateLambda([ResStep]() { return ResStep(1); }))];
	Disp->AddSlot().AutoHeight()[BRow(LOCTEXT("VSync", "V-Sync"), &FBlueCoastPlayerOptions::bVSync)];
	{
		static const int32 Fps[] = { 0, 30, 60, 90, 120, 144, 165, 240 };
		auto FpsStep = [O, Apply](int32 Dir)
		{
			if (FBlueCoastPlayerOptions* P = O())
			{
				int32 i = 0;
				while (i < 7 && Fps[i] < P->MaxFPS) { ++i; }
				P->MaxFPS = Fps[FMath::Clamp(i + Dir, 0, 7)];
				Apply();
			}
			return FReply::Handled();
		};
		Disp->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("MaxFPS", "Frame rate limit"),
			TAttribute<FText>::CreateLambda([O]() { const FBlueCoastPlayerOptions* P = O(); return !P || P->MaxFPS <= 0 ? LOCTEXT("Unlimited", "Unlimited") : FText::AsNumber(P->MaxFPS); }),
			FOnClicked::CreateLambda([FpsStep]() { return FpsStep(-1); }), FOnClicked::CreateLambda([FpsStep]() { return FpsStep(1); }))];
	}
	Disp->AddSlot().AutoHeight()[FRow(LOCTEXT("FOV", "Field of view"), &FBlueCoastPlayerOptions::FieldOfView, 60.0f, 110.0f, 1.0f, LOCTEXT("degF", "deg"))];

	// ---- World
	TSharedRef<SVerticalBox> World = SNew(SVerticalBox);
	World->AddSlot().AutoHeight()[Section(LOCTEXT("WorldS", "WORLD DETAIL"))];
	World->AddSlot().AutoHeight()[FRow(LOCTEXT("TownDens", "Town and tree density"), &FBlueCoastPlayerOptions::TownDensity, 10.0f, 100.0f, 10.0f, LOCTEXT("pctT", "%"), 100.0f)];
	World->AddSlot().AutoHeight()[FRow(LOCTEXT("TownDist", "Building draw distance"), &FBlueCoastPlayerOptions::TownDrawDistanceKm, 1.0f, 30.0f, 1.0f, LOCTEXT("km", "km"))];
	World->AddSlot().AutoHeight()[Note(LOCTEXT("TownNote", "Density applies the next time the map loads. Lower it if the frame rate drops near Valletta and Sliema."))];
	World->AddSlot().AutoHeight()[Section(LOCTEXT("BoatS", "BOAT DETAIL"))];
	World->AddSlot().AutoHeight()[ListRow(LOCTEXT("BoatDetail", "Helm detail"), &FBlueCoastPlayerOptions::BoatDetail,
		{ LOCTEXT("BD0", "Low (static dash)"), LOCTEXT("BD1", "High (working helm on your boat)"), LOCTEXT("BD2", "Ultra (working helms on every boat)") })];
	World->AddSlot().AutoHeight()[Note(LOCTEXT("BoatDetailNote", "Working helm: live speed, rev, trim, temperature, fuel and voltage gauges, a turning wheel and moving throttle levers. Hull and engine detail is streamed by Nanite and needs no setting."))];
	World->AddSlot().AutoHeight()[BRow(LOCTEXT("Captain", "Show the captain at the helm"), &FBlueCoastPlayerOptions::bShowCaptain)];
	World->AddSlot().AutoHeight()[Section(LOCTEXT("TrafficS", "TRAFFIC"))];
	World->AddSlot().AutoHeight()[FRow(LOCTEXT("AIBoats", "AI boats cruising round the islands"), &FBlueCoastPlayerOptions::AIBoatCount, 0.0f, 40.0f, 1.0f, FText::GetEmpty())];
	World->AddSlot().AutoHeight()[Note(LOCTEXT("AIBoatsNote", "Skippers run between ports, marinas and beaches, keep to deep water and pass other boats to starboard. Set by whoever hosts; applies the next time a session starts."))];

	// ---- Audio
	TSharedRef<SVerticalBox> Audio = SNew(SVerticalBox);
	Audio->AddSlot().AutoHeight()[Section(LOCTEXT("AudioS", "AUDIO"))];
	Audio->AddSlot().AutoHeight()[FRow(LOCTEXT("Master", "Master volume"), &FBlueCoastPlayerOptions::MasterVolume, 0.0f, 100.0f, 5.0f, LOCTEXT("pctM", "%"), 100.0f)];
	Audio->AddSlot().AutoHeight()[FRow(LOCTEXT("EngineVol", "Engine volume"), &FBlueCoastPlayerOptions::EngineVolume, 0.0f, 100.0f, 5.0f, LOCTEXT("pctE", "%"), 100.0f)];

	// ---- Controls
	TSharedRef<TArray<FString>> Binds = MakeShared<TArray<FString>>(LoadBindings());
	TSharedRef<SVerticalBox> Ctrl = SNew(SVerticalBox);
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("CtrlS", "DRIVING"))];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("SteerSens", "Steering sensitivity"), &FBlueCoastPlayerOptions::SteeringSensitivity, 0.3f, 2.0f, 0.05f, FText::GetEmpty())];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("ManualGears", "Separate shift buttons (off = single-lever control box)"), &FBlueCoastPlayerOptions::bManualGears)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("HandThrottle", "Hand throttle: each press moves the lever one notch (neutral, in gear, then 5 % steps) and it stays (off = triggers act like pedals)"), &FBlueCoastPlayerOptions::bHandThrottle)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("Rumble", "Controller vibration"), &FBlueCoastPlayerOptions::bRumble)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("RumbleStr", "Vibration strength"), &FBlueCoastPlayerOptions::RumbleStrength, 0.0f, 200.0f, 10.0f, LOCTEXT("pctV", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("CamS", "CAMERA - MOUSE"))];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("MouseSens", "Mouse look sensitivity"), &FBlueCoastPlayerOptions::MouseLookSensitivity, 10.0f, 300.0f, 5.0f, LOCTEXT("pctMS", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("InvMouse", "Invert mouse up / down"), &FBlueCoastPlayerOptions::bInvertMouseY)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("MouseHold", "Look only while holding the right mouse button"), &FBlueCoastPlayerOptions::bMouseLookHold)];
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("CamPad", "CAMERA - CONTROLLER"))];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("StickSens", "Right stick look sensitivity"), &FBlueCoastPlayerOptions::StickLookSensitivity, 10.0f, 300.0f, 5.0f, LOCTEXT("pctSS", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("InvStick", "Invert right stick up / down"), &FBlueCoastPlayerOptions::bInvertStickY)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("StickDZ", "Right stick deadzone"), &FBlueCoastPlayerOptions::StickDeadzone, 0.0f, 50.0f, 1.0f, LOCTEXT("pctDZ", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("CamBeh", "CAMERA - BEHAVIOUR"))];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("AutoC", "Return behind the boat after (0 = never)"), &FBlueCoastPlayerOptions::CameraAutoCenterDelay, 0.0f, 10.0f, 0.5f, LOCTEXT("sec", "s"))];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("CamSmooth", "Chase camera smoothing (0 = rigid)"), &FBlueCoastPlayerOptions::CameraSmoothing, 0.0f, 200.0f, 10.0f, LOCTEXT("pctCS", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("ChaseDist", "Chase camera distance"), &FBlueCoastPlayerOptions::ChaseDistance, 50.0f, 250.0f, 5.0f, LOCTEXT("pctCD", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("ChaseHt", "Chase camera height"), &FBlueCoastPlayerOptions::ChaseHeight, 30.0f, 300.0f, 10.0f, LOCTEXT("pctCH", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("ChaseSw", "Swing out in turns"), &FBlueCoastPlayerOptions::ChaseTurnSwing, 0.0f, 100.0f, 5.0f, LOCTEXT("pctTS", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("HeadMo", "First person head movement"), &FBlueCoastPlayerOptions::HelmHeadMotion, 0.0f, 150.0f, 5.0f, LOCTEXT("pctHM", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("Horizon", "First person horizon lock (100% = level horizon)"), &FBlueCoastPlayerOptions::HelmHorizonLock, 0.0f, 100.0f, 5.0f, LOCTEXT("pctHL", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("WheelS", "STEERING WHEEL"))];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("InvSteer", "Invert steering"), &FBlueCoastPlayerOptions::bInvertWheelSteering)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("InvPedal", "Invert pedals"), &FBlueCoastPlayerOptions::bInvertWheelPedals)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("PedalRange", "Pedals use full range (off if they only work from halfway)"), &FBlueCoastPlayerOptions::bWheelPedalFullRange)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("WheelFF", "Force feedback"), &FBlueCoastPlayerOptions::bWheelForceFeedback)];
	Ctrl->AddSlot().AutoHeight()[FRow(LOCTEXT("WheelFFStr", "Force feedback strength"), &FBlueCoastPlayerOptions::WheelForceStrength, 0.0f, 200.0f, 10.0f, LOCTEXT("pctFF", "%"), 100.0f)];
	Ctrl->AddSlot().AutoHeight()[BRow(LOCTEXT("WheelFFInv", "Invert force direction (if the wheel pulls away from centre)"), &FBlueCoastPlayerOptions::bInvertWheelForce)];
	Ctrl->AddSlot().AutoHeight()
	[
		SNew(SBox).Padding(FMargin(0, 2, 0, 6))
		[
			SNew(STextBlock).Font(BlueCoastUI::Font(11)).ColorAndOpacity(FSlateColor(DimText)).AutoWrapText(true)
			.Text_Lambda([]()
			{
				const FBlueCoastWheelFF& FF = FBlueCoastWheelFF::Get();
				return FF.HasWheel() ? FText::Format(LOCTEXT("FFOn", "Force feedback wheel: {0}"), FText::FromString(FF.GetDeviceName()))
					: LOCTEXT("FFOff", "No force-feedback wheel active yet (it connects once you are driving with the game window in front).");
			})
		]
	];
	Ctrl->AddSlot().AutoHeight()[Section(LOCTEXT("KeysS", "KEYBOARD BINDINGS (click, then press the new key)"))];
	for (int32 k = 0; k < (int32)UE_ARRAY_COUNT(BindRows); ++k)
	{
		Ctrl->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(BindRows[k].Label)).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor))]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(220.0f).HeightOverride(36.0f)
				[
					SNew(SBlueCoastKeyCapture)
					.KeyText_Lambda([Binds, k]() { return FKey(FName(*(*Binds)[k])).GetDisplayName(); })
					.OnKey_Lambda([Binds, k, W](FKey Key) { (*Binds)[k] = Key.GetFName().ToString(); SaveBindings(*Binds, W); })
				]
			]
		];
	}
	Ctrl->AddSlot().AutoHeight().Padding(0, 8)[BlueCoastUI::MenuButton(LOCTEXT("ResetKeys", "Reset keys to defaults"), FOnClicked::CreateLambda([Binds, W]()
	{
		IFileManager::Get().Delete(*ControlsPath());
		*Binds = LoadBindings();
		SaveBindings(*Binds, W);
		return FReply::Handled();
	}))];
	Ctrl->AddSlot().AutoHeight()[Note(LOCTEXT("PadNote", "Gamepad: RT/LT throttle, left stick steer, right stick look, Y camera, A/X/B gears, D-pad trim. Wheel buttons are set in Config (WheelSteerAxis etc.)."))];

	// ---- Gameplay
	TSharedRef<SVerticalBox> Play = SNew(SVerticalBox);
	Play->AddSlot().AutoHeight()[Section(LOCTEXT("PlayS", "GAMEPLAY"))];
	Play->AddSlot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("Name", "Player name"), O() ? O()->PlayerName : FString(), [O](const FString& S) { if (FBlueCoastPlayerOptions* P = O()) P->PlayerName = S.Left(24); })];
	Play->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Units", "Speed units"),
		TAttribute<FText>::CreateLambda([O]() { const FBlueCoastPlayerOptions* P = O(); if (!P) return FText::GetEmpty(); return P->Units == ESpeedUnits::Knots ? LOCTEXT("Kn", "Knots") : P->Units == ESpeedUnits::MPH ? LOCTEXT("Mph", "MPH") : LOCTEXT("Kmh", "km/h"); }),
		FOnClicked::CreateLambda([O, Apply]() { if (FBlueCoastPlayerOptions* P = O()) { P->Units = static_cast<ESpeedUnits>((static_cast<int32>(P->Units) + 2) % 3); Apply(); } return FReply::Handled(); }),
		FOnClicked::CreateLambda([O, Apply]() { if (FBlueCoastPlayerOptions* P = O()) { P->Units = static_cast<ESpeedUnits>((static_cast<int32>(P->Units) + 1) % 3); Apply(); } return FReply::Handled(); }))];
	Play->AddSlot().AutoHeight()[Section(LOCTEXT("CamS", "CAMERAS"))];
	Play->AddSlot().AutoHeight()[Section(LOCTEXT("CreditS", "MAP DATA"))];
	Play->AddSlot().AutoHeight()[Note(LOCTEXT("Credit", "Buildings, roads and coast features (c) OpenStreetMap contributors, via Overture Maps (ODbL). Terrain: Copernicus GLO-30 DEM (c) DLR / Airbus, EU and ESA."))];
	Play->AddSlot().AutoHeight()[Note(LOCTEXT("CamNote", "C / Y cycles: Chase, Helm, Bow, Water level, Free orbit (mouse wheel zooms), Cinematic. V jumps to the helm. P is photo mode (pauses in single player)."))];

	const TArray<TPair<FText, TSharedRef<SWidget>>> Tabs = {
		{ LOCTEXT("TGfx", "Graphics"), Gfx }, { LOCTEXT("TDisp", "Display"), Disp }, { LOCTEXT("TWorld", "World"), World },
		{ LOCTEXT("TAudio", "Audio"), Audio }, { LOCTEXT("TCtrl", "Controls"), Ctrl }, { LOCTEXT("TPlay", "Gameplay"), Play } };
	TSharedRef<SHorizontalBox> TabBar = SNew(SHorizontalBox);
	TSharedRef<SWidgetSwitcher> Pages = SNew(SWidgetSwitcher).WidgetIndex_Lambda([Tab]() { return *Tab; });
	for (int32 k = 0; k < Tabs.Num(); ++k)
	{
		TabBar->AddSlot().FillWidth(1.0f).Padding(2, 0)
		[
			SNew(SBox).HeightOverride(40.0f)
			[
				FocusButton(FOnClicked::CreateLambda([Tab, k]() { *Tab = k; return FReply::Handled(); }),
					SNew(STextBlock).Text(Tabs[k].Key).Font(BlueCoastUI::Font(13, true))
					.ColorAndOpacity_Lambda([Tab, k]() { return FSlateColor(*Tab == k ? Accent : TextColor); }))
			]
		];
		Pages->AddSlot()[SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll) + SScrollBox::Slot()[Tabs[k].Value]];
	}

	ChildSlot
	[
		SNew(SBox).MaxDesiredHeight(900.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("Settings", "Settings"))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 6)[TabBar]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(2.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(Accent.R, Accent.G, Accent.B, 0.5f))]]
			+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0, 6)[Pages]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back", "Back"), FOnClicked::CreateLambda([W, Back = InArgs._OnBack]() { if (W.IsValid()) { W->ApplyOptions(); W->SaveAll(); } return Back.IsBound() ? Back.Execute() : FReply::Handled(); }))]
		]
	];
}

// ------------------------------------------------------------------ main menu

void SBlueCoastMainMenu::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	PC = InArgs._Controller;
	JoinAddress = GI.IsValid() ? GI->GetOptions().LastJoinAddress : TEXT("127.0.0.1");
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;

	auto RightPanel = [](TSharedRef<SWidget> Content, float Width) -> TSharedRef<SWidget>
	{
		return SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(60, 40))[Panel(Content, Width)];
	};

	OpenedAt = ShownAt = FSlateApplication::Get().GetCurrentTime();
	Pages.Add(BuildHome());
	Pages.Add(RightPanel(BuildHost(true), 720.0f));
	Pages.Add(RightPanel(BuildHost(false), 720.0f));
	Pages.Add(RightPanel(BuildJoin(), 620.0f));
	Pages.Add(BuildGarage());
	Pages.Add(RightPanel(SNew(SBlueCoastSettings).GameInstance(GI).OnBack(FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0)), 760.0f));

	TSharedRef<SWidgetSwitcher> Sw = SAssignNew(Switcher, SWidgetSwitcher);
	for (int32 i = 0; i < Pages.Num(); ++i)
	{
		// every page except home (whose parts animate on their own) fades and slides in
		Sw->AddSlot()[i == 0 ? Pages[i].ToSharedRef() : BlueCoastUI::Entrance(Pages[i].ToSharedRef(), &ShownAt, 0.0f, i == 4 ? FVector2D(0.0f, 30.0f) : FVector2D(90.0f, 0.0f), 0.35f)];
	}
	auto HomeOnly = [this]() { return Switcher.IsValid() && Switcher->GetActiveWidgetIndex() == 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; };
	const double* Shown = &ShownAt;
	const double* Opened = &OpenedAt;

	ChildSlot
	[
		SNew(SOverlay)
		// cinematic letterbox bar (top) that slides away when the menu opens
		+ SOverlay::Slot().VAlign(VAlign_Top)
		[
			SNew(SBox).Visibility(EVisibility::HitTestInvisible)
			.HeightOverride_Lambda([Opened]() { return FOptionalSize(FMath::Lerp(140.0f, 0.0f, BlueCoastUI::EaseIn(*Opened, 0.2f, 1.2f))); })
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor::Black)
			]
		]
		// soft shade on the left so the title reads on any background
		+ SOverlay::Slot().HAlign(HAlign_Left)
		[
			SNew(SBox).WidthOverride(900.0f).Visibility_Lambda(HomeOnly)
			[
				SNew(SBorder).BorderImage(White())
				.BorderBackgroundColor_Lambda([Shown]() { return FSlateColor(FLinearColor(0.0f, 0.01f, 0.03f, 0.3f * BlueCoastUI::EaseIn(*Shown, 0.0f, 0.6f))); })
			]
		]
		// Title, top left (home page only: the garage uses the whole screen)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(70, 50)
		[
			SNew(SVerticalBox)
			.Visibility_Lambda(HomeOnly)
			+ SVerticalBox::Slot().AutoHeight()
			[
				BlueCoastUI::Entrance(SNew(STextBlock).Text(LOCTEXT("Logo", "BLUE COAST")).Font(BlueCoastUI::Font(72, true))
					.ColorAndOpacity(FSlateColor(TextColor)).ShadowOffset(FVector2D(3.0f, 3.0f)).ShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.6f)),
					Shown, 0.1f, FVector2D(-80.0f, 0.0f), 0.7f)
			]
			// accent line that draws itself under the logo, then gently breathes
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(4, 2, 0, 6)
			[
				SNew(SBox).HeightOverride(4.0f)
				.WidthOverride_Lambda([Shown]()
				{
					const float Grow = BlueCoastUI::EaseIn(*Shown, 0.45f, 0.8f);
					const float Breathe = 1.0f + 0.06f * FMath::Sin(float(FSlateApplication::Get().GetCurrentTime()) * 1.6f);
					return FOptionalSize(420.0f * Grow * Breathe);
				})
				[
					SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Accent)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BlueCoastUI::Entrance(SNew(STextBlock).Text(LOCTEXT("Tag", "BOATING SIMULATOR")).Font(BlueCoastUI::Font(20, true)).ColorAndOpacity(FSlateColor(Accent)),
					Shown, 0.35f, FVector2D(-60.0f, 0.0f), 0.6f)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 24, 0, 0)
			[
				BlueCoastUI::Entrance(SNew(STextBlock).Font(BlueCoastUI::Font(16)).ColorAndOpacity(FSlateColor(TextColor)).Text_Lambda([W]()
				{
					const FBoatLoadout* L = W.IsValid() ? W->GetSelectedLoadout() : nullptr;
					return L ? FText::Format(LOCTEXT("YourBoat", "Your boat: {0}  ({1})"), FText::FromString(L->Nickname), UBoatCatalog::GetBoat(L->BoatIndex).DisplayName) : FText::GetEmpty();
				}), Shown, 0.6f, FVector2D(-40.0f, 0.0f), 0.6f)
			]
		]
		// dark strip behind the tiles, fading in, with drifting swell lines
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).HeightOverride(260.0f).Visibility_Lambda(HomeOnly)
			[
				SNew(SBorder).BorderImage(FStyleDefaults::GetNoBrush()).Padding(0.0f)
				.ColorAndOpacity_Lambda([Shown]() { return FLinearColor(1.0f, 1.0f, 1.0f, BlueCoastUI::EaseIn(*Shown, 0.0f, 0.5f)); })
				[
				SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.015f, 0.035f, 0.07f, 0.6f))]
				+ SOverlay::Slot()[SNew(SBlueCoastMenuWaves)]
				+ SOverlay::Slot().VAlign(VAlign_Top)[SNew(SBox).HeightOverride(2.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(Accent.R, Accent.G, Accent.B, 0.5f))]]
				]
			]
		]
		+ SOverlay::Slot()[Sw]
		// cinematic letterbox bar (bottom)
		+ SOverlay::Slot().VAlign(VAlign_Bottom)
		[
			SNew(SBox).Visibility(EVisibility::HitTestInvisible)
			.HeightOverride_Lambda([Opened]() { return FOptionalSize(FMath::Lerp(140.0f, 0.0f, BlueCoastUI::EaseIn(*Opened, 0.2f, 1.2f))); })
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor::Black)
			]
		]
		// status line + controls hint
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(70, 0, 0, 18)
		[
			SNew(STextBlock).Font(BlueCoastUI::Font(13)).ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.8f, 0.4f)))
			.Text_Lambda([W]() { return W.IsValid() ? FText::FromString(W->StatusMessage) : FText::GetEmpty(); })
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 40, 18)
		[
			SNew(STextBlock).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(DimText))
			.Text(LOCTEXT("Hints", "D-pad / stick / arrows: move     A / Enter: select     left-right: change value     B / Esc: back"))
		]
	];
	BlueCoastUI::FocusFirstIn(AsShared(), Pages[0]);
}

FReply SBlueCoastMainMenu::Show(int32 Page)
{
	if (Switcher.IsValid() && Pages.IsValidIndex(Page))
	{
		Switcher->SetActiveWidgetIndex(Page);
		ShownAt = FSlateApplication::Get().GetCurrentTime();
		BlueCoastUI::FocusFirstIn(AsShared(), Pages[Page]);
	}
	return FReply::Handled();
}

FReply SBlueCoastMainMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (IsBackKey(Event.GetKey()) && Switcher.IsValid() && Switcher->GetActiveWidgetIndex() != 0)
	{
		if (GI.IsValid())
		{
			GI->ApplyOptions();
			GI->SaveAll();
		}
		return Show(0);
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildHome()
{
	TWeakObjectPtr<ABlueCoastPlayerController> P = PC;
	int32 N = 0;
	const double* Shown = &ShownAt;
	auto Stagger = [&N, Shown](TSharedRef<SWidget> W) { return BlueCoastUI::Entrance(W, Shown, 0.15f + 0.07f * N++, FVector2D(0.0f, 70.0f), 0.5f); };
	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(40, 0, 40, 60))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("FreeRoam", "FREE ROAM"), LOCTEXT("FreeRoamD", "Explore the coast on your own"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 1)))]
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("Host", "HOST"), LOCTEXT("HostD", "Start a server for friends"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 2)))]
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("Join", "JOIN"), LOCTEXT("JoinD", "Connect to a friend's server"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 3)))]
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("Garage", "GARAGE"), LOCTEXT("GarageD", "Pick, paint and power your boat"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 4)))]
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("SettingsBtn", "SETTINGS"), LOCTEXT("SettingsD", "Graphics, sound, controls, wheel"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 5)))]
			+ SHorizontalBox::Slot().AutoWidth()[Stagger(BlueCoastUI::Tile(LOCTEXT("Quit", "QUIT"), LOCTEXT("QuitD", "Back to the desktop"), FOnClicked::CreateLambda([P]()
				{
					if (P.IsValid()) { UKismetSystemLibrary::QuitGame(P.Get(), P.Get(), EQuitPreference::Quit, false); }
					return FReply::Handled();
				})))]
		];
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildHost(bool bOffline)
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	FBlueCoastServerSettings* S = W.IsValid() ? &W->GetServerSettings() : nullptr;
	check(S);
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[BlueCoastUI::Title(bOffline ? LOCTEXT("Offline", "Free Roam") : LOCTEXT("HostTitle", "Host Server"))];
	// Start first, so A starts straight away; the conditions are below it.
	Box->AddSlot().AutoHeight().Padding(0, 8, 0, 4)
	[
		BlueCoastUI::MenuButton(bOffline ? LOCTEXT("Start", "Start") : LOCTEXT("StartHost", "Start Server"),
			FOnClicked::CreateLambda([W, bOffline]()
			{
				if (W.IsValid())
				{
					W->SaveAll();
					bOffline ? W->PlayOffline(W->GetServerSettings()) : W->HostGame(W->GetServerSettings());
				}
				return FReply::Handled();
			}))
	];
	if (!bOffline)
	{
		Box->AddSlot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("SrvName", "Server name"), S->ServerName, [S](const FString& V) { S->ServerName = V.Left(40); })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::IntRow(LOCTEXT("MaxP", "Max players"), TAttribute<int32>::CreateLambda([S]() { return S->MaxPlayers; }), [S](int32 V) { S->MaxPlayers = V; }, 2, 32)];
		Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Coll", "Boat-to-boat collisions"), TAttribute<bool>::CreateLambda([S]() { return S->bBoatCollisions; }), [S](bool B) { S->bBoatCollisions = B; })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Names", "Show player names"), TAttribute<bool>::CreateLambda([S]() { return S->bShowPlayerNames; }), [S](bool B) { S->bShowPlayerNames = B; })];
	}
	Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Unres", "Allow builds over the capacity plate"), TAttribute<bool>::CreateLambda([S]() { return S->bAllowUnrestrictedBuilds; }), [S](bool B) { S->bAllowUnrestrictedBuilds = B; })];
	Box->AddSlot().AutoHeight().Padding(0, 12, 0, 4)[SNew(STextBlock).Text(LOCTEXT("Cond", "WEATHER & SEA")).Font(BlueCoastUI::Font(14, true)).ColorAndOpacity(FSlateColor(Accent))];
	Box->AddSlot().AutoHeight()[SNew(SBlueCoastEnvironment).Env(&S->Environment)];
	if (!bOffline)
	{
		Box->AddSlot().AutoHeight().Padding(0, 8)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.0f)))
			.Text(LOCTEXT("PortHelp", "Friends join with your public IP. Forward UDP port 7777 on your router to this PC (and allow the game through Windows Firewall)."))];
	}
	Box->AddSlot().AutoHeight().Padding(0, 6, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("Back2", "Back"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0))];
	return SNew(SBox).MaxDesiredHeight(900.0f)
		[
			SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll) + SScrollBox::Slot()[Box]
		];
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildJoin()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("JoinTitle", "Join Server"))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("Addr", "Host IP (or IP:port)"), JoinAddress, [this](const FString& V) { JoinAddress = V; })]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.85f, 1.0f)))
			.Text(LOCTEXT("JoinHelp", "Your selected garage boat comes with you; other players see your exact build."))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Connect", "Connect"),
			FOnClicked::CreateLambda([this, W]() { if (W.IsValid()) { W->JoinGame(JoinAddress); } return FReply::Handled(); }))]
		+ SVerticalBox::Slot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Back3", "Back"), FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0))];
}

TSharedRef<SWidget> SBlueCoastMainMenu::BuildGarage()
{
	return SNew(SBlueCoastGarage).GameInstance(GI).Controller(PC).InGame(false).OnBack(FOnClicked::CreateSP(this, &SBlueCoastMainMenu::Show, 0));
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
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("MapBtn", "Map"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 5))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Swap", "Quick change (boat, paint)"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 1))];
	if (bHost)
	{
		Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("EnvBtn", "Weather & sea (host)"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 2))];
	}
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Settings2", "Settings"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 3))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("Players", "Players"), FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 4))];
	Home->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(bHost ? LOCTEXT("StopHost", "Stop server & main menu") : LOCTEXT("Leave", "Leave to main menu"),
		FOnClicked::CreateLambda([W]() { if (W.IsValid()) W->ReturnToMainMenu(); return FReply::Handled(); }))];

	TSharedRef<SVerticalBox> EnvPage = SNew(SVerticalBox);
	EnvPage->AddSlot().AutoHeight()[BlueCoastUI::Title(LOCTEXT("EnvTitle", "Weather & sea"))];
	EnvPage->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("ApplyEnv", "Apply for everyone"),
		FOnClicked::CreateLambda([this, P]() { if (P.IsValid()) P->ServerSetEnvironment(LiveEnv); return FReply::Handled(); }))];
	EnvPage->AddSlot().AutoHeight()[SNew(SBlueCoastEnvironment).Env(&LiveEnv)];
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

	auto LeftPanel = [](TSharedRef<SWidget> Content, float Width) -> TSharedRef<SWidget>
	{
		return SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(80, 40))[Panel(Content, Width)];
	};
	Pages.Add(LeftPanel(Home, 480.0f));
	bOpenedAtDockyard = InArgs._Dockyard;
	Pages.Add(SNew(SBlueCoastGarage).GameInstance(GI).Controller(PC).InGame(true).Dockyard(InArgs._Dockyard).DockyardName(InArgs._DockyardName)
		.OnBack(FOnClicked::CreateLambda([this]()
		{
			// opened at a dockyard: Back returns straight to the water
			if (bOpenedAtDockyard && PC.IsValid()) { if (GI.IsValid()) { GI->SaveAll(); } PC->CloseMenus(); return FReply::Handled(); }
			return Show(0);
		})));
	Pages.Add(LeftPanel(SNew(SBox).MaxDesiredHeight(900.0f)[SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll) + SScrollBox::Slot()[EnvPage]], 760.0f));
	Pages.Add(LeftPanel(SNew(SBlueCoastSettings).GameInstance(W).OnBack(FOnClicked::CreateSP(this, &SBlueCoastPauseMenu::Show, 0)), 760.0f));
	Pages.Add(LeftPanel(PlayersPage, 480.0f));
	Pages.Add(SNew(SBox).Padding(FMargin(40, 30))
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.0f, 0.02f, 0.05f, 0.9f)).Padding(10.0f)
			[
				SNew(SBlueCoastMap).Controller(PC)
			]
		]);

	TSharedRef<SWidgetSwitcher> Sw = SAssignNew(Switcher, SWidgetSwitcher);
	for (const TSharedPtr<SWidget>& Pg : Pages)
	{
		Sw->AddSlot()[Pg.ToSharedRef()];
	}

	ChildSlot
	[
		SNew(SOverlay)
		// the game keeps showing behind the menu, softly blurred (not over the garage studio)
		+ SOverlay::Slot()
		[
			SNew(SBackgroundBlur)
			.BlurStrength_Lambda([this]() { return Switcher.IsValid() && Switcher->GetActiveWidgetIndex() == 1 ? 0.0f : 12.0f; })
		]
		+ SOverlay::Slot()
		[
			SNew(SBorder).BorderImage(White())
			.BorderBackgroundColor_Lambda([this]() { return FSlateColor(FLinearColor(0, 0, 0, Switcher.IsValid() && Switcher->GetActiveWidgetIndex() == 1 ? 0.0f : 0.25f)); })
		]
		+ SOverlay::Slot()[Sw]
	];
	bOpenedOnMap = InArgs._StartPage == 5;
	if (InArgs._StartPage != 0 && Pages.IsValidIndex(InArgs._StartPage))
	{
		Switcher->SetActiveWidgetIndex(InArgs._StartPage);
		if (InArgs._StartPage == 1 && PC.IsValid())
		{
			PC->EnterShowroom();   // straight into the dockyard studio
		}
	}
	BlueCoastUI::FocusFirstIn(AsShared(), Pages[Switcher->GetActiveWidgetIndex()]);
}

FReply SBlueCoastPauseMenu::Show(int32 Page)
{
	if (Switcher.IsValid() && Pages.IsValidIndex(Page))
	{
		const int32 Old = Switcher->GetActiveWidgetIndex();
		Switcher->SetActiveWidgetIndex(Page);
		// The garage is its own scene: cut to the studio and back.
		if (PC.IsValid())
		{
			if (Page == 1 && Old != 1)
			{
				PC->EnterShowroom();
			}
			else if (Page != 1 && Old == 1)
			{
				PC->ExitShowroom();
			}
		}
		BlueCoastUI::FocusFirstIn(AsShared(), Pages[Page]);
	}
	return FReply::Handled();
}

FReply SBlueCoastPauseMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey K = Event.GetKey();
	const bool bOnMap = Switcher.IsValid() && Switcher->GetActiveWidgetIndex() == 5;
	if (IsBackKey(K) || K == EKeys::Gamepad_Special_Right || (K == EKeys::M && bOnMap))
	{
		if (GI.IsValid())
		{
			GI->ApplyOptions();
			GI->SaveAll();
		}
		// opened straight onto the map with M: Back / M returns to the game, not to the pause menu
		const bool bCloseFromMap = bOnMap && (bOpenedOnMap || K == EKeys::M);
		if (Switcher.IsValid() && Switcher->GetActiveWidgetIndex() != 0 && K != EKeys::Gamepad_Special_Right && !bCloseFromMap)
		{
			return Show(0);
		}
		TSharedRef<SWidget> KeepAlive = AsShared();
		if (PC.IsValid())
		{
			PC->CloseMenus();
		}
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}


// ---------------------------------------------------------------- Garage editor

namespace
{
	struct FNamedColor { const TCHAR* Name; FLinearColor Color; };
	const FNamedColor HullColors[] = {
		{TEXT("Navy"), FLinearColor(0.0f, 0.09f, 0.35f)}, {TEXT("Arctic White"), FLinearColor(0.85f, 0.86f, 0.86f)},
		{TEXT("Racing Red"), FLinearColor(0.55f, 0.01f, 0.01f)}, {TEXT("Jet Black"), FLinearColor(0.01f, 0.01f, 0.012f)},
		{TEXT("Gunmetal"), FLinearColor(0.12f, 0.13f, 0.14f)}, {TEXT("Sea Foam"), FLinearColor(0.35f, 0.7f, 0.62f)},
		{TEXT("Electric Blue"), FLinearColor(0.0f, 0.25f, 0.9f)}, {TEXT("Sunburst Yellow"), FLinearColor(0.95f, 0.65f, 0.02f)},
		{TEXT("Lime"), FLinearColor(0.3f, 0.8f, 0.05f)}, {TEXT("Hot Pink"), FLinearColor(0.9f, 0.05f, 0.4f)},
		{TEXT("Orange"), FLinearColor(0.95f, 0.3f, 0.01f)}, {TEXT("Silver Metallic"), FLinearColor(0.55f, 0.57f, 0.6f)},
		{TEXT("Varnished Mahogany"), FLinearColor(0.25f, 0.08f, 0.02f)}, {TEXT("Purple Flake"), FLinearColor(0.3f, 0.02f, 0.5f)},
	};
	constexpr int32 NumHullColors = UE_ARRAY_COUNT(HullColors);

	int32 FindColor(const FLinearColor& C)
	{
		for (int32 i = 0; i < NumHullColors; ++i)
		{
			if (HullColors[i].Color.Equals(C, 0.01f))
			{
				return i;
			}
		}
		return 0;
	}
}

void SBlueCoastGarage::Construct(const FArguments& InArgs)
{
	GI = InArgs._GameInstance;
	PC = InArgs._Controller;
	OnBack = InArgs._OnBack;
	bInGame = InArgs._InGame;
	bDockyard = InArgs._Dockyard;
	DockyardName = InArgs._DockyardName;
	ChildSlot[SAssignNew(Host, SBox)];
	Rebuild();
}

FBoatLoadout* SBlueCoastGarage::Sel() const
{
	if (!GI.IsValid())
	{
		return nullptr;
	}
	TArray<FBoatLoadout>& G = GI->GetGarage();
	const int32 I = GI->GetSelectedBoat();
	return G.IsValidIndex(I) ? &G[I] : nullptr;
}

void SBlueCoastGarage::Rebuild()
{
	if (Host.IsValid())
	{
		Host->SetContent(BuildContent());
	}
	SetTab(Tab);
}

void SBlueCoastGarage::SetTab(int32 NewTab)
{
	Tab = (NewTab + 5) % 5;
	if (TabHost.IsValid())
	{
		TSharedRef<SWidget> Content = BuildTab();
		TabHost->SetContent(Content);
		BlueCoastUI::FocusFirstIn(AsShared(), Content);
	}
}

FReply SBlueCoastGarage::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey K = Event.GetKey();
	if (K == EKeys::Gamepad_LeftShoulder || K == EKeys::PageUp) { SetTab(Tab - 1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightShoulder || K == EKeys::PageDown) { SetTab(Tab + 1); return FReply::Handled(); }
	const bool bLeft = K == EKeys::Gamepad_LeftTrigger || K == EKeys::Q;
	const bool bRight = K == EKeys::Gamepad_RightTrigger || K == EKeys::E;
	if (bLeft || bRight)
	{
		if (ABlueCoastShowroom* S = PC.IsValid() ? PC->GetShowroom() : nullptr)
		{
			S->AddOrbit(bLeft ? -25.0f : 25.0f);
		}
		return FReply::Handled();
	}
	if (IsBackKey(K) && OnBack.IsBound())
	{
		if (GI.IsValid()) { GI->SaveAll(); }
		return OnBack.Execute();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Event);
}

namespace
{
	TSharedRef<SWidget> StatBar(const FText& Label, TFunction<float()> Frac, TFunction<FText()> Value)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(120.0f)[SNew(STextBlock).Text(Label).Font(BlueCoastUI::Font(12, true)).ColorAndOpacity(FSlateColor(DimText))]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0, 6)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[SNew(SBox).HeightOverride(10.0f)[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1, 1, 1, 0.12f))]]
				+ SOverlay::Slot().HAlign(HAlign_Left)
				[
					SNew(SBox).HeightOverride(10.0f).WidthOverride_Lambda([Frac]() { return FOptionalSize(230.0f * FMath::Clamp(Frac(), 0.02f, 1.0f)); })
					[SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Accent)]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0, 0, 0)
			[
				SNew(SBox).WidthOverride(80.0f)[SNew(STextBlock).Text_Lambda([Value]() { return Value(); }).Font(BlueCoastUI::Font(12, true)).ColorAndOpacity(FSlateColor(TextColor))]
			];
	}
}

TSharedRef<SWidget> SBlueCoastGarage::BuildStats()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	auto Calc = [W](FBoatSpec& S) -> FBoatTuning
	{
		const FBoatLoadout* B = W.IsValid() ? W->GetSelectedLoadout() : nullptr;
		return B ? BoatTuning::Compute(UBoatCatalog::GetBoat(B->BoatIndex), *B, S) : FBoatTuning();
	};
	auto HpPerTonne = [Calc]() { FBoatSpec S; const FBoatTuning T = Calc(S); return T.HpEach * T.Engines / FMath::Max(S.MassKg / 1000.0f, 0.1f); };
	auto Handling = [Calc]() { FBoatSpec S; const FBoatTuning T = Calc(S); return FMath::Clamp((1.25f - S.LengthM / 16.0f) * FMath::Clamp(T.Grip, 0.6f, 1.2f), 0.05f, 1.0f); };

	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(PanelColor).Padding(20.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(BlueCoastUI::Font(22, true)).ColorAndOpacity(FSlateColor(FLinearColor::White)).Text_Lambda([W]()
				{
					const FBoatLoadout* B = W.IsValid() ? W->GetSelectedLoadout() : nullptr;
					return B ? FText::FromString(B->Nickname) : FText::GetEmpty();
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 10)
			[
				SNew(STextBlock).Font(BlueCoastUI::Font(13)).ColorAndOpacity(FSlateColor(Accent)).Text_Lambda([Calc]()
				{
					FBoatSpec S;
					const FBoatTuning T = Calc(S);
					return FText::FromString(FString::Printf(TEXT("%s  |  %.1f m  |  %d x %.0f hp  |  %.0f kg"),
						*S.DisplayName.ToString(), S.LengthM, T.Engines, T.HpEach, S.MassKg));
				})
			]
			+ SVerticalBox::Slot().AutoHeight()[StatBar(LOCTEXT("StTop", "TOP SPEED"),
				[Calc]() { FBoatSpec S; return Calc(S).TopKnots() / 90.0f; },
				[Calc]() { FBoatSpec S; return FText::FromString(FString::Printf(TEXT("%.0f kn"), Calc(S).TopKnots())); })]
			+ SVerticalBox::Slot().AutoHeight()[StatBar(LOCTEXT("StAcc", "ACCELERATION"),
				[HpPerTonne]() { return FMath::Sqrt(HpPerTonne() / 400.0f); },
				[HpPerTonne]() { return FText::FromString(FString::Printf(TEXT("%.0f hp/t"), HpPerTonne())); })]
			+ SVerticalBox::Slot().AutoHeight()[StatBar(LOCTEXT("StHand", "HANDLING"),
				[Handling]() { return Handling(); },
				[Handling]() { return FText::FromString(FString::Printf(TEXT("%.0f / 10"), Handling() * 10.0f)); })]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
			[
				SNew(STextBlock).Font(BlueCoastUI::Font(12)).AutoWrapText(true).ColorAndOpacity(FSlateColor(TextColor)).Text_Lambda([Calc]()
				{
					FBoatSpec S;
					return FText::FromString(BoatTuning::Describe(Calc(S)));
				})
			]
		];
}

TSharedRef<SWidget> SBlueCoastGarage::BuildContent()
{
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	TWeakObjectPtr<ABlueCoastPlayerController> P = PC;
	TWeakPtr<SBlueCoastGarage> Self = SharedThis(this);
	const bool bShowTakeOut = bInGame;

	static const FText TabNames[] = {
		LOCTEXT("TabBoat", "BOAT"), LOCTEXT("TabPaint", "PAINT"), LOCTEXT("TabEngine", "ENGINE"),
		LOCTEXT("TabProp", "PROPELLER"), LOCTEXT("TabAdv", "ADVANCED") };
	TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
	for (int32 i = 0; i < 5; ++i)
	{
		Tabs->AddSlot().AutoWidth().Padding(0, 0, 4, 0)
		[
			SNew(SButton).IsFocusable(false)
			.OnClicked_Lambda([Self, i]() { if (Self.IsValid()) { Self.Pin()->SetTab(i); } return FReply::Handled(); })
			.ButtonColorAndOpacity_Lambda([Self, i]() { return FSlateColor(Self.IsValid() && Self.Pin()->Tab == i ? Accent : FLinearColor(0.1f, 0.15f, 0.24f)); })
			[
				SNew(STextBlock).Text_Lambda([Self, i]() { return (Self.IsValid() && Self.Pin()->IsLocked(i)) ? FText::Format(LOCTEXT("LockedTab", "{0} (dockyard)"), TabNames[i]) : TabNames[i]; })
				.Font(BlueCoastUI::Font(12, true))
			]
		];
	}

	TSharedRef<SVerticalBox> Left = SNew(SVerticalBox);
	Left->AddSlot().AutoHeight()[BlueCoastUI::Title(bInGame && bDockyard
		? FText::Format(LOCTEXT("DockTitle", "DOCKYARD  -  {0}"), FText::FromString(DockyardName.ToUpper()))
		: (bInGame ? LOCTEXT("QuickTitle", "QUICK CHANGE") : LOCTEXT("GarageEdTitle", "GARAGE")))];
	if (bInGame && !bDockyard)
	{
		Left->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(11)).ColorAndOpacity(FSlateColor(DimText))
			.Text(LOCTEXT("QuickNote", "Swap boats and repaint here. Engines, propellers and tuning are fitted at a dockyard: drive slowly up to any port or marina and press G (left stick click)."))];
	}
	Left->AddSlot().AutoHeight().Padding(0, 4, 0, 2)[Tabs];
	Left->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[SNew(STextBlock).Font(BlueCoastUI::Font(11)).ColorAndOpacity(FSlateColor(DimText))
		.Text(LOCTEXT("TabHint", "LB / RB (PgUp / PgDn): change tab     LT / RT (Q / E): turn the boat"))];
	Left->AddSlot().FillHeight(1.0f)[SAssignNew(TabHost, SBox)];
	if (bShowTakeOut)
	{
		Left->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("TakeOut", "Take this boat out"), FOnClicked::CreateLambda([W, P]()
		{
			if (W.IsValid() && P.IsValid()) { P->SelectGarageBoat(W->GetSelectedBoat()); P->CloseMenus(); }
			return FReply::Handled();
		}))];
	}
	Left->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("GarageBack", "Back"), FOnClicked::CreateLambda([W, Back = OnBack]()
	{
		if (W.IsValid()) { W->SaveAll(); }
		return Back.IsBound() ? Back.Execute() : FReply::Handled();
	}))];

	return SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(FMargin(50, 40))
		[
			SNew(SBox).WidthOverride(560.0f)
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(PanelColor).Padding(24.0f)[Left]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(50, 40))
		[
			SNew(SBox).WidthOverride(520.0f)[BuildStats()]
		];
}

TSharedRef<SWidget> SBlueCoastGarage::BuildTab()
{
	if (IsLocked(Tab))
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 20, 0, 8)[SNew(STextBlock).Font(BlueCoastUI::Font(18, true)).Text(LOCTEXT("LockedHead", "Fitted at a dockyard"))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(13)).ColorAndOpacity(FSlateColor(DimText))
				.Text(LOCTEXT("LockedBody", "Engines, propellers, the jack plate and tuning need the yard's crane and mechanics. Head for any port or marina (shown on the map, M), slow down near the quay and press G or click the left stick."))];
	}
	TWeakObjectPtr<UBlueCoastGameInstance> W = GI;
	TWeakPtr<SBlueCoastGarage> Self = SharedThis(this);
	auto L = [W]() -> FBoatLoadout*
	{
		if (!W.IsValid()) { return nullptr; }
		TArray<FBoatLoadout>& G = W->GetGarage();
		return G.IsValidIndex(W->GetSelectedBoat()) ? &G[W->GetSelectedBoat()] : nullptr;
	};
	auto Tune = [L]() -> FBoatTuning
	{
		FBoatSpec Spec;
		const FBoatLoadout* B = L();
		return B ? BoatTuning::Compute(UBoatCatalog::GetBoat(B->BoatIndex), *B, Spec) : FBoatTuning();
	};
	auto Save = [W]() { if (W.IsValid()) { W->SaveAll(); } };
	auto Cycle = [L, Save](TFunction<void(FBoatLoadout&, int32)> Fn, int32 Dir)
	{
		if (FBoatLoadout* B = L()) { Fn(*B, Dir); Save(); }
		return FReply::Handled();
	};

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (!L())
	{
		return Box;
	}

	if (Tab == 0)
	{
		// --- my boats: pick one, then the hull and its length
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("MyBoat", "My boat"),
			TAttribute<FText>::CreateLambda([L]() { const FBoatLoadout* B = L(); return B ? FText::FromString(B->Nickname) : FText::GetEmpty(); }),
			FOnClicked::CreateLambda([W]() { if (W.IsValid() && W->GetGarage().Num() > 0) { const int32 N = W->GetGarage().Num(); W->SetSelectedBoat((W->GetSelectedBoat() + N - 1) % N); W->SaveAll(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([W]() { if (W.IsValid() && W->GetGarage().Num() > 0) { const int32 N = W->GetGarage().Num(); W->SetSelectedBoat((W->GetSelectedBoat() + 1) % N); W->SaveAll(); } return FReply::Handled(); }))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::TextRow(LOCTEXT("Nick", "Name"), L()->Nickname, [L, Save](const FString& S) { if (FBoatLoadout* B = L()) { B->Nickname = S.Left(32); Save(); } })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("BaseHull", "Hull model"),
			TAttribute<FText>::CreateLambda([L]() { const FBoatLoadout* B = L(); return B ? UBoatCatalog::GetBoat(B->BoatIndex).DisplayName : FText::GetEmpty(); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { B.BoatIndex = UBoatCatalog::WrapIndex(B.BoatIndex + D); B.LengthM = 0.0f; }, -1); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { B.BoatIndex = UBoatCatalog::WrapIndex(B.BoatIndex + D); B.LengthM = 0.0f; }, 1); }))];
		auto LengthIndex = [](const FBoatLoadout& B, const TArray<float>& Opts)
		{
			const float Cur = B.LengthM > 0.5f ? B.LengthM : UBoatCatalog::GetBoat(B.BoatIndex).LengthM;
			int32 Best = 0;
			for (int32 i = 1; i < Opts.Num(); ++i)
			{
				if (FMath::Abs(Opts[i] - Cur) < FMath::Abs(Opts[Best] - Cur)) { Best = i; }
			}
			return Best;
		};
		auto StepLength = [L, Save, LengthIndex](int32 Dir)
		{
			if (FBoatLoadout* B = L())
			{
				const float Stock = UBoatCatalog::GetBoat(B->BoatIndex).LengthM;
				const TArray<float> Opts = BoatTuning::LengthOptions(Stock);
				const int32 I = FMath::Clamp(LengthIndex(*B, Opts) + Dir, 0, Opts.Num() - 1);
				B->LengthM = I == 3 ? 0.0f : Opts[I]; // the middle option is the stock length
				Save();
			}
			return FReply::Handled();
		};
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Len", "Hull length (factory sizes)"),
			TAttribute<FText>::CreateLambda([L]()
			{
				const FBoatLoadout* B = L();
				if (!B) { return FText::GetEmpty(); }
				const float M = B->LengthM > 0.5f ? B->LengthM : UBoatCatalog::GetBoat(B->BoatIndex).LengthM;
				return FText::FromString(FString::Printf(TEXT("%.0f ft  (%.1f m)%s"), M / 0.3048f, M, B->LengthM > 0.5f ? TEXT("") : TEXT("  stock")));
			}),
			FOnClicked::CreateLambda([StepLength]() { return StepLength(-1); }),
			FOnClicked::CreateLambda([StepLength]() { return StepLength(1); }))];
		Box->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("NewBoat", "Copy as new boat"), FOnClicked::CreateLambda([W, L, Self]()
		{
			if (W.IsValid() && W->GetGarage().Num() < 40)
			{
				FBoatLoadout Copy = L() ? *L() : FBoatLoadout();
				Copy.Nickname = Copy.Nickname.Left(24) + TEXT(" (copy)");
				W->GetGarage().Add(Copy);
				W->SetSelectedBoat(W->GetGarage().Num() - 1);
				W->SaveAll();
			}
			if (Self.IsValid()) { Self.Pin()->SetTab(0); }
			return FReply::Handled();
		}))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("DelBoat", "Delete this boat"), FOnClicked::CreateLambda([W, Self]()
		{
			if (W.IsValid() && W->GetGarage().Num() > 1)
			{
				W->GetGarage().RemoveAt(W->GetSelectedBoat());
				W->SetSelectedBoat(W->GetSelectedBoat());
				W->SaveAll();
			}
			if (Self.IsValid()) { Self.Pin()->SetTab(0); }
			return FReply::Handled();
		}))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::MenuButton(LOCTEXT("StockBoat", "Reset to stock"), FOnClicked::CreateLambda([L, Save]()
		{
			if (FBoatLoadout* B = L())
			{
				const FString Nick = B->Nickname;
				const int32 Index = B->BoatIndex;
				const FLinearColor Color = B->HullColor;
				*B = FBoatLoadout();
				B->Nickname = Nick;
				B->BoatIndex = Index;
				B->HullColor = Color;
				Save();
			}
			return FReply::Handled();
		}))];
	}
	else if (Tab == 1)
	{
		auto ColorRow = [L, Save](const FText& Label, bool bAccent)
		{
			auto Get = [bAccent](FBoatLoadout& B) -> FLinearColor& { return bAccent ? B.AccentColor : B.HullColor; };
			return BlueCoastUI::CycleRow(Label,
				TAttribute<FText>::CreateLambda([L, Get]() { FBoatLoadout* B = L(); return FText::FromString(B ? HullColors[FindColor(Get(*B))].Name : TEXT("")); }),
				FOnClicked::CreateLambda([L, Save, Get]() { if (FBoatLoadout* B = L()) { Get(*B) = HullColors[(FindColor(Get(*B)) + NumHullColors - 1) % NumHullColors].Color; Save(); } return FReply::Handled(); }),
				FOnClicked::CreateLambda([L, Save, Get]() { if (FBoatLoadout* B = L()) { Get(*B) = HullColors[(FindColor(Get(*B)) + 1) % NumHullColors].Color; Save(); } return FReply::Handled(); }));
		};
		Box->AddSlot().AutoHeight()[ColorRow(LOCTEXT("Paint", "Hull colour"), false)];
		Box->AddSlot().AutoHeight()[ColorRow(LOCTEXT("Accent", "Accent colour"), true)];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Antifoul", "Antifouling (bottom paint)"),
			TAttribute<FText>::CreateLambda([L]() { const FBoatLoadout* B = L(); return FText::FromString(BoatTuning::AntifoulingName(BoatTuning::FindAntifouling(B ? B->AntifoulingId : FString()))); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumAntifouling(); B.AntifoulingId = BoatTuning::AntifoulingId((BoatTuning::FindAntifouling(B.AntifoulingId) + N + D) % N); }, -1); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumAntifouling(); B.AntifoulingId = BoatTuning::AntifoulingId((BoatTuning::FindAntifouling(B.AntifoulingId) + N + D) % N); }, 1); }))];
	}
	else if (Tab == 2)
	{
		// Engines are real models from the catalog: HP, weight, rpm and gear ratio come with the engine.
		auto CurModel = [L, Tune]() -> int32
		{
			const FBoatLoadout* B = L();
			const EEngineKind Drive = B ? UBoatCatalog::DriveKind(UBoatCatalog::GetBoat(B->BoatIndex)) : EEngineKind::Outboard;
			const int32 M = B ? EngineCatalog::Find(B->EngineId) : INDEX_NONE;
			if (M != INDEX_NONE && EngineCatalog::Get(M).Kind == Drive) { return M; }
			const int32 C = EngineCatalog::Closest(Drive, Tune().HpEach);
			return C != INDEX_NONE ? C : EngineCatalog::Closest(EEngineKind::Outboard, Tune().HpEach);
		};
		// per-size power range (hp per engine) for boats that have one, e.g. the Lvant sport boats
		auto InRange = [L](int32 Model)
		{
			const FBoatLoadout* B = L();
			float Lo = 0.0f, Hi = 0.0f;
			if (!B || !HpRangeFor(UBoatCatalog::GetBoat(B->BoatIndex).Id.ToString(), Lo, Hi)) { return true; }
			const float Hp = EngineCatalog::Get(Model).HP;
			return Hp >= Lo - 0.01f && Hp <= Hi + 0.01f;
		};
		auto Fit = [L, Tune, Save, InRange](int32 Model)
		{
			if (!InRange(Model)) { return FReply::Handled(); }   // outside this hull's power range
			if (FBoatLoadout* B = L())
			{
				if (B->EngineId.IsEmpty() && B->EngineHP <= 0.0f) { B->EngineCount = Tune().Engines; } // keep the stock count
				B->EngineId = EngineCatalog::Get(Model).Id;
				B->EngineHP = 0.0f;   // back to a catalog engine
				B->GearRatio = 0.0f;
				Save();
			}
			return FReply::Handled();
		};
		auto StepBrand = [InRange](int32 Cur, int32 Dir)
		{
			const FEngineModel& E = EngineCatalog::Get(Cur);
			// next brand (catalog is sorted by kind, brand, hp) that has an engine in range, with the closest power
			int32 i = Cur;
			FString Brand = E.Brand;
			for (int32 n = 0; n < EngineCatalog::Num(); ++n)
			{
				i = EngineCatalog::Step(i, Dir);
				const FEngineModel& C = EngineCatalog::Get(i);
				if (Brand != C.Brand && InRange(i)) { Brand = C.Brand; break; }
			}
			int32 Best = i;
			for (int32 j = 0; j < EngineCatalog::Num(); ++j)
			{
				const FEngineModel& C = EngineCatalog::Get(j);
				if (C.Kind == E.Kind && Brand == C.Brand && InRange(j) && FMath::Abs(C.HP - E.HP) < FMath::Abs(EngineCatalog::Get(Best).HP - E.HP)) { Best = j; }
			}
			return Best;
		};
		auto StepModel = [InRange](int32 Cur, int32 Dir)
		{
			// same brand and drive type, next power up/down inside the hull's range
			const FEngineModel& E = EngineCatalog::Get(Cur);
			int32 Next = Cur;
			for (int32 n = 0; n < EngineCatalog::Num(); ++n)
			{
				Next = EngineCatalog::Step(Next, Dir);
				if (FString(EngineCatalog::Get(Next).Brand) != E.Brand) { return Cur; }
				if (InRange(Next)) { return Next; }
			}
			return Cur;
		};
		// The drive type is fixed by the hull (an outboard hull has no engine bay, a sport cruiser takes a sterndrive ...).
		Box->AddSlot().AutoHeight()[LabelledRow(LOCTEXT("DriveType", "Drive type"),
			SNew(STextBlock).Font(BlueCoastUI::Font(14)).ColorAndOpacity(FSlateColor(TextColor))
			.Text_Lambda([CurModel]() { return FText::FromString(EngineCatalog::KindName(EngineCatalog::Get(CurModel()).Kind) + TEXT("  (set by the hull)")); }))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Brand", "Brand"),
			TAttribute<FText>::CreateLambda([CurModel]() { return FText::FromString(EngineCatalog::Get(CurModel()).Brand); }),
			FOnClicked::CreateLambda([CurModel, Fit, StepBrand]() { return Fit(StepBrand(CurModel(), -1)); }),
			FOnClicked::CreateLambda([CurModel, Fit, StepBrand]() { return Fit(StepBrand(CurModel(), 1)); }))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Model", "Engine"),
			TAttribute<FText>::CreateLambda([CurModel]() { return FText::FromString(EngineCatalog::Get(CurModel()).Name); }),
			FOnClicked::CreateLambda([CurModel, Fit, StepModel]() { return Fit(StepModel(CurModel(), -1)); }),
			FOnClicked::CreateLambda([CurModel, Fit, StepModel]() { return Fit(StepModel(CurModel(), 1)); }))];
		Box->AddSlot().AutoHeight().Padding(10, 0, 0, 6)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(DimText))
			.Text_Lambda([L, CurModel]()
			{
				const FBoatLoadout* B = L();
				if (B && B->EngineHP > 0.0f) { return FText::FromString(FString::Printf(TEXT("Custom engine: %.0f hp (ADVANCED tab). Pick an engine above to go back to a real model."), B->EngineHP)); }
				if (B && B->EngineId.IsEmpty()) { return LOCTEXT("StockEng", "Stock power - pick an engine above to choose your own."); }
				return FText::FromString(EngineCatalog::Summary(EngineCatalog::Get(CurModel())));
			})];
		Box->AddSlot().AutoHeight()[BlueCoastUI::IntRow(LOCTEXT("Engines", "Number of engines"),
			TAttribute<int32>::CreateLambda([Tune]() { return Tune().Engines; }),
			[L, Tune, CurModel, Save](int32 V)
			{
				if (FBoatLoadout* B = L())
				{
					if (B->EngineId.IsEmpty() && B->EngineHP <= 0.0f) { B->EngineId = EngineCatalog::Get(CurModel()).Id; } // stock -> matching model
					B->EngineCount = V;
					Save();
				}
			}, 1, 6)];
	}
	else if (Tab == 3)
	{
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("PropFam", "Prop design"),
			TAttribute<FText>::CreateLambda([L]() { const FBoatLoadout* B = L(); return FText::FromString(BoatTuning::PropFamily(B ? B->PropFamily : 0).Name); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumPropFamilies(); B.PropFamily = (B.PropFamily + N + D) % N; }, -1); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumPropFamilies(); B.PropFamily = (B.PropFamily + N + D) % N; }, 1); }))];
		Box->AddSlot().AutoHeight().Padding(10, 0, 0, 6)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(DimText))
			.Text_Lambda([L]() { const FBoatLoadout* B = L(); return FText::FromString(BoatTuning::PropFamily(B ? B->PropFamily : 0).Use); })];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("PropFin", "Material / finish"),
			TAttribute<FText>::CreateLambda([L]() { const FBoatLoadout* B = L(); return FText::FromString(BoatTuning::PropFinish(B ? B->PropFinish : 4).Name); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumPropFinishes(); B.PropFinish = (B.PropFinish + N + D) % N; }, -1); }),
			FOnClicked::CreateLambda([Cycle]() { return Cycle([](FBoatLoadout& B, int32 D) { const int32 N = BoatTuning::NumPropFinishes(); B.PropFinish = (B.PropFinish + N + D) % N; }, 1); }))];
		auto StepProp = [L, Tune, Save](int32 Dir)
		{
			if (FBoatLoadout* B = L())
			{
				const FBoatTuning T = Tune();
				const TArray<FVector2f> Sizes = BoatTuning::PropSizes(T);
				int32 Cur = 0;
				for (int32 i = 1; i < Sizes.Num(); ++i)
				{
					if (FMath::Abs(Sizes[i].Y - T.PropPitchIn) < FMath::Abs(Sizes[Cur].Y - T.PropPitchIn)) { Cur = i; }
				}
				const int32 I = FMath::Clamp(Cur + Dir, 0, Sizes.Num() - 1);
				B->PropDiameterIn = Sizes[I].X;
				B->PropPitchIn = FMath::RoundToInt(Sizes[I].Y);
				Save();
			}
			return FReply::Handled();
		};
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("PropSize", "Prop size (diameter x pitch)"),
			TAttribute<FText>::CreateLambda([Tune]() { const FBoatTuning T = Tune(); return FText::FromString(FString::Printf(TEXT("%s x %.0f"), *BoatTuning::Inches(T.PropDiameterIn), T.PropPitchIn)); }),
			FOnClicked::CreateLambda([StepProp]() { return StepProp(-1); }),
			FOnClicked::CreateLambda([StepProp]() { return StepProp(1); }))];
		Box->AddSlot().AutoHeight().Padding(10, 0, 0, 6)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(DimText))
			.Text(LOCTEXT("PropHelp", "More pitch = more top speed but fewer rpm. Aim for the engine to reach its rated rpm (see the stats)."))];
		Box->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[BlueCoastUI::MenuButton(LOCTEXT("MatchProp", "Match prop to this boat"), FOnClicked::CreateLambda([L, Save]()
		{
			if (FBoatLoadout* B = L()) { B->PropPitchIn = 0; B->PropDiameterIn = 0.0f; Save(); }
			return FReply::Handled();
		}))];
	}
	else
	{
		Box->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(12)).ColorAndOpacity(FSlateColor(DimText))
			.Text(LOCTEXT("AdvHelp", "For tinkerers. Leave these alone and the boat is set up like it left the dealer."))];
		auto StepJack = [L, Save](int32 Dir)
		{
			if (FBoatLoadout* B = L())
			{
				const TArray<float>& Opts = BoatTuning::JackPlateOptions();
				int32 Cur = 0;
				for (int32 i = 1; i < Opts.Num(); ++i)
				{
					if (FMath::Abs(Opts[i] - B->JackPlateIn) < FMath::Abs(Opts[Cur] - B->JackPlateIn)) { Cur = i; }
				}
				B->JackPlateIn = Opts[FMath::Clamp(Cur + Dir, 0, Opts.Num() - 1)];
				Save();
			}
			return FReply::Handled();
		};
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("JackType", "Jack plate type"),
			TAttribute<FText>::CreateLambda([L]()
			{
				const FBoatLoadout* B = L();
				return (B && B->JackPlateType == 1) ? LOCTEXT("JackHyd", "Hydraulic (adjust while driving: Insert / Delete)") : LOCTEXT("JackFixed", "Fixed (set here at the dock)");
			}),
			FOnClicked::CreateLambda([L, Save]() { if (FBoatLoadout* B = L()) { B->JackPlateType = 1 - FMath::Clamp(B->JackPlateType, 0, 1); if (B->JackPlateType == 1 && B->JackPlateIn < 0.5f) { B->JackPlateIn = 6.0f; } Save(); } return FReply::Handled(); }),
			FOnClicked::CreateLambda([L, Save]() { if (FBoatLoadout* B = L()) { B->JackPlateType = 1 - FMath::Clamp(B->JackPlateType, 0, 1); if (B->JackPlateType == 1 && B->JackPlateIn < 0.5f) { B->JackPlateIn = 6.0f; } Save(); } return FReply::Handled(); }))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::CycleRow(LOCTEXT("Jack", "Jack plate height / travel"),
			TAttribute<FText>::CreateLambda([L]()
			{
				const FBoatLoadout* B = L();
				const float In = B ? B->JackPlateIn : 0.0f;
				if (In < 0.5f) { return LOCTEXT("NoJack", "None (bolted to transom)"); }
				return FText::FromString(B->JackPlateType == 1 ? FString::Printf(TEXT("0 - %.0f in travel  (%.0f cm)"), In, In * 2.54f) : FString::Printf(TEXT("%.0f in  (%.0f cm)"), In, In * 2.54f));
			}),
			FOnClicked::CreateLambda([StepJack]() { return StepJack(-1); }),
			FOnClicked::CreateLambda([StepJack]() { return StepJack(1); }))];
		Box->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[SNew(STextBlock).AutoWrapText(true).Font(BlueCoastUI::Font(11)).ColorAndOpacity(FSlateColor(DimText))
			.Text(LOCTEXT("JackHelp", "Raising the engine cuts lower-unit drag: more top speed and a few hundred more rpm, and a flatter, freer ride. Too high and the prop ventilates - it loses grip, the rpm flares and the boat slows, worst out of the hole and in turns. Trimming out does the same in a smaller way: bow up, more rpm, until the prop starts to blow out or the boat porpoises."))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::FloatRow(LOCTEXT("CustomHp", "Custom engine power (0 = catalog engine)"),
			TAttribute<float>::CreateLambda([L]() { const FBoatLoadout* B = L(); return B ? B->EngineHP : 0.0f; }),
			[L, Tune, Save](float V) { if (FBoatLoadout* B = L()) { if (B->EngineHP <= 0.0f) { B->EngineCount = Tune().Engines; } B->EngineHP = V < 2.5f ? 0.0f : V; Save(); } }, 0.0f, 5000.0f, 5.0f, LOCTEXT("hp", "hp"))];
		Box->AddSlot().AutoHeight()[BlueCoastUI::IntRow(LOCTEXT("Blades", "Blades (custom prop design)"),
			TAttribute<int32>::CreateLambda([L]() { const FBoatLoadout* B = L(); return B ? B->PropBlades : 3; }),
			[L, Save](int32 V) { if (FBoatLoadout* B = L()) { B->PropBlades = V; Save(); } }, 2, 6)];
		Box->AddSlot().AutoHeight()[BlueCoastUI::BoolRow(LOCTEXT("Cup", "Cupped blades (custom prop design)"),
			TAttribute<bool>::CreateLambda([L]() { const FBoatLoadout* B = L(); return B && B->bPropCupped; }),
			[L, Save](bool V) { if (FBoatLoadout* B = L()) { B->bPropCupped = V; Save(); } })];
	}
	return SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll) + SScrollBox::Slot()[Box];
}

// ------------------------------------------------------------------ full-screen map

void SBlueCoastMap::Construct(const FArguments& InArgs)
{
	PC = InArgs._Controller;
	ChartBrush = MakeShared<FSlateImageBrush>(FName(*BlueCoastMap::ChartFile()), FVector2D(2048.0f, 2048.0f));
	PaintBrush = *ChartBrush;
	if (UTexture2D* Tex = FImageUtils::ImportFileAsTexture2D(BlueCoastMap::ChartFile()))
	{
		ChartTexture.Reset(Tex);
		PaintBrush.SetResourceObject(Tex);
		PaintBrush.ImageSize = FVector2D(Tex->GetSizeX(), Tex->GetSizeY());
	}
	if (PC.IsValid() && PC->GetWorld())
	{
		for (TActorIterator<ABlueCoastLocations> It(PC->GetWorld()); It; ++It)
		{
			for (const FBlueCoastLocation& L : It->GetLocations())
			{
				if (BlueCoastMap::IsMapIcon(L.Type))
				{
					Places.Add({ L.Name, L.Type, L.Location, BlueCoastMap::ToChart(L.Location) });
				}
			}
			break;
		}
		// open centred on your boat, zoomed in a little
		if (const APawn* Me = PC->GetPawn())
		{
			Center = BlueCoastMap::ToChart(Me->GetActorLocation());
			Zoom = 0.35f;
		}
	}
	Hover = Center;
	Clamp();
}

void SBlueCoastMap::Clamp()
{
	Zoom = FMath::Clamp(Zoom, 0.04f, 1.0f);
	const double H = Zoom * 0.5;
	Center.X = FMath::Clamp(Center.X, H, 1.0 - H);
	Center.Y = FMath::Clamp(Center.Y, H, 1.0 - H);
}

void SBlueCoastMap::MapRect(const FGeometry& G, FVector2D& Origin, float& Side) const
{
	const FVector2D Size = G.GetLocalSize();
	Side = FMath::Min(Size.X, Size.Y - 40.0);
	Origin = FVector2D((Size.X - Side) * 0.5, 0.0);
}

FVector2D SBlueCoastMap::ChartToLocal(const FVector2D& C, const FVector2D& Origin, float Side) const
{
	return Origin + (C - (Center - FVector2D(Zoom * 0.5))) / Zoom * Side;
}

FVector2D SBlueCoastMap::LocalToChart(const FVector2D& L, const FVector2D& Origin, float Side) const
{
	return Center - FVector2D(Zoom * 0.5) + (L - Origin) / Side * Zoom;
}

int32 SBlueCoastMap::NearestPlace(const FVector2D& Chart, float MaxDist) const
{
	int32 Best = INDEX_NONE;
	double BestD = MaxDist;
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		const double D = FVector2D::Distance(Places[i].Chart, Chart);
		if (D < BestD) { BestD = D; Best = i; }
	}
	return Best;
}

void SBlueCoastMap::SetWaypointAt(const FVector2D& Chart)
{
	if (!PC.IsValid())
	{
		return;
	}
	const int32 P = NearestPlace(Chart, Zoom * 0.04f);
	if (P != INDEX_NONE)
	{
		PC->SetWaypoint(Places[P].World, Places[P].Name);
	}
	else
	{
		PC->SetWaypoint(BlueCoastMap::FromChart(Chart), TEXT("Marked point"));
	}
}

void SBlueCoastMap::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	if (!FSlateApplication::Get().IsActive())
	{
		Pan = FVector2D::ZeroVector;
		ZoomRate = 0.0f;
	}
	if (!Pan.IsNearlyZero() || ZoomRate != 0.0f)
	{
		Center += Pan * Zoom * 0.9 * DeltaTime;
		Zoom *= FMath::Pow(2.0f, ZoomRate * DeltaTime * 1.5f);
		Clamp();
	}
	if (!bMouseHover)
	{
		Hover = Center;
	}
}

FReply SBlueCoastMap::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey K = Event.GetKey();
	if (K == EKeys::Gamepad_FaceButton_Bottom || K == EKeys::Enter || K == EKeys::SpaceBar)
	{
		SetWaypointAt(Center);
		return FReply::Handled();
	}
	if (K == EKeys::Gamepad_FaceButton_Left || K == EKeys::Delete)
	{
		if (PC.IsValid()) { PC->ClearWaypoint(); }
		return FReply::Handled();
	}
	if (K == EKeys::Gamepad_FaceButton_Top || K == EKeys::Home)
	{
		if (PC.IsValid() && PC->GetPawn()) { Center = BlueCoastMap::ToChart(PC->GetPawn()->GetActorLocation()); Clamp(); }
		return FReply::Handled();
	}
	if (K == EKeys::Add || K == EKeys::Equals || K == EKeys::PageUp || K == EKeys::Gamepad_RightTrigger) { ZoomRate = -1.0f; return FReply::Handled(); }
	if (K == EKeys::Subtract || K == EKeys::Hyphen || K == EKeys::PageDown || K == EKeys::Gamepad_LeftTrigger) { ZoomRate = 1.0f; return FReply::Handled(); }
	if (K == EKeys::Left || K == EKeys::A) { Pan.X = -1.0; bMouseHover = false; return FReply::Handled(); }
	if (K == EKeys::Right || K == EKeys::D) { Pan.X = 1.0; bMouseHover = false; return FReply::Handled(); }
	if (K == EKeys::Up || K == EKeys::W) { Pan.Y = -1.0; bMouseHover = false; return FReply::Handled(); }
	if (K == EKeys::Down || K == EKeys::S) { Pan.Y = 1.0; bMouseHover = false; return FReply::Handled(); }
	return FReply::Unhandled(); // B / Esc go back (pause menu)
}

FReply SBlueCoastMap::OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey K = Event.GetKey();
	if (K == EKeys::Left || K == EKeys::Right || K == EKeys::A || K == EKeys::D) { Pan.X = 0.0; }
	if (K == EKeys::Up || K == EKeys::Down || K == EKeys::W || K == EKeys::S) { Pan.Y = 0.0; }
	if (K == EKeys::Add || K == EKeys::Equals || K == EKeys::PageUp || K == EKeys::Subtract || K == EKeys::Hyphen || K == EKeys::PageDown
		|| K == EKeys::Gamepad_RightTrigger || K == EKeys::Gamepad_LeftTrigger)
	{
		ZoomRate = 0.0f;
	}
	return FReply::Handled();
}

FNavigationReply SBlueCoastMap::OnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event)
{
	// D-pad: nudge the map instead of leaving the widget
	const EUINavigation N = Event.GetNavigationType();
	const double Step = Zoom * 0.08;
	if (N == EUINavigation::Left) { Center.X -= Step; }
	else if (N == EUINavigation::Right) { Center.X += Step; }
	else if (N == EUINavigation::Up) { Center.Y -= Step; }
	else if (N == EUINavigation::Down) { Center.Y += Step; }
	else { return SLeafWidget::OnNavigation(Geometry, Event); }
	bMouseHover = false;
	Clamp();
	return FNavigationReply::Stop();
}

FReply SBlueCoastMap::OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event)
{
	const FKey K = Event.GetKey();
	const float V = FMath::Abs(Event.GetAnalogValue()) > 0.2f ? Event.GetAnalogValue() : 0.0f;
	if (K == EKeys::Gamepad_LeftX) { Pan.X = V; if (V != 0.0f) { bMouseHover = false; } return FReply::Handled(); }
	if (K == EKeys::Gamepad_LeftY) { Pan.Y = -V; if (V != 0.0f) { bMouseHover = false; } return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightTriggerAxis) { ZoomRate = -V; return FReply::Handled(); }
	if (K == EKeys::Gamepad_LeftTriggerAxis) { ZoomRate = V; return FReply::Handled(); }
	return FReply::Unhandled();
}

FReply SBlueCoastMap::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	FVector2D O; float Side;
	MapRect(Geometry, O, Side);
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D Before = LocalToChart(Local, O, Side);
	Zoom *= Event.GetWheelDelta() > 0.0f ? 0.8f : 1.25f;
	Clamp();
	// keep the point under the mouse in place
	Center += Before - LocalToChart(Local, O, Side);
	Clamp();
	return FReply::Handled();
}

FReply SBlueCoastMap::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	bDragging = true;
	bDragMoved = false;
	LastMouse = Event.GetScreenSpacePosition();
	return FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(AsShared(), EFocusCause::Mouse);
}

FReply SBlueCoastMap::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDragging && !bDragMoved)
	{
		FVector2D O; float Side;
		MapRect(Geometry, O, Side);
		const FVector2D Chart = LocalToChart(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), O, Side);
		if (Event.GetEffectingButton() == EKeys::RightMouseButton)
		{
			if (PC.IsValid()) { PC->ClearWaypoint(); }
		}
		else
		{
			SetWaypointAt(Chart);
		}
	}
	bDragging = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SBlueCoastMap::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	FVector2D O; float Side;
	MapRect(Geometry, O, Side);
	if (bDragging)
	{
		const FVector2D Delta = Event.GetScreenSpacePosition() - LastMouse;
		if (Delta.Size() > 2.0)
		{
			bDragMoved = true;
		}
		const FVector2D LocalDelta = Delta / FMath::Max(Geometry.Scale, 0.01f);
		Center -= LocalDelta / Side * Zoom;
		Clamp();
		LastMouse = Event.GetScreenSpacePosition();
	}
	bMouseHover = true;
	Hover = LocalToChart(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), O, Side);
	return FReply::Handled();
}

void SBlueCoastMap::OnFocusLost(const FFocusEvent& InFocusEvent)
{
	// Window lost focus (Alt+Tab, overlay): key/stick release events never arrive, so stop panning and zooming.
	SLeafWidget::OnFocusLost(InFocusEvent);
	Pan = FVector2D::ZeroVector;
	ZoomRate = 0.0f;
	bDragging = false;
}

void SBlueCoastMap::OnMouseLeave(const FPointerEvent& Event)
{
	SLeafWidget::OnMouseLeave(Event);
	bMouseHover = false;
}

int32 SBlueCoastMap::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	FVector2D O; float Side;
	MapRect(G, O, Side);
	const FSlateBrush* WhiteB = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto Box = [&](const FVector2D& Pos, const FVector2D& Size, const FLinearColor& C, int32 Layer)
	{
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), WhiteB, ESlateDrawEffect::None, C);
	};
	auto Text = [&](const FString& T, const FVector2D& Pos, int32 Size, const FLinearColor& C, int32 Layer)
	{
		FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2D(600.0, 40.0), FSlateLayoutTransform(Pos)), T,
			FCoreStyle::GetDefaultFontStyle("Bold", Size), ESlateDrawEffect::None, C);
	};

	// chart
	PaintBrush.SetUVRegion(FBox2f(FVector2f(Center - FVector2D(Zoom * 0.5)), FVector2f(Center + FVector2D(Zoom * 0.5))));
	FSlateDrawElement::MakeBox(Out, LayerId, G.ToPaintGeometry(FVector2D(Side, Side), FSlateLayoutTransform(O)), &PaintBrush);
	const int32 L1 = LayerId + 1, L2 = LayerId + 2, L3 = LayerId + 3;
	auto Inside = [&](const FVector2D& P) { return P.X >= O.X && P.Y >= O.Y && P.X <= O.X + Side && P.Y <= O.Y + Side; };

	// places: markers first, then labels placed without overlapping each other, the markers or the chart edge
	const int32 HoverIdx = NearestPlace(Hover, Zoom * 0.04f);
	TArray<FBox2D> Taken;
	Taken.Add(FBox2D(O, O + FVector2D(Side, 36.0)));                 // header bar
	TArray<int32> Order;
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		const FPlace& P = Places[i];
		const FVector2D S = ChartToLocal(P.Chart, O, Side);
		if (!Inside(S))
		{
			continue;
		}
		const float R = i == HoverIdx ? 9.0f : 6.0f;
		Box(S - FVector2D(R + 2.0f), FVector2D(2 * R + 4.0f), FLinearColor(0, 0, 0, 0.85f), L1);
		Box(S - FVector2D(R), FVector2D(2 * R), BlueCoastMap::TypeColor(P.Type), L2);
		Taken.Add(FBox2D(S - FVector2D(R + 2.0f), S + FVector2D(R + 2.0f)));
		Order.Add(i);
	}
	// most important first: the one under the cursor, ports and marinas, then the rest
	auto Rank = [&](int32 i) { return i == HoverIdx ? 0 : ((Places[i].Type == TEXT("port") || Places[i].Type == TEXT("marina")) ? 1 : 2); };
	Order.StableSort([&](int32 A, int32 B) { return Rank(A) < Rank(B); });
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const float Scale = G.Scale > 0.0f ? G.Scale : 1.0f;
	for (int32 i : Order)
	{
		const FPlace& P = Places[i];
		const bool bWant = i == HoverIdx || ((P.Type == TEXT("port") || P.Type == TEXT("marina")) && Zoom < 0.6f) || Zoom < 0.2f;
		if (!bWant)
		{
			continue;
		}
		const int32 Size = i == HoverIdx ? 13 : 10;
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", Size);
		const FVector2D TS = Measure->Measure(P.Name, Font, Scale) / Scale;
		const FVector2D S = ChartToLocal(P.Chart, O, Side);
		const FVector2D Cand[] = { S + FVector2D(11.0, -TS.Y * 0.5), S + FVector2D(-11.0 - TS.X, -TS.Y * 0.5),
			S + FVector2D(-TS.X * 0.5, -10.0 - TS.Y), S + FVector2D(-TS.X * 0.5, 10.0) };
		for (const FVector2D& C : Cand)
		{
			const FBox2D B(C - FVector2D(2.0), C + TS + FVector2D(2.0));
			const bool bIn = B.Min.X >= O.X && B.Min.Y >= O.Y && B.Max.X <= O.X + Side && B.Max.Y <= O.Y + Side;
			bool bFree = bIn;
			for (int32 t = 0; bFree && t < Taken.Num(); ++t)
			{
				bFree = !B.Intersect(Taken[t]) || (t > 0 && Taken[t].GetCenter().Equals(S, 0.5));   // its own marker is fine
			}
			if (bFree || i == HoverIdx)
			{
				Box(B.Min, B.GetSize(), FLinearColor(0.0f, 0.02f, 0.05f, 0.55f), L2);   // backing so it reads on land and sea
				FSlateDrawElement::MakeText(Out, L3, G.ToPaintGeometry(TS + FVector2D(4.0), FSlateLayoutTransform(C)), P.Name,
					Font, ESlateDrawEffect::None, FLinearColor::White);
				Taken.Add(B);
				break;
			}
		}
	}

	// other players and you
	if (PC.IsValid() && PC->GetWorld())
	{
		if (const AGameStateBase* GS = PC->GetWorld()->GetGameState())
		{
			for (const APlayerState* PS : GS->PlayerArray)
			{
				const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
				if (!Pawn)
				{
					continue;
				}
				const FVector2D S = ChartToLocal(BlueCoastMap::ToChart(Pawn->GetActorLocation()), O, Side);
				if (!Inside(S))
				{
					continue;
				}
				const bool bMe = Pawn == PC->GetPawn();
				if (bMe)
				{
					const float Yaw = FMath::DegreesToRadians(Pawn->GetActorRotation().Yaw);
					const FVector2D F(FMath::Cos(Yaw), -FMath::Sin(Yaw));
					TArray<FVector2f> Line = { FVector2f(S - F * 10.0), FVector2f(S + F * 16.0) };
					FSlateDrawElement::MakeLines(Out, L3, G.ToPaintGeometry(), Line, ESlateDrawEffect::None, FLinearColor::White, true, 5.0f);
					Box(S - FVector2D(7.0), FVector2D(14.0), FLinearColor::White, L3);
				}
				else
				{
					Box(S - FVector2D(6.0), FVector2D(12.0), FLinearColor(1.0f, 0.55f, 0.1f), L3);
					Text(PS->GetPlayerName(), S + FVector2D(10.0, -8.0), 11, FLinearColor(1.0f, 0.75f, 0.4f), L3);
				}
			}
		}
		// waypoint and route
		if (PC->HasWaypoint())
		{
			const FVector2D W = ChartToLocal(BlueCoastMap::ToChart(PC->GetWaypoint()), O, Side);
			if (const APawn* Me = PC->GetPawn())
			{
				TArray<FVector2f> Route = { FVector2f(ChartToLocal(BlueCoastMap::ToChart(Me->GetActorLocation()), O, Side)), FVector2f(W) };
				FSlateDrawElement::MakeLines(Out, L2, G.ToPaintGeometry(), Route, ESlateDrawEffect::None, FLinearColor(0.85f, 0.3f, 1.0f, 0.9f), true, 3.0f);
			}
			Box(W - FVector2D(8.0), FVector2D(16.0), FLinearColor(0.85f, 0.3f, 1.0f), L3);
		}
	}

	// crosshair (gamepad / keyboard cursor)
	if (!bMouseHover)
	{
		const FVector2D C = O + FVector2D(Side * 0.5);
		TArray<FVector2f> H1 = { FVector2f(C - FVector2D(16.0, 0.0)), FVector2f(C + FVector2D(16.0, 0.0)) };
		TArray<FVector2f> V1 = { FVector2f(C - FVector2D(0.0, 16.0)), FVector2f(C + FVector2D(0.0, 16.0)) };
		FSlateDrawElement::MakeLines(Out, L3, G.ToPaintGeometry(), H1, ESlateDrawEffect::None, FLinearColor(1, 1, 1, 0.8f), true, 2.0f);
		FSlateDrawElement::MakeLines(Out, L3, G.ToPaintGeometry(), V1, ESlateDrawEffect::None, FLinearColor(1, 1, 1, 0.8f), true, 2.0f);
	}

	// header + help line
	FString Info;
	if (HoverIdx != INDEX_NONE)
	{
		Info = FString::Printf(TEXT("%s  -  %s"), *Places[HoverIdx].Name, *BlueCoastMap::TypeLabel(Places[HoverIdx].Type));
		if (PC.IsValid() && PC->GetPawn())
		{
			Info += FString::Printf(TEXT("  -  %.1f nm"), FVector::Dist2D(PC->GetPawn()->GetActorLocation(), Places[HoverIdx].World) / 185200.0f);
		}
	}
	else if (PC.IsValid() && PC->HasWaypoint())
	{
		Info = TEXT("Waypoint: ") + PC->GetWaypointLabel();
	}
	Box(O, FVector2D(Side, 34.0), FLinearColor(0, 0, 0, 0.6f), L2);
	Text(Info.IsEmpty() ? FString(TEXT("BLUE COAST CHART")) : Info, O + FVector2D(12.0, 6.0), 14, FLinearColor::White, L3);
	Text(TEXT("Move: left stick / arrows / drag    Zoom: LT RT / wheel / + -    Waypoint: A / Enter / click    Clear: X / Del / right-click    You: Y / Home    Back: B / Esc"),
		FVector2D(O.X, O.Y + Side + 10.0), 11, FLinearColor(0.75f, 0.82f, 0.9f), L3);
	return L3;
}

#undef LOCTEXT_NAMESPACE
