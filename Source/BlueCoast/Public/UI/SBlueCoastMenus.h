#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "BlueCoastTypes.h"

class UBlueCoastGameInstance;
class ABlueCoastPlayerController;
class SWidgetSwitcher;
class SEditableTextBox;
class SBox;

/** Full-screen loading screen shown by the MoviePlayer while a map loads. */
class BLUECOAST_API SBlueCoastLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastLoadingScreen) {}
		SLATE_ARGUMENT(FString, Status)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FText GetTip() const;
	double Elapsed() const { return FPlatformTime::Seconds() - StartTime; }
	TArray<FText> Tips;
	/** Splash pictures (Content/Splash/*.png, staged as loose files), slowly panned and zoomed. */
	TArray<TSharedPtr<struct FSlateBrush>> Slides;
	double StartTime = 0.0;
};

/** Shared widgets/styles for the menus. */
namespace BlueCoastUI
{
	FSlateFontInfo Font(int32 Size, bool bBold = false);
	TSharedRef<SWidget> Title(const FText& Text);
	TSharedRef<SWidget> MenuButton(const FText& Text, FOnClicked OnClicked);
	TSharedRef<SWidget> FloatRow(const FText& Label, TAttribute<float> Value, TFunction<void(float)> OnChanged, float Min, float Max, float Step, const FText& Suffix);
	TSharedRef<SWidget> IntRow(const FText& Label, TAttribute<int32> Value, TFunction<void(int32)> OnChanged, int32 Min, int32 Max);
	TSharedRef<SWidget> BoolRow(const FText& Label, TAttribute<bool> Value, TFunction<void(bool)> OnChanged);
	TSharedRef<SWidget> CycleRow(const FText& Label, TAttribute<FText> Value, FOnClicked OnPrev, FOnClicked OnNext);
	TSharedRef<SWidget> TextRow(const FText& Label, const FString& Initial, TFunction<void(const FString&)> OnCommitted, TSharedPtr<SEditableTextBox>* OutBox = nullptr);
	/** Big menu tile (title + one line), highlighted when focused by gamepad or mouse. */
	TSharedRef<SWidget> Tile(const FText& Title, const FText& Desc, FOnClicked OnClicked);
	FText WeatherName(EWeatherPreset W);
	/** Gives gamepad/keyboard focus to the first focusable widget inside Root, after it is on screen. */
	void FocusFirstIn(TSharedRef<SWidget> Owner, TSharedPtr<SWidget> Root);
}

/**
 * Main menu: Free Roam (offline), Host Server (server settings incl. weather/wind/waves/time), Join (IP),
 * Garage (pick the boat you bring), Settings (graphics/audio/controls/wheel), Quit.
 * Full-screen scene: the garage studio with your boat on the turntable behind big tiles. Gamepad: D-pad/stick move, A select, B back.
 */
class BLUECOAST_API SBlueCoastMainMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastMainMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	TSharedRef<SWidget> BuildHome();
	TSharedRef<SWidget> BuildHost(bool bOffline);
	TSharedRef<SWidget> BuildJoin();
	TSharedRef<SWidget> BuildGarage();
	FReply Show(int32 Page);

	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TArray<TSharedPtr<SWidget>> Pages;
	FString JoinAddress;
};

/**
 * Garage editor (main menu and pause menu): pick, add, copy, delete and customise boats.
 * Base hull, custom length, engine count and power, gear ratio, propeller (blades, diameter, pitch, cup), jack plate,
 * colours. Live stats show the estimated top speed/rpm, prop match and capacity-plate warning.
 */
class BLUECOAST_API SBlueCoastGarage : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastGarage) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		/** The local controller: turns the studio turntable; in game also "Take this boat out". */
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
		SLATE_ARGUMENT(bool, InGame)
		SLATE_EVENT(FOnClicked, OnBack)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	void Rebuild();
	void SetTab(int32 NewTab);
	TSharedRef<SWidget> BuildTab();
	TSharedRef<SWidget> BuildStats();
	TSharedRef<SWidget> BuildContent();
	FBoatLoadout* Sel() const;

	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	FOnClicked OnBack;
	TSharedPtr<SBox> Host;
	TSharedPtr<SBox> TabHost;
	int32 Tab = 0;
	bool bInGame = false;
};

/** Settings page (used by main and pause menus). */
class BLUECOAST_API SBlueCoastSettings : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastSettings) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_EVENT(FOnClicked, OnBack)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	TWeakObjectPtr<UBlueCoastGameInstance> GI;
};

/** Environment editor: weather, wind, waves, time. Used for server settings and live by the host in the pause menu. */
class BLUECOAST_API SBlueCoastEnvironment : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastEnvironment) {}
		SLATE_ARGUMENT(FBlueCoastEnvironment*, Env)
		SLATE_EVENT(FSimpleDelegate, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FBlueCoastEnvironment* Env = nullptr;
	FSimpleDelegate OnChanged;
};

/** In-game pause menu: Resume, Garage swap, Environment (host only, live), Settings, Players, Leave. */
class BLUECOAST_API SBlueCoastPauseMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBlueCoastPauseMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UBlueCoastGameInstance>, GameInstance)
		SLATE_ARGUMENT(TWeakObjectPtr<ABlueCoastPlayerController>, Controller)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

private:
	FReply Show(int32 Page);
	TWeakObjectPtr<UBlueCoastGameInstance> GI;
	TWeakObjectPtr<ABlueCoastPlayerController> PC;
	TSharedPtr<SWidgetSwitcher> Switcher;
	TArray<TSharedPtr<SWidget>> Pages;
	FBlueCoastEnvironment LiveEnv;
};
